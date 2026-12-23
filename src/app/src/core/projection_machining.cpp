// SPDX-License-Identifier: AGPL-3.0-only
// Machining in a projection view: projection, picking and the edits of free-panel user operations.
#include "fos/app/projection_machining.hpp"

#include "projection_edit_detail.hpp"

#include "fos/domain/bend.hpp"
#include "fos/geometry/contour.hpp"
#include "fos/geometry/polygon.hpp"
#include "fos/machining/face.hpp"
#include "fos/machining/validation.hpp"
#include "fos/project/explode.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>

namespace fos::app {
namespace {

using geometry::Rect2;
using geometry::Vec2;
using geometry::Vec3;
using projection_detail::invalid;
using projection_detail::mmText;
using project::FaceAxis;
using project::HoleRow;
using project::PanelGroove;
using project::PanelOperation;
using project::RectPocket;

constexpr double kEps = 1e-6;
constexpr double kAlong = 1.0; // A drawn line may be this far off a panel edge direction, mm.

std::string faceName(domain::Face f) { return std::string("face ") + domain::toString(f); }
std::string pointText(Vec2 p) { return "(" + mmText(p.x) + ", " + mmText(p.y) + ")"; }

/// A generated part with its frame -> project frame transform.
struct Placed {
    const domain::Part* part = nullptr;
    geometry::Transform world;
};

bool squareToAxes(const geometry::Transform& t) {
    for (const Vec3 a : {t.xAxis, t.yAxis, t.zAxis})
        for (const double c : {a.x, a.y, a.z})
            if (std::abs(c) > 1e-9 && std::abs(std::abs(c) - 1.0) > 1e-9) return false;
    return true;
}

/// Project point of the flat face position (u, v) at `depth` behind `face`.
Vec3 worldPoint(const Placed& p, domain::Face face, double u, double v, double depth) {
    Vec3 q = machining::faceToPart(*p.part, face, u, v, depth);
    if (domain::isBent(*p.part)) q = domain::bendPoint(*p.part, q);
    return p.world.applyPoint(q);
}

Vec3 worldToolDirection(const Placed& p, domain::Face face, double u, double v) {
    Vec3 d = machining::faceFrame(*p.part, face).toolDir;
    if (domain::isBent(*p.part))
        d = domain::bendVector(*p.part, machining::faceToPart(*p.part, face, u, v, 0).x, d);
    return p.world.applyVector(d);
}

const domain::Assembly* assemblyOf(const project::Resolved& resolved, const std::string& itemId) {
    for (const auto& a : resolved.model.assemblies)
        if (a.id.str() == itemId) return &a;
    return nullptr;
}

/// Domain operation id -> (user operation id, row index) of a free panel.
std::map<std::string, std::pair<std::string, int>> userIds(const project::PanelItem& item, const domain::Part& part) {
    std::map<std::string, std::pair<std::string, int>> out;
    for (const PanelOperation& op : item.operations) {
        const auto e = project::expandPanelOperations({op}, part.id, part.length, part.width, part.thickness);
        if (!e) continue;
        const bool row = std::holds_alternative<HoleRow>(op.shape);
        int k = 0;
        for (const auto& d : e.value()) out[d.id.str()] = {op.id, row ? k++ : -1};
    }
    return out;
}

void projectFeature(ProjectedMachining& m, const Placed& p, ProjectionView view, const domain::Operation& op) {
    const auto toViewer = drawings::viewBasis(toViewKind(view)).toViewer;
    const domain::Face face = domain::faceOf(op);
    const double material = machining::faceExtents(*p.part, face).materialDepth;
    m.face = face;

    std::vector<Vec2> outline; // Face coordinates: the footprint on the face.
    Vec2 mid{};
    if (const auto* h = std::get_if<domain::Hole>(&op.shape)) {
        m.kind = MachiningKind::Hole;
        m.through = h->through;
        m.diameter = h->diameter;
        m.depth = h->through ? material : h->depth;
        mid = {h->u, h->v};
        const double r = h->diameter / 2;
        outline = {{h->u - r, h->v}, {h->u, h->v - r}, {h->u + r, h->v}, {h->u, h->v + r}};
    } else if (const auto* g = std::get_if<domain::Groove>(&op.shape)) {
        m.kind = MachiningKind::Groove;
        m.width = g->width;
        m.depth = g->depth;
        const Vec2 a{g->u1, g->v1}, b{g->u2, g->v2};
        mid = (a + b) * 0.5;
        const double len = geometry::length(b - a);
        const Vec2 n = len > 0 ? Vec2{-(b.y - a.y), b.x - a.x} * (g->width / 2 / len) : Vec2{};
        outline = {a - n, b - n, b + n, a + n};
        m.lineStart = toView(view, worldPoint(p, face, a.x, a.y, 0));
        m.lineEnd = toView(view, worldPoint(p, face, b.x, b.y, 0));
    } else {
        const auto& k = std::get<domain::Pocket>(op.shape);
        m.kind = MachiningKind::Pocket;
        m.through = k.through;
        m.depth = k.through ? material : k.depth;
        outline = k.contour;
        Rect2 box;
        for (const Vec2 q : outline) box.expand(q);
        mid = box.center();
    }

    const double facing = geometry::dot(worldToolDirection(p, face, mid.x, mid.y), toViewer);
    m.side = std::abs(facing) < 1.0 - 1e-6;
    m.hidden = !m.side && facing > 0 && !m.through;
    m.centre = toView(view, worldPoint(p, face, mid.x, mid.y, 0));
    if (m.kind == MachiningKind::Hole && !m.side) {
        const double r = m.diameter / 2;
        m.rect = {{m.centre.x - r, m.centre.y - r}, {m.centre.x + r, m.centre.y + r}};
        return;
    }
    // Across a bend straight edges become arcs: subdivide them.
    const int steps = domain::isBent(*p.part) && m.kind != MachiningKind::Hole ? 16 : 1;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const Vec2 a = outline[i], b = outline[(i + 1) % outline.size()];
        for (int s = 0; s < steps; ++s) {
            const Vec2 q = a + (b - a) * (static_cast<double>(s) / steps);
            const Vec2 front = toView(view, worldPoint(p, face, q.x, q.y, 0));
            m.rect.expand(front);
            if (m.side)
                m.rect.expand(toView(view, worldPoint(p, face, q.x, q.y, m.depth)));
            else
                m.polygon.push_back(front);
        }
    }
}

// --------------------------------------------------------------------- the panel being edited

struct Target {
    const project::Item* item = nullptr;
    const project::PanelItem* panel = nullptr;
    Placed placed;
    /// The panel's name; a cabinet part goes by its own.
    std::string name() const { return "'" + (panel != nullptr ? item->name() : placed.part->name) + "'"; }
};

/// Flat, square to the axes and no glass.
core::Result<void> machinable(const Target& t) {
    if (domain::isGlassPane(*t.placed.part))
        return invalid(t.name() + " is a glass pane: it is ordered finished and not machined in the workshop.",
                       t.item->id());
    if (t.placed.part->bend)
        return invalid(t.name() + " is a bent panel; place its machining in the panel machining editor (flat blank).",
                       t.item->id());
    if (!squareToAxes(t.placed.world))
        return invalid(t.name() + " is not placed square to the project axes; use the panel machining editor.",
                       t.item->id());
    return {};
}

/// The free panel `itemId` as it may take new or moved machining.
core::Result<Target> target(const project::Project& project, const project::Resolved& resolved,
                            const std::string& itemId) {
    Target t;
    t.item = project.findItem(itemId);
    if (t.item == nullptr)
        return core::makeError(core::ErrorCode::NotFound, "The project has no furniture item \"" + itemId + "\".", itemId);
    if (t.item->cabinet() != nullptr)
        return invalid("'" + t.item->name() + "' is a cabinet; convert it to panels first to machine its parts by hand.",
                       itemId);
    t.panel = t.item->panel();
    if (t.panel == nullptr)
        return invalid("'" + t.item->name() + "' is not a panel; only panels can be machined.", itemId);
    const domain::Assembly* a = assemblyOf(resolved, itemId);
    t.placed.part = a != nullptr ? a->findPart(t.panel->panel.id) : nullptr;
    if (t.placed.part == nullptr)
        return core::makeError(core::ErrorCode::NotFound, "Panel " + t.name() + " was not generated.", itemId);
    t.placed.world = a->placement * t.placed.part->placement;
    if (auto r = machinable(t); !r) return r.error();
    return t;
}

/// The face turned towards the viewer.
domain::Face facingFace(const Target& t, ProjectionView view) {
    const Vec3 toViewer = drawings::viewBasis(toViewKind(view)).toViewer;
    for (const auto f : {domain::Face::A, domain::Face::B, domain::Face::L1, domain::Face::L2, domain::Face::W1,
                         domain::Face::W2})
        if (geometry::dot(worldToolDirection(t.placed, f, 0, 0), toViewer) < -0.5) return f;
    return domain::Face::A; // Not reached for a panel square to the axes.
}

/// Directions of the face's u and v axes in the view (unit, along u or v of the view).
std::pair<Vec2, Vec2> faceAxesInView(const Target& t, ProjectionView view, domain::Face face) {
    const auto fr = machining::faceFrame(*t.placed.part, face);
    return {toView(view, t.placed.world.applyVector(fr.uAxis)), toView(view, t.placed.world.applyVector(fr.vAxis))};
}

/// Face coordinates of a view point on a face turned towards the viewer.
Vec2 toFace(const Target& t, ProjectionView view, domain::Face face, Vec2 point) {
    const Vec2 d = point - toView(view, worldPoint(t.placed, face, 0, 0, 0));
    const auto [u, v] = faceAxesInView(t, view, face);
    const auto clean = [](double x) { return std::round(x * 1e6) / 1e6; };
    return {clean(geometry::dot(d, u)), clean(geometry::dot(d, v))};
}

geometry::Polygon2 tessellated(const geometry::Contour& c) { return geometry::tessellate(c, 0.1); }

/// "The hole Ø5 at (37, 100)": for messages.
std::string describe(const domain::Operation& d) {
    if (const auto* h = std::get_if<domain::Hole>(&d.shape))
        return "The hole Ø" + mmText(h->diameter) + " at " + pointText({h->u, h->v});
    if (const auto* g = std::get_if<domain::Groove>(&d.shape))
        return "The groove " + mmText(g->width) + " wide from " + pointText({g->u1, g->v1}) + " to " +
               pointText({g->u2, g->v2});
    Rect2 box;
    for (const Vec2 q : std::get<domain::Pocket>(d.shape).contour) box.expand(q);
    return "The pocket " + mmText(box.width()) + " x " + mmText(box.height()) + " at " + pointText(box.min);
}

/// The operation (every hole of a row) lies on its face, in the material, and is not too deep.
core::Result<void> checkFits(const Target& t, const PanelOperation& op) {
    if (auto r = project::checkPanelOperations({op}); !r) return r;
    const domain::Part& part = *t.placed.part;
    const auto expanded = project::expandPanelOperations({op}, part.id, part.length, part.width, part.thickness);
    if (!expanded) return expanded.error();
    for (const domain::Operation& d : expanded.value()) {
        const domain::Face face = domain::faceOf(d);
        const auto e = machining::faceExtents(part, face);
        const bool edge = machining::isEdgeFace(face);
        std::vector<Vec2> foot;
        const std::string what = describe(d);
        double depth = 0;
        bool through = false, tooDeep = false;
        if (const auto* h = std::get_if<domain::Hole>(&d.shape)) {
            const double r = h->diameter / 2;
            if (h->u - r < -kEps || h->u + r > e.u.max + kEps || h->v - r < -kEps || h->v + r > e.v.max + kEps)
                foot = {{-1, -1}};
            else
                for (int i = 0; i < 16; ++i) {
                    const double a = 2 * std::numbers::pi * i / 16;
                    foot.push_back({h->u + r * std::cos(a), h->v + r * std::sin(a)});
                }
            depth = h->depth;
            through = h->through;
            tooDeep = !through && depth > e.materialDepth + kEps;
        } else if (const auto* g = std::get_if<domain::Groove>(&d.shape)) {
            const Vec2 a{g->u1, g->v1}, b{g->u2, g->v2};
            const Vec2 n = Vec2{-(b.y - a.y), b.x - a.x} * (g->width / 2 / geometry::length(b - a));
            foot = {a - n, b - n, b + n, a + n};
            depth = g->depth;
            tooDeep = depth > e.materialDepth - kEps;
        } else {
            const auto& k = std::get<domain::Pocket>(d.shape);
            foot = k.contour;
            depth = k.depth;
            through = k.through;
            tooDeep = !through && depth > e.materialDepth + kEps;
        }
        for (const Vec2 q : foot)
            if (q.x < -kEps || q.x > e.u.max + kEps || q.y < -kEps || q.y > e.v.max + kEps)
                return invalid(what + " does not fit on " + faceName(face) + " of panel " + t.name() + ", which is " +
                                   mmText(e.u.max) + " x " + mmText(e.v.max) + " mm.",
                               t.item->id());
        if (tooDeep)
            return invalid(what + " is " + mmText(depth) + " mm deep, but panel " + t.name() + " has only " +
                               mmText(e.materialDepth) + " mm of material behind " + faceName(face) + ".",
                           t.item->id());
        if (part.shape) {
            geometry::PolygonWithHoles material{tessellated(part.shape->outer), {}};
            for (const auto& c : part.shape->cutouts) material.holes.push_back(tessellated(c));
            // The footprint seen from face A: edge machining reaches `depth` into the panel.
            std::vector<Vec2> shadow = foot;
            if (edge) {
                double lo = foot.front().x, hi = lo;
                for (const Vec2 q : foot) lo = std::min(lo, q.x), hi = std::max(hi, q.x);
                const double reach = through ? e.materialDepth : depth;
                const auto xy = [&](double u, double into) {
                    const Vec3 q = machining::faceToPart(part, face, u, 0, into);
                    return Vec2{q.x, q.y};
                };
                const double s = 0.01;
                shadow = {xy(lo + s, s), xy(hi - s, s), xy(hi - s, reach - s), xy(lo + s, reach - s)};
            }
            if (!geometry::polygonContainsPolygon(material, geometry::Polygon2{shadow}, 1e-3))
                return invalid(what + " on " + faceName(face) + " reaches outside the material of the shaped panel " +
                                   t.name() + ".",
                               t.item->id());
        }
    }
    return {};
}

std::vector<domain::Operation> expanded(const Target& t, const PanelOperation& op) {
    const domain::Part& part = *t.placed.part;
    auto e = project::expandPanelOperations({op}, part.id, part.length, part.width, part.thickness);
    return e ? std::move(e.value()) : std::vector<domain::Operation>{};
}

constexpr double kSame = 1e-3; // The same place or size, mm.

/// The same machining: kind, face, place, size and depth.
bool sameOperation(const domain::Operation& a, const domain::Operation& b) {
    const auto same = [](double x, double y) { return std::abs(x - y) <= kSame; };
    const auto at = [&](Vec2 p, Vec2 q) { return same(p.x, q.x) && same(p.y, q.y); };
    if (a.shape.index() != b.shape.index() || domain::faceOf(a) != domain::faceOf(b)) return false;
    if (const auto* h = std::get_if<domain::Hole>(&a.shape)) {
        const auto& k = std::get<domain::Hole>(b.shape);
        return at({h->u, h->v}, {k.u, k.v}) && same(h->diameter, k.diameter) && h->through == k.through &&
               (h->through || same(h->depth, k.depth));
    }
    if (const auto* g = std::get_if<domain::Groove>(&a.shape)) {
        const auto& k = std::get<domain::Groove>(b.shape);
        const Vec2 g1{g->u1, g->v1}, g2{g->u2, g->v2}, k1{k.u1, k.v1}, k2{k.u2, k.v2};
        return ((at(g1, k1) && at(g2, k2)) || (at(g1, k2) && at(g2, k1))) && same(g->width, k.width) &&
               same(g->depth, k.depth);
    }
    const auto &p = std::get<domain::Pocket>(a.shape), &k = std::get<domain::Pocket>(b.shape);
    if (p.contour.size() != k.contour.size() || p.through != k.through || (!p.through && !same(p.depth, k.depth)))
        return false;
    return std::all_of(p.contour.begin(), p.contour.end(), [&](Vec2 q) {
        return std::any_of(k.contour.begin(), k.contour.end(), [&](Vec2 r) { return at(q, r); });
    });
}

/// Refuses new machining on top of `existing`: the same again, or holes that run into each other.
core::Result<void> checkFree(const Target& t, const std::vector<domain::Operation>& added,
                             const std::vector<domain::Operation>& existing) {
    for (const domain::Operation& d : added)
        for (const domain::Operation& e : existing) {
            if (sameOperation(d, e))
                return invalid(describe(d) + " would coincide with the same machining that is already on " +
                                   faceName(domain::faceOf(e)) + " of panel " + t.name() + ".",
                               t.item->id());
            const auto *a = std::get_if<domain::Hole>(&d.shape), *b = std::get_if<domain::Hole>(&e.shape);
            if (a != nullptr && b != nullptr && machining::holesCollide(*t.placed.part, *a, *b))
                return invalid(describe(d) + " on " + faceName(a->face) + " would run into the hole Ø" +
                                   mmText(b->diameter) + " at " + pointText({b->u, b->v}) + " on " + faceName(b->face) +
                                   " of panel " + t.name() + ".",
                               t.item->id());
        }
    return {};
}

core::Result<MachiningPlan> addOperation(const Target& t, PanelOperation op) {
    if (auto r = checkFits(t, op); !r) return r.error();
    std::vector<PanelOperation> ops = t.panel->operations;
    ops.push_back(op);
    if (auto r = project::checkPanelOperations(ops); !r) return r.error();
    return MachiningPlan{project::commands::setPanelOperations(t.item->id(), std::move(ops)), op.id};
}

core::Result<void> finitePoints(std::initializer_list<Vec2> points) {
    for (const Vec2 p : points)
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) return invalid("The position is not a number.");
    return {};
}

