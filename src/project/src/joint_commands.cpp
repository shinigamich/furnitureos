// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/project/joint_commands.hpp"

#include "fos/core/units.hpp"
#include "fos/furniture/edit.hpp"
#include "fos/machining/face.hpp"
#include "fos/project/resolve.hpp"
#include "joints_internal.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <set>

namespace fos::project {
namespace {

bool sameEnds(const Joint& x, const Joint& y) {
    if (x.kind != y.kind) return false;
    if (x.a == y.a && x.b == y.b) return true;
    return x.kind != ContactKind::EdgeToFace && x.a == y.b && x.b == y.a;
}

/// Item ids in project order.
std::vector<std::string> ordered(const Project& p, const std::set<std::string>& ids) {
    std::vector<std::string> out;
    for (const Item& i : p.items)
        if (ids.count(i.id()) != 0) out.push_back(i.id());
    return out;
}

/// Upserts one joint; records touched items and whether the library changed.
core::Result<void> upsert(Project& p, Joint joint, std::set<std::string>& touched, bool& libraries) {
    for (const JointEnd* e : {&joint.a, &joint.b})
        if (p.findItem(e->item) == nullptr)
            return core::makeError(core::ErrorCode::NotFound,
                                   "The project has no furniture item \"" + e->item + "\" for the joint.", e->item);
    Joint* target = nullptr;
    if (joint.id.empty()) {
        for (Joint& j : p.joints)
            if (sameEnds(j, joint)) target = &j;
        joint.id = target != nullptr ? target->id : newJointId(p);
    } else {
        for (Joint& j : p.joints)
            if (j.id == joint.id) target = &j;
    }
    if (auto v = validateJoint(joint); !v) return v.error();
    for (const Joint& j : p.joints)
        if (&j != target && sameEnds(j, joint))
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "Joint '" + j.id + "' already connects these two faces; edit or remove it first.",
                                   j.id);
    std::vector<std::string> needed;
    if (joint.connector.type != ConnectorType::None) needed.push_back(hardwareIdOf(joint.connector));
    if (joint.connector.addDowels) needed.push_back(defaultHardwareId(ConnectorType::Dowel));
    for (const std::string& hw : needed) {
        const bool present = std::any_of(p.libraries.hardware.begin(), p.libraries.hardware.end(),
                                         [&](const domain::HardwareDefinition& d) { return d.id.str() == hw; });
        if (!present) {
            auto def = genericJointHardware(hw);
            if (!def)
                return core::makeError(core::ErrorCode::NotFound,
                                       "Joint '" + joint.id + "' uses hardware '" + hw +
                                           "', which is neither in the library nor a built-in generic fitting.",
                                       hw);
            p.libraries.hardware.push_back(def.value());
            libraries = true;
        }
    }
    touched.insert(joint.a.item);
    touched.insert(joint.b.item);
    if (target != nullptr) *target = std::move(joint);
    else p.joints.push_back(std::move(joint));
    return {};
}

Affected affected(const Project& p, const std::set<std::string>& touched, bool libraries) {
    Affected a;
    a.items = ordered(p, touched);
    a.libraries = libraries;
    return a;
}

std::string num(double v) { return core::formatLength(v, 2); }

const Joint* jointOrNull(const Project& p, const std::string& id) { return findJointById(p, id); }

core::Error unknownJoint(const std::string& id) {
    return core::makeError(core::ErrorCode::NotFound, "The project has no joint \"" + id + "\".", id);
}

/// Bounding box of a part in the project frame.
struct PartBox {
    geometry::Vec3 min{1e300, 1e300, 1e300}, max{-1e300, -1e300, -1e300};
};
std::optional<PartBox> projectBox(const domain::Model& model, const JointEnd& end) {
    const domain::Assembly* a = model.findAssembly(domain::AssemblyId(end.item));
    const domain::Part* part = a == nullptr ? nullptr : a->findPart(domain::PartId(end.part));
    if (part == nullptr) return std::nullopt;
    const domain::Part p = detail::inProjectFrame(*a, *part);
    PartBox b;
    for (int i = 0; i < 8; ++i) {
        const geometry::Vec3 c =
            p.placement.applyPoint({(i & 1) ? p.length : 0.0, (i & 2) ? p.width : 0.0, (i & 4) ? p.thickness : 0.0});
        b.min = {std::min(b.min.x, c.x), std::min(b.min.y, c.y), std::min(b.min.z, c.z)};
        b.max = {std::max(b.max.x, c.x), std::max(b.max.y, c.y), std::max(b.max.z, c.z)};
    }
    return b;
}

double axisOf(const geometry::Vec3& v, int k) { return k == 0 ? v.x : k == 1 ? v.y : v.z; }

} // namespace

