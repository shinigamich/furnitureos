// SPDX-License-Identifier: AGPL-3.0-only
// Machining in a projection view: projection, picking and the edits of free-panel user operations.
#include "fos/app/projection_machining.hpp"

#include "projection_edit_detail.hpp"

#include "fos/domain/bend.hpp"
#include "fos/geometry/contour.hpp"
#include "fos/geometry/polygon.hpp"
#include "fos/machining/face.hpp"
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
    std::string name() const { return "'" + item->name() + "'"; }
};

/// The free panel `itemId` as it may take new or moved machining.
core::Result<Target> target(const project::Project& project, const project::Resolved& resolved,
                            const std::string& itemId) {
    Target t;
    t.item = project.findItem(itemId);
    if (t.item == nullptr)
        return core::makeError(core::ErrorCode::NotFound, "The project has no furniture item \"" + itemId + "\".", itemId);
    if (t.item->cabinet() != nullptr)
        return invalid(t.name() + " is a cabinet; convert it to panels first to machine its parts by hand.", itemId);
    t.panel = t.item->panel();
    if (t.panel == nullptr) return invalid(t.name() + " is not a panel; only panels can be machined.", itemId);
    const domain::Assembly* a = assemblyOf(resolved, itemId);
    t.placed.part = a != nullptr ? a->findPart(t.panel->panel.id) : nullptr;
    if (t.placed.part == nullptr)
        return core::makeError(core::ErrorCode::NotFound, "Panel " + t.name() + " was not generated.", itemId);
    t.placed.world = a->placement * t.placed.part->placement;
    if (domain::isGlassPane(*t.placed.part))
        return invalid(t.name() + " is a glass pane: it is ordered finished and not machined in the workshop.", itemId);
    if (t.placed.part->bend)
        return invalid(t.name() + " is a bent panel; place its machining in the panel machining editor (flat blank).",
                       itemId);
    if (!squareToAxes(t.placed.world))
        return invalid(t.name() + " is not placed square to the project axes; use the panel machining editor.", itemId);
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
        std::string what;
        double depth = 0;
        bool through = false, tooDeep = false;
        if (const auto* h = std::get_if<domain::Hole>(&d.shape)) {
            what = "The hole Ø" + mmText(h->diameter) + " at " + pointText({h->u, h->v});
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
            what = "The groove " + mmText(g->width) + " wide from " + pointText({g->u1, g->v1}) + " to " +
                   pointText({g->u2, g->v2});
            const Vec2 a{g->u1, g->v1}, b{g->u2, g->v2};
            const Vec2 n = Vec2{-(b.y - a.y), b.x - a.x} * (g->width / 2 / geometry::length(b - a));
            foot = {a - n, b - n, b + n, a + n};
            depth = g->depth;
            tooDeep = depth > e.materialDepth - kEps;
        } else {
            const auto& k = std::get<domain::Pocket>(d.shape);
            what = "The pocket";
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
    PanelOperation op = t.value().panel->operations[index.value()];
    const domain::Face face = panelOpFace(op);
    const auto [u, v] = faceAxesInView(t.value(), view, face);
    // A face axis along the view depth projects to zero: what is left of the move must lie on u, v.
    const Vec2 d{geometry::dot(delta, u), geometry::dot(delta, v)};
    if (geometry::length(delta - (u * d.x + v * d.y)) > kEps)
        return invalid("In this view the machining of " + t.value().name() +
                           " cannot move that way: it would leave " + faceName(face) + ".",
                       feature.itemId);
    const domain::Part& part = *t.value().placed.part;
    const Vec2 extent = project::panelFaceExtent(face, part.length, part.width, part.thickness);
    movePanelOp(op, panelOpAnchor(op, extent) + d, extent);
    return replaceOperation(t.value(), index.value(), std::move(op));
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