/// Direction of a drawn line on the face: (axis, signed length along it).
core::Result<std::pair<FaceAxis, double>> alongAxis(Vec2 from, Vec2 to, const char* what) {
    const Vec2 d = to - from;
    const bool u = std::abs(d.x) >= std::abs(d.y);
    const double along = u ? d.x : d.y, across = u ? d.y : d.x;
    if (std::abs(along) <= kEps) return invalid(std::string("The ") + what + " has no direction: the two points coincide.");
    if (std::abs(across) > kAlong || std::abs(std::abs(along) - std::abs(across)) <= kEps)
        return invalid(std::string("The ") + what + " must run parallel to a panel edge; the points are " +
                       mmText(std::abs(across)) + " mm off it.");
    return std::make_pair(u ? FaceAxis::U : FaceAxis::V, along);
}

/// Who made a generated operation, for refusals.
std::string sourceText(const project::Project& project, const std::string& source) {
    for (const auto& j : project.joints)
        if (j.id == source) return "joint \"" + source + "\" (change or delete the joint)";
    const auto slash = source.find('/');
    const std::string rest = slash == std::string::npos ? source : source.substr(slash + 1);
    if (rest.rfind("rule.", 0) == 0) return "the construction rule \"" + rest.substr(5) + "\"";
    if (rest.rfind("hw.", 0) == 0) return "the hardware \"" + rest.substr(3) + "\"";
    return "\"" + source + "\"";
}