core::Result<std::vector<Joint>> oppositeEndJoints(const Project& project, const domain::Model& model,
                                                   const std::string& jointId) {
    const Joint* j = jointOrNull(project, jointId);
    if (j == nullptr) return unknownJoint(jointId);
    if (j->kind == ContactKind::FaceToFace)
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "Joint '" + jointId + "' joins two faces; only joints on an edge of a panel can be "
                               "copied to the opposite edge.", jointId);
    const domain::Face opposite = machining::oppositeFace(j->a.face);
    ContactOptions options;
    options.tolerance = j->tolerance;
    std::vector<Joint> out;
    for (const Contact& c : detectContacts(project, model, options)) {
        const JointEnd* mine = nullptr;
        const JointEnd* other = nullptr;
        if (c.a.item == j->a.item && c.a.part == j->a.part && c.a.face == opposite) {
            mine = &c.a;
            other = &c.b;
        } else if (c.kind == ContactKind::EdgeToEdge && c.b.item == j->a.item && c.b.part == j->a.part &&
                   c.b.face == opposite) {
            mine = &c.b;
            other = &c.a;
        }
        if (mine == nullptr || !connectorSupported(c.kind, j->connector.type)) continue;
        Joint copy = jointFromContact(c, j->connector);
        copy.a = *mine; // the panel of the original joint stays end a
        copy.b = *other;
        copy.tolerance = j->tolerance;
        out.push_back(std::move(copy));
    }
    if (out.empty())
        return core::makeError(core::ErrorCode::ConstraintViolation,
                               "No panel that can take " + std::string(toString(j->connector.type)) +
                                   " connectors touches edge " + domain::toString(opposite) + " of '" + j->a.part +
                                   "' (opposite to edge " + domain::toString(j->a.face) + " of joint '" + jointId +
                                   "', contact tolerance " + num(j->tolerance) + " mm).",
                               jointId);
    return out;
}

core::Result<Joint> mirroredJoint(const Project& project, const domain::Model& model, const std::string& jointId) {
    const Joint* j = jointOrNull(project, jointId);
    if (j == nullptr) return unknownJoint(jointId);
    if (j->kind != ContactKind::EdgeToFace)
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "Joint '" + jointId + "' is not an edge-to-face joint; only the edge of a panel on the "
                               "face of another one can be mirrored to the symmetric panel.", jointId);
    auto own = evaluateJoint(model, *j);
    if (!own) return core::makeError(core::ErrorCode::ConstraintViolation, own.error().message, jointId);
    const auto box = projectBox(model, j->b);
    if (!box) return core::makeError(core::ErrorCode::NotFound, "Part '" + j->b.part + "' is not in the model.", jointId);
    const Contact& c0 = own.value().contact;
    const geometry::Vec3 centre = c0.at(c0.length / 2, c0.width / 2);
    ContactOptions options;
    options.tolerance = j->tolerance;
    const std::vector<Contact> contacts = detectContacts(project, model, options);
    const double match = 1.0 + j->tolerance;
    std::string tried;
    for (int k = 0; k < 3; ++k) {
        if (std::abs(axisOf(c0.normal, k)) > 0.5) continue; // the axis across b's face
        const double mid = (axisOf(box->min, k) + axisOf(box->max, k)) / 2;
        if (std::abs(axisOf(centre, k) - mid) <= j->tolerance) continue; // the contact lies on the middle
        geometry::Vec3 target = centre;
        const double mirrored = 2 * mid - axisOf(centre, k);
        (k == 0 ? target.x : k == 1 ? target.y : target.z) = mirrored;
        tried += std::string(tried.empty() ? "" : " or ") + "(" + num(target.x) + ", " + num(target.y) + ", " +
                 num(target.z) + ")";
        for (const Contact& c : contacts) {
            if (c.kind != ContactKind::EdgeToFace || !(c.b == j->b) || (c.a.item == j->a.item && c.a.part == j->a.part))
                continue;
            const geometry::Vec3 m = c.at(c.length / 2, c.width / 2);
            if (std::abs(m.x - target.x) > match || std::abs(m.y - target.y) > match || std::abs(m.z - target.z) > match)
                continue;
            Joint copy = jointFromContact(c, j->connector);
            copy.tolerance = j->tolerance;
            return copy;
        }
    }
    return core::makeError(core::ErrorCode::ConstraintViolation,
                           tried.empty()
                               ? "Joint '" + jointId + "' lies on the middle of '" + j->b.part +
                                     "'; there is no symmetric position to mirror it to."
                               : "No other panel's edge touches face " + std::string(domain::toString(j->b.face)) +
                                     " of '" + j->b.part + "' at the mirrored position " + tried + " (project frame, mm).",
                           jointId);
}

