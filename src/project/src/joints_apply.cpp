// SPDX-License-Identifier: AGPL-3.0-only
// Derivation of connectors from the saved joints (joints.hpp: evaluateJoint, applyJoints).
#include "fos/core/units.hpp"
#include "fos/hardware/cam_joint.hpp"
#include "fos/hardware/catalog.hpp"
#include "fos/hardware/compatibility.hpp"
#include "fos/hardware/corner_joint.hpp"
#include "fos/machining/face.hpp"
#include "fos/project/joints.hpp"
#include "joints_internal.hpp"

#include <algorithm>
#include <map>

namespace fos::project {
namespace {

using domain::Face;
using domain::Hole;
using domain::Part;
using geometry::Vec3;

constexpr const char* kInvalid = "project.joint.invalid";
constexpr const char* kMissingPart = "project.joint.missing_part";
constexpr const char* kNoContact = "project.joint.no_contact";
constexpr const char* kHardwareMissing = "project.joint.hardware_missing";
constexpr const char* kPlacementFailed = "project.joint.placement_failed";

std::string num(double v) { return core::formatLength(v, 2); }
std::string q(const Part& p) { return "'" + (p.name.empty() ? p.id.str() : p.name) + "'"; }

core::Error err(const char* code, std::string message) {
    return core::makeError(core::ErrorCode::ConstraintViolation, std::move(message), code);
}

/// Writes operations `<joint>/op.N` (N in generation order) grouped per part.
class Writer {
public:
    explicit Writer(std::string id) : id_(std::move(id)) {}
    void add(const domain::PartId& part, const Hole& hole, std::string note) {
        domain::Operation op;
        op.id = domain::OperationId(id_ + "/op." + std::to_string(++n_));
        op.shape = hole;
        op.source = id_;
        op.note = std::move(note);
        for (auto& po : out_)
            if (po.part == part) {
                po.operations.push_back(std::move(op));
                return;
            }
        out_.push_back({part, {std::move(op)}});
    }
    void addRenumbered(const domain::Operation& original, const domain::PartId& part) {
        add(part, std::get<Hole>(original.shape), original.note);
    }
    std::vector<hardware::PartOperations> take() { return std::move(out_); }

private:
    std::string id_;
    int n_ = 0;
    std::vector<hardware::PartOperations> out_;
};

bool onFace(const Part& p, Face f, const machining::FaceCoord& c, double diameter) {
    const auto e = machining::faceExtents(p, f);
    const double r = diameter / 2, eps = core::kLengthEps;
    return c.u - r >= e.u.min - eps && c.u + r <= e.u.max + eps && c.v - r >= e.v.min - eps && c.v + r <= e.v.max + eps;
}

core::Result<double> param(const domain::HardwareDefinition& d, const char* key) {
    auto v = hardware::requireParam(d, key);
    if (!v) return err(kPlacementFailed, v.error().message);
    return v.value();
}

domain::HardwareKind kindFor(ConnectorType t) {
    switch (t) {
    case ConnectorType::Confirmat: return domain::HardwareKind::Confirmat;
    case ConnectorType::Dowel: return domain::HardwareKind::Dowel;
    case ConnectorType::CamLock: return domain::HardwareKind::CamConnector;
    case ConnectorType::ShelfPin: return domain::HardwareKind::ShelfSupport;
    case ConnectorType::Screw: return domain::HardwareKind::Screw;
    case ConnectorType::None: break;
    }
    return domain::HardwareKind::Other;
}

struct Ctx {
    const Joint& joint;
    const Contact& contact;
    const Part& a; // project frame
    const Part& b;
    const domain::HardwareDefinition& def;
    const std::vector<double>& positions;
    std::string what() const { return def.name.empty() ? def.id.str() : def.name; }
    domain::HardwareInstance instance(Vec3 position, std::vector<domain::PartId> parts, std::string note) const {
        domain::HardwareInstance i;
        i.id = domain::HardwareInstanceId(joint.id);
        i.definition = def.id;
        i.quantity = static_cast<int>(positions.size());
        i.parts = std::move(parts);
        i.position = position;
        i.note = std::move(note);
        return i;
    }
};

/// Confirmat / dowel / screw in a butt joint: hardware::connectCorner once per position (a
/// 0.02 mm fastener zone centred on it), merged into one instance.
core::Result<hardware::Placement> buttFasteners(const Ctx& c) {
    domain::HardwareDefinition def = c.def;
    const bool screw = c.joint.connector.type == ConnectorType::Screw;
    if (screw) def.kind = domain::HardwareKind::Confirmat; // same drilling as a confirmat (keys of catalog.hpp)
    const bool through = def.kind == domain::HardwareKind::Confirmat;
    Writer w(c.joint.id);
    hardware::Placement out;
    for (const double s : c.positions) {
        const double u = machining::assemblyToFace(c.a, c.joint.a.face, c.contact.at(s, c.contact.width / 2)).u;
        hardware::CornerJointConfig cfg;
        cfg.instanceId = domain::HardwareInstanceId(c.joint.id);
        cfg.count = 1;
        cfg.minEndOffset = 0;
        cfg.maxSpacing = 1;
        cfg.contactTolerance = c.joint.tolerance;
        cfg.zone = machining::Range{u - 0.01, u + 0.01};
        auto r = hardware::connectCorner(c.b, c.a, def, cfg);
        if (!r) return err(kPlacementFailed, r.error().message);
        const auto* faceOps = r.value().operationsFor(c.b.id);
        const auto* edgeOps = r.value().operationsFor(c.a.id);
        if (faceOps == nullptr || edgeOps == nullptr || faceOps->size() != 1 || edgeOps->size() != 1 ||
            domain::faceOf(edgeOps->front()) != c.joint.a.face ||
            domain::faceOf(faceOps->front()) != (through ? machining::oppositeFace(c.joint.b.face) : c.joint.b.face))
            return err(kPlacementFailed, "The two panels touch in more than one place; the fasteners could not be "
                                         "assigned to the saved faces unambiguously.");
        w.addRenumbered(faceOps->front(), c.b.id);
        w.addRenumbered(edgeOps->front(), c.a.id);
        if (out.instances.empty()) {
            out.instances.push_back(r.value().instances.front());
            out.instances.front().quantity = static_cast<int>(c.positions.size());
            if (c.joint.connector.glue && c.joint.connector.type == ConnectorType::Dowel)
                out.instances.front().note += " (glued)";
        }
    }
    out.operations = w.take();
    return out;
}

core::Result<hardware::Placement> camLocks(const Ctx& c) {
    hardware::CamJointConfig cfg;
    cfg.instanceId = domain::HardwareInstanceId(c.joint.id);
    cfg.camFace = c.joint.connector.camFace;
    cfg.contactTolerance = c.joint.tolerance;
    for (const double s : c.positions)
        cfg.positions.push_back(machining::assemblyToFace(c.a, c.joint.a.face, c.contact.at(s, c.contact.width / 2)).u);
    auto r = hardware::connectCam(c.b, c.a, c.def, cfg);
    if (!r) return err(kPlacementFailed, r.error().message);
    const auto* edgeOps = r.value().operationsFor(c.a.id);
    if (edgeOps == nullptr || domain::faceOf(edgeOps->front()) != c.joint.a.face)
        return err(kPlacementFailed, "The two panels touch in more than one place; the cam connectors could not be "
                                     "assigned to the saved faces unambiguously.");
    return std::move(r.value());
}

core::Result<hardware::Placement> shelfPins(const Ctx& c) {
    auto d = param(c.def, hardware::keys::kHoleDiameter);
    auto depth = param(c.def, hardware::keys::kHoleDepth);
    if (!d) return d.error();
    if (!depth) return depth.error();
    for (const auto& diag : hardware::checkShelfPinFit(c.def, c.b))
        if (diag.severity == core::Severity::Error) return err(kPlacementFailed, diag.message);
    std::optional<Face> down;
    for (const Face f : {Face::A, Face::B})
        if (-machining::faceFrameInAssembly(c.a, f).toolDir.z < -1 + 1e-6) down = f;
    if (!down)
        return err(kPlacementFailed, "Shelf pins need a horizontal shelf, but no face of " + q(c.a) +
                                         " points straight down.");
    const double bottomZ = machining::faceFrameInAssembly(c.a, *down).origin.z;
    Writer w(c.joint.id);
    Vec3 first;
    for (std::size_t i = 0; i < c.positions.size(); ++i) {
        Vec3 p = c.contact.at(c.positions[i], 0);
        p.z = bottomZ - d.value() / 2;
        const auto fc = machining::assemblyToFace(c.b, c.joint.b.face, p);
        if (!onFace(c.b, c.joint.b.face, fc, d.value()))
            return err(kPlacementFailed, "The " + num(d.value()) + " mm shelf pin hole at (" + num(fc.u) + ", " +
                                             num(fc.v) + ") on face " + domain::toString(c.joint.b.face) + " of " +
                                             q(c.b) + " would not lie completely on the panel.");
        if (i == 0) first = p;
        w.add(c.b.id, Hole{c.joint.b.face, fc.u, fc.v, d.value(), depth.value(), false}, c.what() + ": pin hole");
    }
    hardware::Placement out;
    out.instances.push_back(c.instance(first, {c.b.id, c.a.id},
                                       "Shelf pins in face " + std::string(domain::toString(c.joint.b.face)) + " of " +
                                           q(c.b) + " under " + q(c.a)));
    out.operations = w.take();
    return out;
}

core::Result<hardware::Placement> faceScrews(const Ctx& c) {
    double len = 0, throughD = 0, pilotD = 0, extra = 0;
    for (auto [key, outp] : {std::pair{hardware::keys::kLength, &len}, std::pair{hardware::keys::kThroughDiameter, &throughD},
                             std::pair{hardware::keys::kPilotDiameter, &pilotD},
                             std::pair{hardware::keys::kPilotExtraDepth, &extra}}) {
        auto v = param(c.def, key);
        if (!v) return v.error();
        *outp = v.value();
    }
    if (len <= c.a.thickness)
        return err(kPlacementFailed, "The " + num(len) + " mm " + c.what() + " is not longer than " + q(c.a) + " (" +
                                         num(c.a.thickness) + " mm); it would not reach " + q(c.b) + ".");
    const double pilot = len - c.a.thickness + extra;
    if (pilot >= c.b.thickness - 2.0)
        return err(kPlacementFailed, "The " + num(pilot) + " mm pilot hole of " + c.what() + " would leave only " +
                                         num(c.b.thickness - pilot) + " mm of " + q(c.b) + " (" + num(c.b.thickness) +
                                         " mm thick; more than 2 mm must remain); use a shorter screw.");
    const Face head = machining::oppositeFace(c.joint.a.face);
    Writer w(c.joint.id);
    Vec3 first;
    for (std::size_t i = 0; i < c.positions.size(); ++i) {
        const Vec3 p = c.contact.at(c.positions[i], c.contact.width / 2);
        const auto ha = machining::assemblyToFace(c.a, head, p);
        const auto hb = machining::assemblyToFace(c.b, c.joint.b.face, p);
        if (!onFace(c.a, head, ha, throughD) || !onFace(c.b, c.joint.b.face, hb, pilotD))
            return err(kPlacementFailed, "A screw hole at " + num(c.positions[i]) + " mm along the contact of " +
                                             q(c.a) + " and " + q(c.b) + " would not lie completely on the panels.");
        if (i == 0) first = p;
        w.add(c.a.id, Hole{head, ha.u, ha.v, throughD, 0.0, true}, c.what() + ": through hole");
        w.add(c.b.id, Hole{c.joint.b.face, hb.u, hb.v, pilotD, pilot, false}, c.what() + ": pilot hole");
    }
    hardware::Placement out;
    out.instances.push_back(c.instance(first, {c.a.id, c.b.id},
                                       "Screws through face " + std::string(domain::toString(head)) + " of " + q(c.a) +
                                           " into face " + domain::toString(c.joint.b.face) + " of " + q(c.b)));
    out.operations = w.take();
    return out;
}

core::Result<hardware::Placement> edgeDowels(const Ctx& c) {
    auto d = param(c.def, hardware::keys::kDiameter);
    auto depth = param(c.def, hardware::keys::kEdgeDepth);
    if (!d) return d.error();
    if (!depth) return depth.error();
    const double wall = hardware::FitOptions{}.minEdgeWall;
    if (d.value() + 2 * wall > c.contact.width + core::kLengthEps)
        return err(kPlacementFailed, "The " + num(d.value()) + " mm dowel needs " + num(d.value() + 2 * wall) +
                                         " mm of common edge thickness, but the edges of " + q(c.a) + " and " + q(c.b) +
                                         " share only " + num(c.contact.width) + " mm.");
    for (const auto* end : {&c.joint.a, &c.joint.b}) {
        const Part& p = end == &c.joint.a ? c.a : c.b;
        const double behind = machining::faceExtents(p, end->face).materialDepth;
        if (depth.value() >= behind)
            return err(kPlacementFailed, "The " + num(depth.value()) + " mm dowel hole is deeper than " + q(p) + " (" +
                                             num(behind) + " mm behind edge " + domain::toString(end->face) + ").");
    }
    Writer w(c.joint.id);
    Vec3 first;
    for (std::size_t i = 0; i < c.positions.size(); ++i) {
        const Vec3 p = c.contact.at(c.positions[i], c.contact.width / 2);
        const auto ha = machining::assemblyToFace(c.a, c.joint.a.face, p);
        const auto hb = machining::assemblyToFace(c.b, c.joint.b.face, p);
        if (i == 0) first = p;
        w.add(c.a.id, Hole{c.joint.a.face, ha.u, ha.v, d.value(), depth.value(), false}, c.what() + ": edge hole");
        w.add(c.b.id, Hole{c.joint.b.face, hb.u, hb.v, d.value(), depth.value(), false}, c.what() + ": edge hole");
    }
    hardware::Placement out;
    std::string note = "Dowels joining edge " + std::string(domain::toString(c.joint.a.face)) + " of " + q(c.a) +
                       " and edge " + domain::toString(c.joint.b.face) + " of " + q(c.b);
    if (c.joint.connector.glue) note += " (glued)";
    out.instances.push_back(c.instance(first, {c.a.id, c.b.id}, std::move(note)));
    out.operations = w.take();
    return out;
}

struct Located {
    const domain::Assembly* assembly = nullptr;
    const Part* part = nullptr;
};
Located locate(const domain::Model& model, const JointEnd& end) {
    const domain::Assembly* a = model.findAssembly(domain::AssemblyId(end.item));
    if (a == nullptr) return {};
    return {a, a->findPart(domain::PartId(end.part))};
}

std::string describe(const Joint& j) {
    return "Joint '" + j.id + "' (" + toString(j.connector.type) + ", face " + domain::toString(j.a.face) + " of '" +
           j.a.part + "' to face " + domain::toString(j.b.face) + " of '" + j.b.part + "')";
}

/// Companion dowels of a cam joint (ConnectorSettings::addDowels): butt dowels of the library's
/// default dowel at companionDowelPositions, as instance "<joint>.dowels".
core::Result<hardware::Placement> companionDowels(const domain::Model& model, const Joint& joint,
                                                  const Contact& contact, const Part& a, const Part& b,
                                                  const std::vector<double>& camPositions) {
    const std::string dowelId = defaultHardwareId(ConnectorType::Dowel);
    const domain::HardwareDefinition* def = nullptr;
    for (const auto& h : model.hardwareCatalog)
        if (h.id.str() == dowelId) def = &h;
    if (def == nullptr)
        return err(kHardwareMissing, describe(joint) + " adds dowels beside the cam locks, but the dowel '" + dowelId +
                                         "' is not in the project's hardware library; add it to the library.");
    auto positions = companionDowelPositions(contact.length, camPositions, joint.connector.dowelOffset);
    if (!positions) return err(kPlacementFailed, positions.error().message);
    Joint dowelJoint = joint;
    dowelJoint.id = joint.id + ".dowels";
    dowelJoint.connector.type = ConnectorType::Dowel;
    dowelJoint.connector.addDowels = false;
    return buttFasteners(Ctx{dowelJoint, contact, a, b, *def, positions.value()});
}

} // namespace

core::Result<JointOutput> evaluateJoint(const domain::Model& model, const Joint& joint) {
    if (auto v = validateJoint(joint); !v) return err(kInvalid, v.error().message);
    const Located la = locate(model, joint.a), lb = locate(model, joint.b);
    for (const auto& [loc, end] : {std::pair{la, &joint.a}, std::pair{lb, &joint.b}})
        if (loc.part == nullptr)
            return err(kMissingPart, describe(joint) + " refers to part '" + end->part + "' of item '" + end->item +
                                         "', which is not in the model (removed, renamed or not generated); the "
                                         "joint produces no connectors.");
    const Part a = detail::inProjectFrame(*la.assembly, *la.part);
    const Part b = detail::inProjectFrame(*lb.assembly, *lb.part);
    auto contact = contactBetween(a, joint.a.face, b, joint.b.face, joint.tolerance);
    if (!contact)
        return err(kNoContact, describe(joint) + " has no contact any more: " + contact.error().message +
                                   " Move the panels back together or remove the joint.");
    JointOutput out;
    out.contact = contact.value();
    out.contact.a.item = joint.a.item;
    out.contact.b.item = joint.b.item;
    if (joint.connector.type == ConnectorType::None) return out;

    const std::string defId = hardwareIdOf(joint.connector);
    const domain::HardwareDefinition* def = nullptr;
    for (const auto& h : model.hardwareCatalog)
        if (h.id.str() == defId) def = &h;
    if (def == nullptr)
        return err(kHardwareMissing, describe(joint) + " uses hardware '" + defId +
                                         "', which is not in the project's hardware library; add it to the library.");
    if (def->kind != kindFor(joint.connector.type))
        return err(kPlacementFailed, describe(joint) + ": hardware '" + defId + "' is of kind " +
                                         domain::toString(def->kind) + ", but a " + toString(joint.connector.type) +
                                         " joint needs kind " + domain::toString(kindFor(joint.connector.type)) + ".");
    auto positions = connectorPositions(out.contact.length, joint.connector);
    if (!positions) return err(kPlacementFailed, describe(joint) + ": " + positions.error().message);

    const Ctx ctx{joint, out.contact, a, b, *def, positions.value()};
    core::Result<hardware::Placement> placed = err(kInvalid, "unsupported");
    switch (joint.kind) {
    case ContactKind::EdgeToFace:
        if (joint.connector.type == ConnectorType::CamLock) placed = camLocks(ctx);
        else if (joint.connector.type == ConnectorType::ShelfPin) placed = shelfPins(ctx);
        else placed = buttFasteners(ctx);
        break;
    case ContactKind::FaceToFace: placed = faceScrews(ctx); break;
    case ContactKind::EdgeToEdge: placed = edgeDowels(ctx); break;
    }
    if (placed && joint.connector.type == ConnectorType::CamLock && joint.connector.addDowels) {
        if (auto dowels = companionDowels(model, joint, out.contact, a, b, positions.value()); !dowels) {
            placed = dowels.error();
        } else {
            for (auto& i : dowels.value().instances) placed.value().instances.push_back(std::move(i));
            for (auto& po : dowels.value().operations) {
                auto same = std::find_if(placed.value().operations.begin(), placed.value().operations.end(),
                                         [&](const hardware::PartOperations& x) { return x.part == po.part; });
                if (same == placed.value().operations.end()) placed.value().operations.push_back(std::move(po));
                else same->operations.insert(same->operations.end(), po.operations.begin(), po.operations.end());
            }
        }
    }
    if (!placed) {
        if (placed.error().context == kPlacementFailed && placed.error().message.rfind("Joint '", 0) != 0)
            return err(kPlacementFailed, describe(joint) + ": " + placed.error().message);
        return placed.error();
    }
    out.placement = std::move(placed.value());
    return out;
}

core::Diagnostics applyJoints(const Project& project, domain::Model& model) {
    core::Diagnostics out;
    for (const Joint& joint : project.joints) {
        auto r = evaluateJoint(model, joint);
        if (!r) {
            out.push_back({core::Severity::Warning, r.error().context, r.error().message, joint.id});
            continue;
        }
        hardware::Placement& placement = r.value().placement;
        if (placement.instances.empty()) continue;
        domain::Assembly* owner = nullptr;
        for (auto& asmb : model.assemblies)
            if (asmb.id.str() == joint.a.item) owner = &asmb;
        bool clash = false;
        for (const auto& existing : owner->hardware) clash = clash || existing.id.str() == joint.id;
        if (clash) {
            out.push_back({core::Severity::Warning, kInvalid,
                           describe(joint) + ": item '" + joint.a.item +
                               "' already has a hardware instance with this id; rename the joint.",
                           joint.id});
            continue;
        }
        const geometry::Transform toAssembly = owner->placement.inverse();
        for (auto inst : placement.instances) {
            inst.position = toAssembly.applyPoint(inst.position);
            owner->hardware.push_back(std::move(inst));
        }
        for (auto& po : placement.operations)
            for (const auto* end : {&joint.a, &joint.b}) {
                if (end->part != po.part.str()) continue;
                for (auto& asmb : model.assemblies) {
                    if (asmb.id.str() != end->item) continue;
                    if (Part* part = asmb.findPart(po.part))
                        part->operations.insert(part->operations.end(), po.operations.begin(), po.operations.end());
                }
                break;
            }
    }
    return out;
}

} // namespace fos::project