const char* kindName(MachiningKind k) {
    return k == MachiningKind::Hole ? "hole" : k == MachiningKind::Groove ? "groove" : "pocket";
}

/// The user operation behind `feature` (looked up again: the caller's copy may be stale).
core::Result<std::size_t> userOperation(const project::Project& project, const ProjectedMachining& feature) {
    const project::Item* item = project.findItem(feature.itemId);
    if (item == nullptr)
        return core::makeError(core::ErrorCode::NotFound,
                               "The project has no furniture item \"" + feature.itemId + "\".", feature.itemId);
    const std::string what = std::string("This ") + kindName(feature.kind);
    if (item->cabinet() != nullptr)
        return invalid(what + " comes from " + sourceText(project, feature.source) + " of cabinet '" + item->name() +
                           "'; convert the cabinet to panels first to edit it.",
                       feature.itemId);
    if (feature.userOperationId.empty())
        return invalid(what + " on '" + item->name() + "' comes from " + sourceText(project, feature.source) +
                           "; it cannot be edited here.",
                       feature.itemId);
    if (const auto* panel = item->panel())
        for (std::size_t i = 0; i < panel->operations.size(); ++i)
            if (panel->operations[i].id == feature.userOperationId) return i;
    return core::makeError(core::ErrorCode::NotFound,
                           what + " no longer exists on '" + item->name() + "'.", feature.itemId);
}