namespace {

std::optional<furniture::JointFastener> cabinetFastener(ConnectorType t) {
    switch (t) {
    case ConnectorType::None: return furniture::JointFastener::None;
    case ConnectorType::Confirmat: return furniture::JointFastener::Confirmat;
    case ConnectorType::Dowel: return furniture::JointFastener::Dowel;
    default: return std::nullopt;
    }
}

/// Replaces fastener `from` by `to` in the construction and all drawer boxes; returns the count.
int replaceInCabinet(furniture::CabinetDefinition& d, furniture::JointFastener from, furniture::JointFastener to) {
    int n = 0;
    for (furniture::JointFastener* f : {&d.construction.topFastener, &d.construction.bottomFastener,
                                        &d.construction.dividerFastener})
        if (*f == from) {
            *f = to;
            ++n;
        }
    std::vector<furniture::Section*> stack{&d.interior};
    while (!stack.empty()) {
        furniture::Section* s = stack.back();
        stack.pop_back();
        if (s->front) {
            if (s->front->drawerBox && s->front->drawerBox->joint == from) {
                s->front->drawerBox->joint = to;
                ++n;
            }
            for (auto& box : s->front->drawerBoxes)
                if (box && box->joint == from) {
                    box->joint = to;
                    ++n;
                }
        }
        if (s->innerDrawers && s->innerDrawers->joint == from) {
            s->innerDrawers->joint = to;
            ++n;
        }
        for (auto& c : s->children) stack.push_back(&c);
    }
    return n;
}

} // namespace

std::string newJointId(const Project& project) {
    std::set<std::string> used;
    for (const Joint& j : project.joints) used.insert(j.id);
    for (int n = 1;; ++n) {
        std::string id = "joint." + std::to_string(n);
        if (used.count(id) == 0) return id;
    }
}