/// `op` of the panel moved by the view translation `delta`.
core::Result<PanelOperation> movedOperation(const Target& t, ProjectionView view, PanelOperation op, Vec2 delta) {
    const domain::Face face = panelOpFace(op);
    const auto [u, v] = faceAxesInView(t, view, face);
    // A face axis along the view depth projects to zero: what is left of the move must lie on u, v.
    const Vec2 d{geometry::dot(delta, u), geometry::dot(delta, v)};
    if (geometry::length(delta - (u * d.x + v * d.y)) > kEps)
        return invalid("In this view the machining of " + t.name() + " cannot move that way: it would leave " +
                           faceName(face) + ".",
                       t.item->id());
    const domain::Part& part = *t.placed.part;
    const Vec2 extent = project::panelFaceExtent(face, part.length, part.width, part.thickness);
    movePanelOp(op, panelOpAnchor(op, extent) + d, extent);
    return op;
}

core::Result<project::Command> replaceOperation(const Target& t, std::size_t index, PanelOperation op) {
    if (op == t.panel->operations[index]) return invalid("There is nothing to change.", t.item->id());
    if (auto r = checkFits(t, op); !r) return r.error();
    std::vector<PanelOperation> ops = t.panel->operations;
    ops[index] = std::move(op);
    return project::commands::setPanelOperations(t.item->id(), std::move(ops));
}

} // namespace

std::vector<PartMachining> projectedMachining(const project::Project& project, const project::Resolved& resolved,
                                              ProjectionView view) {
    std::vector<PartMachining> out;
    for (const auto& a : resolved.model.assemblies) {
        const project::Item* item = project.findItem(a.id.str());
        if (item == nullptr) continue;
        for (const domain::Part& part : a.parts) {
            if (part.operations.empty()) continue;
            const Placed p{&part, a.placement * part.placement};
            PartMachining pm;
            pm.itemId = a.id.str();
            pm.partId = part.id.str();
            pm.name = part.name;
            pm.cabinetPart = item->cabinet() != nullptr;
            const geometry::Aabb box = part.localBounds().transformed(p.world);
            pm.rect = viewRect(view, box);
            pm.depthNear = std::max(viewDepth(view, box.min), viewDepth(view, box.max));
            const auto ids = item->panel() != nullptr ? userIds(*item->panel(), part)
                                                      : std::map<std::string, std::pair<std::string, int>>{};
            for (const domain::Operation& op : part.operations) {
                ProjectedMachining m;
                m.itemId = pm.itemId;
                m.partId = pm.partId;
                m.operationId = op.id.str();
                m.source = op.source;
                if (const auto it = ids.find(m.operationId); it != ids.end() && op.source == "user")
                    std::tie(m.userOperationId, m.rowIndex) = it->second;
                projectFeature(m, p, view, op);
                pm.features.push_back(std::move(m));
            }
            out.push_back(std::move(pm));
        }
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const PartMachining& a, const PartMachining& b) { return a.depthNear < b.depthNear; });
    return out;
}

const ProjectedMachining* machiningAt(const PartMachining& part, Vec2 point, double tolerance) {
    const auto hits = [&](const ProjectedMachining& m) {
        if (m.side) return m.rect.inflated(tolerance).contains(point);
        if (m.kind == MachiningKind::Hole) return geometry::length(point - m.centre) <= m.diameter / 2 + tolerance;
        const geometry::Polygon2 poly{m.polygon};
        if (geometry::locatePoint(poly, point) != geometry::PointLocation::Outside) return true;
        for (std::size_t i = 0; i < poly.size(); ++i) {
            const auto s = poly.edge(i);
            const Vec2 d = s.b - s.a;
            const double l2 = geometry::dot(d, d);
            const double k = l2 > 0 ? std::clamp(geometry::dot(point - s.a, d) / l2, 0.0, 1.0) : 0.0;
            if (geometry::length(point - (s.a + d * k)) <= tolerance) return true;
        }
        return false;
    };
    const ProjectedMachining* best = nullptr;
    for (const auto& m : part.features) {
        if (!hits(m)) continue;
        if (best == nullptr || (best->hidden && !m.hidden) ||
            (best->hidden == m.hidden && m.rect.area() < best->rect.area()))
            best = &m;
    }
    return best;
}

std::optional<ProjectedMachining> machiningAt(const std::vector<PartMachining>& parts, Vec2 point, double tolerance) {
    for (auto part = parts.rbegin(); part != parts.rend(); ++part)
        if (const auto* m = machiningAt(*part, point, tolerance)) return *m;
    return std::nullopt;
}

core::Result<MachiningPlan> addHoleCommand(const project::Project& project, const project::Resolved& resolved,
                                           ProjectionView view, const std::string& itemId, Vec2 point,
                                           const HoleOptions& options) {
    if (auto r = finitePoints({point}); !r) return r.error();
    const auto t = target(project, resolved, itemId);
    if (!t) return t.error();
    const domain::Face face = facingFace(t.value(), view);
    Vec2 at = toFace(t.value(), view, face, point);
    if (options.centreInThickness && machining::isEdgeFace(face)) at.y = t.value().placed.part->thickness / 2;
    PanelOperation op;
    op.id = project::nextPanelOperationId(t.value().panel->operations);
    op.shape = domain::Hole{face, at.x, at.y, options.diameter, options.through ? 0.0 : options.depth, options.through};
    return addOperation(t.value(), std::move(op));
}

core::Result<MachiningPlan> addHoleRowCommand(const project::Project& project, const project::Resolved& resolved,
                                              ProjectionView view, const std::string& itemId, Vec2 from, Vec2 towards,
                                              double pitch, int count, const HoleOptions& options) {
    if (auto r = finitePoints({from, towards}); !r) return r.error();
    const auto t = target(project, resolved, itemId);
    if (!t) return t.error();
    const domain::Face face = facingFace(t.value(), view);
    Vec2 a = toFace(t.value(), view, face, from);
    const auto dir = alongAxis(a, toFace(t.value(), view, face, towards), "hole row");
    if (!dir) return dir.error();
    const auto [axis, along] = dir.value();
    if (options.centreInThickness && machining::isEdgeFace(face)) {
        if (axis == FaceAxis::V) return invalid("A hole row in an edge runs along the edge, not across the thickness.");
        a.y = t.value().placed.part->thickness / 2;
    }
    // A stored row runs towards +axis: a row drawn backwards starts at its last hole.
    if (along < 0 && count > 1) (axis == FaceAxis::U ? a.x : a.y) -= pitch * (count - 1);
    HoleRow row;
    row.face = face;
    row.u = a.x;
    row.v = a.y;
    row.axis = axis;
    row.pitch = pitch;
    row.count = count;
    row.diameter = options.diameter;
    row.depth = options.through ? 0.0 : options.depth;
    row.through = options.through;
    PanelOperation op;
    op.id = project::nextPanelOperationId(t.value().panel->operations);
    op.shape = row;
    return addOperation(t.value(), std::move(op));
}

core::Result<MachiningPlan> addGrooveCommand(const project::Project& project, const project::Resolved& resolved,
                                             ProjectionView view, const std::string& itemId, Vec2 from, Vec2 to,
                                             const GrooveOptions& options) {
    if (auto r = finitePoints({from, to}); !r) return r.error();
    const auto t = target(project, resolved, itemId);
    if (!t) return t.error();
    const domain::Face face = facingFace(t.value(), view);
    const Vec2 a = toFace(t.value(), view, face, from), b = toFace(t.value(), view, face, to);
    const auto dir = alongAxis(a, b, "groove");
    if (!dir) return dir.error();
    const FaceAxis axis = dir.value().first;
    const auto e = machining::faceExtents(*t.value().placed.part, face);
    const double across = axis == FaceAxis::U ? e.v.max : e.u.max;
    const double c = axis == FaceAxis::U ? a.y : a.x;
    PanelGroove g;
    g.face = face;
    g.axis = axis;
    g.fromFarEdge = c > across / 2;
    g.offset = g.fromFarEdge ? across - c : c;
    g.fullLength = options.fullLength;
    if (!g.fullLength) {
        const double s = axis == FaceAxis::U ? a.x : a.y, end = axis == FaceAxis::U ? b.x : b.y;
        g.start = std::min(s, end);
        g.end = std::max(s, end);
    }
    g.width = options.width;
    g.depth = options.depth;
    PanelOperation op;
    op.id = project::nextPanelOperationId(t.value().panel->operations);
    op.shape = g;
    return addOperation(t.value(), std::move(op));
}

core::Result<MachiningPlan> addPocketCommand(const project::Project& project, const project::Resolved& resolved,
                                             ProjectionView view, const std::string& itemId, const Rect2& rect,
                                             const PocketOptions& options) {
    if (rect.empty()) return invalid("The pocket rectangle is empty.");
    if (auto r = finitePoints({rect.min, rect.max}); !r) return r.error();
    const auto t = target(project, resolved, itemId);
    if (!t) return t.error();
    const domain::Face face = facingFace(t.value(), view);
    if (machining::isEdgeFace(face))
        return invalid("Panel " + t.value().name() +
                           " is seen edge-on; pockets are milled into a board face: look at its face.",
                       itemId);
    const Rect2 f = Rect2::fromCorners(toFace(t.value(), view, face, rect.min), toFace(t.value(), view, face, rect.max));
    PanelOperation op;
    op.id = project::nextPanelOperationId(t.value().panel->operations);
    op.shape = RectPocket{face,      f.min.x,       f.min.y,          f.width(), f.height(),
                          options.through ? 0.0 : options.depth, options.through, options.cornerRadius};
    return addOperation(t.value(), std::move(op));
}

core::Result<project::Command> moveMachiningCommand(const project::Project& project, const project::Resolved& resolved,
                                                    ProjectionView view, const ProjectedMachining& feature,
                                                    Vec2 delta) {
    if (auto r = finitePoints({delta}); !r) return r.error();
    const auto index = userOperation(project, feature);
    if (!index) return index.error();
    const auto t = target(project, resolved, feature.itemId);
    if (!t) return t.error();
    auto moved = movedOperation(t.value(), view, t.value().panel->operations[index.value()], delta);
    if (!moved) return moved.error();
    return replaceOperation(t.value(), index.value(), std::move(moved.value()));
}

core::Result<MachiningPlan> copyMachiningCommand(const project::Project& project, const project::Resolved& resolved,
                                                 ProjectionView view, const ProjectedMachining& feature, Vec2 delta) {
    if (auto r = finitePoints({delta}); !r) return r.error();
    const auto index = userOperation(project, feature);
    if (!index) return index.error();
    const auto t = target(project, resolved, feature.itemId);
    if (!t) return t.error();
    auto copy = movedOperation(t.value(), view, t.value().panel->operations[index.value()], delta);
    if (!copy) return copy.error();
    copy.value().id = project::nextPanelOperationId(t.value().panel->operations);
    if (auto r = checkFree(t.value(), expanded(t.value(), copy.value()), t.value().placed.part->operations); !r)
        return r.error();
    return addOperation(t.value(), std::move(copy.value()));
}

core::Result<MachiningPlan> mirrorMachiningCommand(const project::Project& project, const project::Resolved& resolved,
                                                   ProjectionView view, const ProjectedMachining& feature,
                                                   ViewMirror mirror) {
    const auto index = userOperation(project, feature);
    if (!index) return index.error();
    const auto t = target(project, resolved, feature.itemId);
    if (!t) return t.error();
    const Placed& placed = t.value().placed;
    const domain::Part& part = *placed.part;
    const auto along = [&](Vec3 axis) { // The part axis lies along the direction that is reversed.
        const Vec2 a = toView(view, axis);
        return std::abs(mirror == ViewMirror::LeftRight ? a.x : a.y) > 0.5;
    };
    if (along(placed.world.zAxis))
        return invalid("Panel " + t.value().name() +
                           " is seen edge-on: machining is not mirrored across its thickness. Use a view that shows "
                           "its face.",
                       feature.itemId);
    const auto plane = along(placed.world.xAxis) ? project::MirrorPlane::Length : project::MirrorPlane::Width;
    const PanelOperation& original = t.value().panel->operations[index.value()];
    PanelOperation op =
        project::mirrorPanelOperations({original}, plane, part.length, part.width, part.thickness).front();
    op.id = project::nextPanelOperationId(t.value().panel->operations);
    const auto added = expanded(t.value(), op), own = expanded(t.value(), original);
    if (!added.empty() && std::all_of(added.begin(), added.end(), [&own](const domain::Operation& d) {
            return std::any_of(own.begin(), own.end(), [&d](const auto& e) { return sameOperation(d, e); });
        }))
        return invalid(describe(own.front()) + " lies on the middle line of panel " + t.value().name() +
                           ": its mirrored copy would coincide with it.",
                       feature.itemId);
    if (auto r = checkFree(t.value(), added, part.operations); !r) return r.error();
    return addOperation(t.value(), std::move(op));
}