namespace commands {

Command setJoint(Joint joint) {
    const std::string a = joint.a.item, b = joint.b.item;
    Command c;
    c.label = {"Connect {0} and {1}", {a, b}};
    c.apply = [joint = std::move(joint)](Project& p) -> core::Result<Affected> {
        std::set<std::string> touched;
        bool libs = false;
        if (auto r = upsert(p, joint, touched, libs); !r) return r.error();
        return affected(p, touched, libs);
    };
    return c;
}

Command setJoints(std::vector<Joint> joints) {
    Command c;
    c.label = {"Connect panels ({0} joints)", {std::to_string(joints.size())}};
    c.apply = [joints = std::move(joints)](Project& p) -> core::Result<Affected> {
        std::set<std::string> touched;
        bool libs = false;
        for (const Joint& j : joints)
            if (auto r = upsert(p, j, touched, libs); !r) return r.error();
        return affected(p, touched, libs);
    };
    return c;
}

Command removeJoint(std::string jointId) {
    Command c;
    c.label = {"Remove joint {0}", {jointId}};
    c.apply = [jointId](Project& p) -> core::Result<Affected> {
        const auto it = std::find_if(p.joints.begin(), p.joints.end(), [&](const Joint& j) { return j.id == jointId; });
        if (it == p.joints.end())
            return core::makeError(core::ErrorCode::NotFound, "The project has no joint \"" + jointId + "\".", jointId);
        std::set<std::string> touched{it->a.item, it->b.item};
        p.joints.erase(it);
        return affected(p, touched, false);
    };
    return c;
}

Command autoConnect(std::vector<std::string> itemIds, ConnectorSettings settings, double tolerance) {
    Command c;
    c.label = {"Connect panels with {0}", {toString(settings.type)}};
    c.apply = [itemIds = std::move(itemIds), settings, tolerance](Project& p) -> core::Result<Affected> {
        auto resolved = resolve(p);
        if (!resolved) return resolved.error();
        ContactOptions options;
        options.tolerance = tolerance;
        options.items = itemIds;
        std::set<std::string> touched;
        bool libs = false;
        int connected = 0;
        for (const Contact& contact : detectContacts(p, resolved.value().model, options)) {
            if (!connectorSupported(contact.kind, settings.type)) continue;
            Joint j = jointFromContact(contact, settings);
            j.tolerance = tolerance;
            if (auto r = upsert(p, std::move(j), touched, libs); !r) return r.error();
            ++connected;
        }
        if (connected == 0)
            return core::makeError(core::ErrorCode::ConstraintViolation,
                                   std::string("No contact between the panels can take ") + toString(settings.type) +
                                       " connectors (contact tolerance " + core::formatLength(tolerance, 2) + " mm).");
        return affected(p, touched, libs);
    };
    return c;
}

Command copyJointToOppositeEnd(std::string jointId) {
    Command c;
    c.label = {"Copy joint {0} to the opposite end", {jointId}};
    c.apply = [jointId](Project& p) -> core::Result<Affected> {
        auto resolved = resolve(p);
        if (!resolved) return resolved.error();
        auto joints = oppositeEndJoints(p, resolved.value().model, jointId);
        if (!joints) return joints.error();
        std::set<std::string> touched;
        bool libs = false;
        for (Joint& j : joints.value())
            if (auto r = upsert(p, std::move(j), touched, libs); !r) return r.error();
        return affected(p, touched, libs);
    };
    return c;
}

Command mirrorJoint(std::string jointId) {
    Command c;
    c.label = {"Mirror joint {0} to the symmetric panel", {jointId}};
    c.apply = [jointId](Project& p) -> core::Result<Affected> {
        auto resolved = resolve(p);
        if (!resolved) return resolved.error();
        auto joint = mirroredJoint(p, resolved.value().model, jointId);
        if (!joint) return joint.error();
        std::set<std::string> touched;
        bool libs = false;
        if (auto r = upsert(p, std::move(joint).value(), touched, libs); !r) return r.error();
        return affected(p, touched, libs);
    };
    return c;
}

Command replaceConnectors(ConnectorReplacement rep) {
    Command c;
    c.label = {"Replace {0} with {1}", {toString(rep.from), toString(rep.to)}};
    c.apply = [rep](Project& p) -> core::Result<Affected> {
        if (rep.from == rep.to && rep.toHardwareId.empty() && !rep.addDowels)
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   std::string("Nothing to replace: ") + toString(rep.from) + " would stay " +
                                       toString(rep.to) + ".");
        if (rep.addDowels && rep.to != ConnectorType::CamLock)
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   std::string("Companion dowels go only with cam locks, not with ") + toString(rep.to) +
                                       " connectors.");
        for (const std::string& id : rep.itemIds)
            if (p.findItem(id) == nullptr)
                return core::makeError(core::ErrorCode::NotFound, "The project has no furniture item \"" + id + "\".", id);
        const std::set<std::string> scope(rep.itemIds.begin(), rep.itemIds.end());
        const auto inScope = [&](const std::string& item) { return scope.empty() || scope.count(item) != 0; };
        std::set<std::string> touched;
        bool libs = false;
        int replaced = 0;
        std::vector<Joint> changed;
        for (const Joint& j : p.joints) {
            if (j.connector.type != rep.from || !(inScope(j.a.item) || inScope(j.b.item))) continue;
            if (!connectorSupported(j.kind, rep.to)) continue;
            Joint n = j;
            n.connector.type = rep.to;
            n.connector.hardwareId = rep.toHardwareId;
            n.connector.addDowels = rep.addDowels;
            changed.push_back(std::move(n));
        }
        for (Joint& j : changed) {
            if (auto r = upsert(p, std::move(j), touched, libs); !r) return r.error();
            ++replaced;
        }
        const auto from = cabinetFastener(rep.from), to = cabinetFastener(rep.to);
        if (from && to && *from != *to)
            for (Item& item : p.items) {
                furniture::CabinetDefinition* cab = item.cabinet();
                if (cab == nullptr || !inScope(item.id())) continue;
                int n = 0;
                auto r = furniture::applyEdit(*cab, p.libraries, [&](furniture::CabinetDefinition& d) -> core::Result<void> {
                    n = replaceInCabinet(d, *from, *to);
                    return {};
                });
                if (!r) return r.error();
                if (n > 0) {
                    touched.insert(item.id());
                    replaced += n;
                }
            }
        if (replaced == 0)
            return core::makeError(core::ErrorCode::ConstraintViolation,
                                   std::string("Nothing in ") + (scope.empty() ? "the project" : "the selection") +
                                       " uses " + toString(rep.from) + " connectors that can become " +
                                       toString(rep.to) + ".");
        return affected(p, touched, libs);
    };
    return c;
}

} // namespace commands
} // namespace fos::project