core::Result<project::Command> setMachiningCommand(const project::Project& project, const project::Resolved& resolved,
                                                   const ProjectedMachining& feature, const MachiningValues& values) {
    const auto index = userOperation(project, feature);
    if (!index) return index.error();
    const auto t = target(project, resolved, feature.itemId);
    if (!t) return t.error();
    PanelOperation op = t.value().panel->operations[index.value()];
    std::string refused;
    const auto set = [](auto& member, const auto& value) {
        if (value) member = *value;
    };
    const auto lacks = [&refused](bool given, const char* name) {
        if (given && refused.empty()) refused = name;
    };
    std::visit(
        [&](auto& s) {
            using S = std::decay_t<decltype(s)>;
            constexpr bool hole = std::is_same_v<S, domain::Hole> || std::is_same_v<S, HoleRow>;
            constexpr bool groove = std::is_same_v<S, domain::Groove> || std::is_same_v<S, PanelGroove>;
            set(s.depth, values.depth);
            if constexpr (hole) set(s.diameter, values.diameter);
            else lacks(values.diameter.has_value(), "diameter");
            if constexpr (groove) {
                set(s.width, values.width);
                lacks(values.through.has_value(), "through setting");
            } else {
                lacks(values.width.has_value(), "width");
                set(s.through, values.through);
            }
            if constexpr (std::is_same_v<S, HoleRow>) {
                set(s.pitch, values.pitch);
                set(s.count, values.count);
            } else {
                lacks(values.pitch.has_value(), "pitch");
                lacks(values.count.has_value(), "number of holes");
            }
            if constexpr (!hole && !groove) set(s.cornerRadius, values.cornerRadius);
            else lacks(values.cornerRadius.has_value(), "corner radius");
        },
        op.shape);
    if (!refused.empty())
        return invalid(std::string("A ") + kindName(feature.kind) + " has no " + refused + ".", feature.itemId);
    return replaceOperation(t.value(), index.value(), std::move(op));
}

core::Result<project::Command> removeMachiningCommand(const project::Project& project,
                                                      const project::Resolved& resolved,
                                                      const ProjectedMachining& feature) {
    (void)resolved; // Removing is safe whatever the panel's shape or placement.
    const auto index = userOperation(project, feature);
    if (!index) return index.error();
    std::vector<PanelOperation> ops = project.findItem(feature.itemId)->panel()->operations;
    ops.erase(ops.begin() + static_cast<std::ptrdiff_t>(index.value()));
    return project::commands::setPanelOperations(feature.itemId, std::move(ops));
}

core::Result<MachiningOffsets> machiningOffsets(const project::Project& project, const project::Resolved& resolved,
                                                ProjectionView view, const ProjectedMachining& feature) {
    const project::Item* item = project.findItem(feature.itemId);
    const domain::Assembly* a = item != nullptr ? assemblyOf(resolved, feature.itemId) : nullptr;
    const domain::Part* part = a != nullptr ? a->findPart(domain::PartId(feature.partId)) : nullptr;
    if (part == nullptr)
        return core::makeError(core::ErrorCode::NotFound, "The machined part no longer exists.", feature.partId);
    const Placed p{part, a->placement * part->placement};
    if (part->bend || !squareToAxes(p.world))
        return invalid("'" + part->name + "' is bent or not square to the project axes; it has no edge distances here.",
                       feature.partId);
    const Rect2 r = viewRect(view, part->localBounds().transformed(p.world));
    const Vec2 c = feature.centre;
    bool alongU = true, alongV = true; // Which view directions are worth dimensioning.
    if (feature.side) {
        const Vec3 tool = worldToolDirection(p, feature.face, 0, 0);
        const Vec2 t = toView(view, tool);
        alongU = std::abs(t.x) < 0.5;
        alongV = std::abs(t.y) < 0.5;
    }
    if (feature.kind == MachiningKind::Groove) {
        const Vec2 line = feature.lineEnd - feature.lineStart;
        if (std::abs(line.x) > kEps) alongU = false; // Runs along u.
        if (std::abs(line.y) > kEps) alongV = false;
    }
    MachiningOffsets out;
    out.from = c;
    const auto put = [&out](ViewSide s, double distance, Vec2 foot) {
        out.distance[static_cast<std::size_t>(s)] = distance;
        out.to[static_cast<std::size_t>(s)] = foot;
    };
    if (alongU) {
        put(ViewSide::Left, c.x - r.min.x, {r.min.x, c.y});
        put(ViewSide::Right, r.max.x - c.x, {r.max.x, c.y});
    }
    if (alongV) {
        put(ViewSide::Bottom, c.y - r.min.y, {c.x, r.min.y});
        put(ViewSide::Top, r.max.y - c.y, {c.x, r.max.y});
    }
    return out;
}

core::Result<project::Command> setMachiningDistanceCommand(const project::Project& project,
                                                           const project::Resolved& resolved, ProjectionView view,
                                                           const ProjectedMachining& feature, ViewSide side,
                                                           double distance) {
    if (!std::isfinite(distance) || distance < 0)
        return invalid("The distance to the edge must be 0 mm or more.", feature.itemId);
    const auto offsets = machiningOffsets(project, resolved, view, feature);
    if (!offsets) return offsets.error();
    const auto& current = offsets.value().at(side);
    if (!current)
        return invalid(std::string("This ") + kindName(feature.kind) + " has no distance to the " +
                           projection_detail::sideName(side) + " edge in this view.",
                       feature.itemId);
    // Growing the distance from an edge moves away from it, against its outward direction.
    const double shift = (*current - distance) * outwardSign(side);
    return moveMachiningCommand(project, resolved, view, feature, isVertical(side) ? Vec2{shift, 0} : Vec2{0, shift});
}

namespace {

/// The part `partId` of a free panel or a cabinet.
core::Result<Target> partTarget(const project::Project& project, const project::Resolved& resolved,
                                const std::string& partId) {
    for (const auto& a : resolved.model.assemblies) {
        const domain::Part* part = a.findPart(domain::PartId(partId));
        if (part == nullptr) continue;
        Target t;
        t.item = project.findItem(a.id.str());
        if (t.item == nullptr) break;
        t.panel = t.item->panel();
        if (t.panel == nullptr && t.item->cabinet() == nullptr)
            return invalid("'" + t.item->name() + "' is not a panel; only panels can be machined.", t.item->id());
        t.placed = {part, a.placement * part->placement};
        if (auto r = machinable(t); !r) return r.error();
        return t;
    }
    return core::makeError(core::ErrorCode::NotFound, "The project has no part \"" + partId + "\".", partId);
}

double component(Vec3 v, std::size_t i) { return i == 0 ? v.x : i == 1 ? v.y : v.z; }

/// Carries face positions of one panel over to another one (see planMachiningCopy).
struct PanelMap {
    const Target& from;
    const Target& to;
    std::array<double, 3> fromRef{}, toRef{}, sign{1, 1, 1}; ///< Per project axis: to = toRef + sign * (p - fromRef).

    /// The target's face for `face` of the source.
    domain::Face face(domain::Face f) const {
        const Vec3 d = worldToolDirection(from.placed, f, 0, 0);
        const Vec3 want{d.x * sign[0], d.y * sign[1], d.z * sign[2]};
        for (const domain::Face g : machining::kAllFaces)
            if (geometry::dot(worldToolDirection(to.placed, g, 0, 0), want) > 0.5) return g;
        return f; // Not reached: both panels are square to the axes.
    }
    Vec2 raw(domain::Face f, domain::Face g, Vec2 p) const {
        const Vec3 w = worldPoint(from.placed, f, p.x, p.y, 0);
        const auto axis = [&](std::size_t i) { return toRef[i] + sign[i] * (component(w, i) - fromRef[i]); };
        const Vec3 d = Vec3{axis(0), axis(1), axis(2)} - worldPoint(to.placed, g, 0, 0, 0);
        const auto fr = machining::faceFrame(*to.placed.part, g);
        const auto clean = [](double x) { return std::round(x * 1e6) / 1e6; };
        return {clean(geometry::dot(d, to.placed.world.applyVector(fr.uAxis))),
                clean(geometry::dot(d, to.placed.world.applyVector(fr.vAxis)))};
    }
    /// Face position on the target; the middle of an edge stays the middle.
    Vec2 point(domain::Face f, domain::Face g, Vec2 p) const {
        Vec2 q = raw(f, g, p);
        if (machining::isEdgeFace(f) && std::abs(p.y - from.placed.part->thickness / 2) <= kEps)
            q.y = to.placed.part->thickness / 2;
        return q;
    }
    FaceAxis axis(domain::Face f, domain::Face g, FaceAxis a) const {
        const Vec2 d = raw(f, g, a == FaceAxis::U ? Vec2{1, 0} : Vec2{0, 1}) - raw(f, g, {0, 0});
        return std::abs(d.x) > 0.5 ? FaceAxis::U : FaceAxis::V;
    }
    Vec2 extent(const Target& t, domain::Face f) const {
        const domain::Part& p = *t.placed.part;
        return project::panelFaceExtent(f, p.length, p.width, p.thickness);
    }

    PanelOperation operation(const PanelOperation& op, domain::Face g) const {
        PanelOperation out = op;
        const domain::Face f = panelOpFace(op);
        const auto at = [&](double u, double v) { return point(f, g, {u, v}); };
        if (auto* h = std::get_if<domain::Hole>(&out.shape)) {
            const Vec2 p = at(h->u, h->v);
            h->face = g, h->u = p.x, h->v = p.y;
        } else if (auto* r = std::get_if<HoleRow>(&out.shape)) {
            const double span = r->pitch * (r->count - 1);
            const Vec2 a = at(r->u, r->v);
            const Vec2 b = r->axis == FaceAxis::U ? at(r->u + span, r->v) : at(r->u, r->v + span);
            r->face = g, r->axis = axis(f, g, r->axis);
            r->u = std::min(a.x, b.x), r->v = std::min(a.y, b.y); // A row runs towards +axis.
        } else if (auto* k = std::get_if<PanelGroove>(&out.shape)) {
            const bool alongU = k->axis == FaceAxis::U;
            const Vec2 e = extent(from, f), te = extent(to, g);
            const double across = alongU ? e.y : e.x, c = k->fromFarEdge ? across - k->offset : k->offset;
            const double s = k->fullLength ? 0.0 : k->start, end = k->fullLength ? 0.0 : k->end;
            const Vec2 a = alongU ? at(s, c) : at(c, s), b = alongU ? at(end, c) : at(c, end);
            k->face = g, k->axis = axis(f, g, k->axis);
            const bool toU = k->axis == FaceAxis::U;
            const double newAcross = toU ? te.y : te.x, nc = toU ? a.y : a.x;
            k->fromFarEdge = nc > newAcross / 2 + kEps;
            k->offset = k->fromFarEdge ? newAcross - nc : nc;
            if (!k->fullLength) {
                k->start = toU ? std::min(a.x, b.x) : std::min(a.y, b.y);
                k->end = toU ? std::max(a.x, b.x) : std::max(a.y, b.y);
            }
        } else if (auto* p = std::get_if<RectPocket>(&out.shape)) {
            const Rect2 box = Rect2::fromCorners(at(p->u, p->v), at(p->u + p->sizeU, p->v + p->sizeV));
            p->face = g, p->u = box.min.x, p->v = box.min.y, p->sizeU = box.width(), p->sizeV = box.height();
        } else if (auto* fg = std::get_if<domain::Groove>(&out.shape)) {
            const Vec2 a = at(fg->u1, fg->v1), b = at(fg->u2, fg->v2);
            fg->face = g, fg->u1 = a.x, fg->v1 = a.y, fg->u2 = b.x, fg->v2 = b.y;
        } else if (auto* fp = std::get_if<domain::Pocket>(&out.shape)) {
            fp->face = g;
            const double before = machining::signedArea(fp->contour);
            for (Vec2& q : fp->contour) q = point(f, g, q);
            if (before * machining::signedArea(fp->contour) < 0) std::reverse(fp->contour.begin(), fp->contour.end());
        }
        return out;
    }
};

const char* boardOrEdge(domain::Face f) { return machining::isEdgeFace(f) ? "an edge" : "a board face"; }

} // namespace

core::Result<MachiningCopy> planMachiningCopy(const project::Project& project, const project::Resolved& resolved,
                                              ProjectionView view, const std::string& sourcePartId,
                                              const std::string& targetPartId, bool mirrored) {
    const auto source = partTarget(project, resolved, sourcePartId);
    if (!source) return source.error();
    const Target& from = source.value();
    if (sourcePartId == targetPartId)
        return invalid("Panel " + from.name() + " is the one the machining is copied from; choose another panel.",
                       from.item->id());
    const auto dest = partTarget(project, resolved, targetPartId);
    if (!dest) return dest.error();
    const Target& to = dest.value();

    std::vector<PanelOperation> operations;
    if (from.panel != nullptr) {
        operations = from.panel->operations;
    } else {
        const domain::Assembly* a = assemblyOf(resolved, from.item->id());
        auto panel = project::panelFromPart(*from.placed.part, a->placement, project.libraries, from.item->id());
        if (!panel) return panel.error();
        operations = std::move(panel.value().operations);
    }
    if (operations.empty())
        return invalid("Panel " + from.name() +
                           " has no machining of its own to copy (machining made by joints is not copied).",
                       from.item->id());

    MachiningCopy out;
    PanelMap map{from, to, {}, {}, {1, 1, 1}};
    const auto a = from.placed.part->localBounds().transformed(from.placed.world);
    const auto b = to.placed.part->localBounds().transformed(to.placed.world);
    if (mirrored) {
        double best = -kSame;
        for (std::size_t i = 0; i < 3; ++i) {
            const double gap = std::max(component(b.min, i) - component(a.max, i), component(a.min, i) - component(b.max, i));
            if (gap <= best) continue;
            best = gap;
            out.mirrorAxis = static_cast<Axis>(i);
        }
        if (!out.mirrorAxis)
            return invalid("Panels " + from.name() + " and " + to.name() +
                               " lie in the same place: there is no direction to mirror in. Copy without mirroring.",
                           to.item->id());
    }
    const ViewAxes axes = viewAxes(view);
    const auto reference = [&](Axis axis, bool low) { // low: at the minimum of the project axis.
        const auto i = static_cast<std::size_t>(axis);
        const bool flip = out.mirrorAxis == axis;
        map.fromRef[i] = component(low ? a.min : a.max, i);
        map.toRef[i] = component(low != flip ? b.min : b.max, i);
        map.sign[i] = flip ? -1 : 1;
    };
    reference(axes.uAxis, axes.uSign > 0);         // left
    reference(axes.vAxis, axes.vSign > 0);         // bottom
    reference(axes.depthAxis, axes.depthSign < 0); // nearest to the viewer

    for (const PanelOperation& op : operations) {
        const domain::Face f = panelOpFace(op), g = map.face(f);
        const auto own = expanded(from, op);
        if (machining::isEdgeFace(f) != machining::isEdgeFace(g))
            return invalid((own.empty() ? "The machining " + op.id : describe(own.front())) + " is in " + boardOrEdge(f) +
                               " of panel " + from.name() + ", but panel " + to.name() + " has " + boardOrEdge(g) +
                               " on that side.",
                           to.item->id());
        PanelOperation mapped = map.operation(op, g);
        const auto added = expanded(to, mapped);
        const auto& existing = to.placed.part->operations;
        if (!added.empty() && std::all_of(added.begin(), added.end(), [&existing](const domain::Operation& d) {
                return std::any_of(existing.begin(), existing.end(),
                                   [&d](const domain::Operation& e) { return sameOperation(d, e); });
            })) {
            ++out.alreadyThere;
            continue;
        }
        if (auto r = checkFits(to, mapped); !r) return r.error();
        if (auto r = checkFree(to, added, existing); !r) return r.error();
        for (const domain::Operation& d : added) {
            ProjectedMachining m;
            m.itemId = to.item->id();
            m.partId = targetPartId;
            m.operationId = d.id.str();
            m.source = d.source;
            projectFeature(m, to.placed, view, d);
            out.features.push_back(std::move(m));
        }
        out.operations.push_back(std::move(mapped));
    }
    return out;
}

core::Result<project::Command> copyMachiningToCommand(const project::Project& project,
                                                      const project::Resolved& resolved, ProjectionView view,
                                                      const std::string& sourcePartId, const std::string& targetItemId,
                                                      bool mirrored) {
    const auto t = target(project, resolved, targetItemId);
    if (!t) return t.error();
    auto plan = planMachiningCopy(project, resolved, view, sourcePartId, t.value().placed.part->id.str(), mirrored);
    if (!plan) return plan.error();
    if (plan.value().operations.empty())
        return invalid("Panel " + t.value().name() + " already has all this machining; there is nothing to copy.",
                       targetItemId);
    std::vector<PanelOperation> ops = t.value().panel->operations;
    for (PanelOperation& op : plan.value().operations) {
        op.id = project::nextPanelOperationId(ops);
        ops.push_back(std::move(op));
    }
    if (auto r = project::checkPanelOperations(ops); !r) return r.error();
    return project::commands::setPanelOperations(targetItemId, std::move(ops));
}

namespace {

/// The panel item that carries `partId` in the converted project, with its resolved model.
core::Result<project::Command> editConverted(const project::Project& converted, const std::string& partId,
                                             const PanelEdit& edit) {
    auto resolved = project::resolve(converted);
    if (!resolved) return resolved.error();
    for (const auto& a : resolved.value().model.assemblies)
        if (a.findPart(domain::PartId(partId)) != nullptr) return edit(converted, resolved.value(), a.id.str());
    return invalid("Part '" + partId + "' is missing after converting the cabinet to panels.", partId);
}

} // namespace

core::Result<project::Command> convertAndEditCommand(const project::Project& project, const std::string& itemId,
                                                     const std::string& partId, PanelEdit edit) {
    const project::Item* item = project.findItem(itemId);
    if (item == nullptr)
        return core::makeError(core::ErrorCode::NotFound, "The project has no furniture item \"" + itemId + "\".", itemId);
    if (!project::canExplode(project, itemId))
        return invalid("'" + item->name() + "' cannot be converted to panels.", itemId);
    project::Project copy = project;
    project::Command explode = project::commands::explodeToPanels(itemId);
    if (auto r = explode.apply(copy); !r) return r.error();
    auto check = editConverted(copy, partId, edit);
    if (!check) return check.error();
    if (auto r = check.value().apply(copy); !r) return r.error();
    std::string partName = partId;
    for (const auto& i : copy.items)
        if (const auto* panel = i.panel(); panel != nullptr && panel->panel.id.str() == partId) partName = i.name();

    project::Command change;
    change.label = check.value().label;
    change.apply = [partId, edit = std::move(edit)](project::Project& p) -> core::Result<project::Affected> {
        auto inner = editConverted(p, partId, edit);
        if (!inner) return inner.error();
        return inner.value().apply(p);
    };
    std::vector<project::Command> list;
    list.push_back(std::move(explode));
    list.push_back(std::move(change));
    return groupCommands({kConvertAndEditLabel, {item->name(), partName}}, std::move(list));
}

std::optional<ProjectedMachining> sameMachining(const std::vector<PartMachining>& parts,
                                                const ProjectedMachining& feature) {
    const auto same = [](double a, double b) { return std::abs(a - b) <= 1e-4; };
    for (const PartMachining& part : parts) {
        if (part.partId != feature.partId) continue;
        for (const ProjectedMachining& m : part.features)
            if (m.kind == feature.kind && m.face == feature.face && m.through == feature.through &&
                same(m.diameter, feature.diameter) && same(m.width, feature.width) && same(m.depth, feature.depth) &&
                geometry::length(m.centre - feature.centre) <= 1e-4 &&
                geometry::length(m.rect.min - feature.rect.min) <= 1e-4 &&
                geometry::length(m.rect.max - feature.rect.max) <= 1e-4)
                return m;
    }
    return std::nullopt;
}

} // namespace fos::app
