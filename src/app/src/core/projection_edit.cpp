// SPDX-License-Identifier: AGPL-3.0-only
// Projection editor: view mapping, projected parts with their edge mappings, hit testing.
#include "fos/app/projection_edit.hpp"

#include "projection_edit_detail.hpp"

#include "fos/app/parameter_rows.hpp"
#include "fos/app/session.hpp"
#include "fos/furniture/parameters.hpp"
#include "fos/project/profile_item.hpp"
#include "fos/geometry/contour.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace fos::app {

namespace projection_detail {

std::string mmText(double v) {
    const double r = std::round(v * 10.0) / 10.0;
    char buf[64];
    if (std::fabs(r - std::round(r)) < 1e-9)
        std::snprintf(buf, sizeof buf, "%lld", static_cast<long long>(std::llround(r)));
    else
        std::snprintf(buf, sizeof buf, "%.1f", r);
    return buf;
}

std::optional<double> itemParameter(const project::Item& item, const std::string& name) {
    if (const auto* prof = item.profile()) // profile (ADR-0010): its only parameter is the length
        return name == project::kProfileLengthParameter ? std::optional<double>(prof->length) : std::nullopt;
    const auto groups = item.cabinet() ? parameterGroups(*item.cabinet()) : parameterGroups(item.panel()->panel);
    for (const auto& g : groups)
        for (const auto& row : g.rows)
            if (row.name == name) return row.value;
    return std::nullopt;
}

geometry::Vec3 resizeUnit(ResizeAxis axis) noexcept {
    switch (axis) {
    case ResizeAxis::X: return {1, 0, 0};
    case ResizeAxis::Y: return {0, 1, 0};
    case ResizeAxis::Z: break;
    }
    return {0, 0, 1};
}

const char* sideName(ViewSide side) noexcept {
    switch (side) {
    case ViewSide::Left: return "left";
    case ViewSide::Right: return "right";
    case ViewSide::Bottom: return "bottom";
    case ViewSide::Top: break;
    }
    return "top";
}

geometry::Vec3 outwardNormal(ProjectionView view, ViewSide side) noexcept {
    const auto basis = drawings::viewBasis(toViewKind(view));
    const geometry::Vec3 dir = isVertical(side) ? basis.right : basis.up;
    return dir * static_cast<double>(outwardSign(side));
}

ProjectionEdge rectEdge(ProjectionView view, const geometry::Rect2& rect, ViewSide side, const std::string& itemId,
                        const std::string& partId) {
    ProjectionEdge e;
    e.view = view;
    e.itemId = itemId;
    e.partId = partId;
    e.side = side;
    switch (side) {
    case ViewSide::Left: e.position = rect.min.x; e.opposite = rect.max.x; break;
    case ViewSide::Right: e.position = rect.max.x; e.opposite = rect.min.x; break;
    case ViewSide::Bottom: e.position = rect.min.y; e.opposite = rect.max.y; break;
    case ViewSide::Top: e.position = rect.max.y; e.opposite = rect.min.y; break;
    }
    e.extentMin = isVertical(side) ? rect.min.y : rect.min.x;
    e.extentMax = isVertical(side) ? rect.max.y : rect.max.x;
    return e;
}

core::Error invalid(std::string message, std::string context) {
    return core::makeError(core::ErrorCode::InvalidArgument, std::move(message), std::move(context));
}

} // namespace projection_detail

using namespace projection_detail;

namespace {

constexpr double kOnOutline = 0.01;     // A part edge within this of the outline edge maps like it, mm.
constexpr double kChordTolerance = 0.5; // Contour tessellation, mm.

/// Assembly axis (and sign) that the project direction `dir` maps to through `placement`, when
/// it is parallel to one (quarter-turn placements).
std::optional<std::pair<ResizeAxis, bool>> assemblyAxisOf(const geometry::Transform& placement, geometry::Vec3 dir) {
    const geometry::Vec3 local = placement.inverse().applyVector(dir);
    const std::array<std::pair<ResizeAxis, double>, 3> c{
        {{ResizeAxis::X, local.x}, {ResizeAxis::Y, local.y}, {ResizeAxis::Z, local.z}}};
    for (const auto& [axis, value] : c)
        if (std::abs(std::abs(value) - 1.0) < 1e-9) return std::make_pair(axis, value < 0);
    return std::nullopt;
}

EdgeMapping readOnly(std::string reason) {
    EdgeMapping m;
    m.reason = std::move(reason);
    return m;
}

/// Mapping of a free panel edge (outward normal `n`, project frame).
EdgeMapping panelMapping(const project::Item& item, const domain::Part& part, geometry::Vec3 n) {
    const auto axis = assemblyAxisOf(item.placement(), n);
    if (!axis)
        return readOnly("'" + item.name() +
                        "' is not placed square to the project axes; its edges cannot be moved in this view.");
    EdgeMapping m;
    m.assemblyAxis = axis->first;
    m.assemblyNegative = axis->second;
    if (const auto name = resizeParameter(item, axis->first)) {
        const auto value = itemParameter(item, *name);
        if (!value) return readOnly("'" + item.name() + "' has no parameter '" + *name + "'.");
        m.kind = EdgeEditKind::PanelSize;
        m.parameter = *name;
        m.value = *value;
    } else {
        m.kind = EdgeEditKind::PanelThickness;
        m.parameter = "thickness";
        m.value = part.thickness;
    }
    return m;
}

/// Mapping of a cabinet outline edge.
EdgeMapping outlineMapping(const project::Item& item, geometry::Vec3 n) {
    const auto axis = assemblyAxisOf(item.placement(), n);
    if (!axis)
        return readOnly("'" + item.name() +
                        "' is not placed square to this view; resize it with its parameters (width / height / depth).");
    const auto name = resizeParameter(item, axis->first);
    const auto value = name ? itemParameter(item, *name) : std::nullopt;
    if (!name || !value) return readOnly("'" + item.name() + "' has no size parameter along this edge.");
    EdgeMapping m;
    m.kind = EdgeEditKind::CabinetParameter;
    m.parameter = *name;
    m.assemblyAxis = axis->first;
    m.assemblyNegative = axis->second;
    m.value = *value;
    return m;
}

/// Mapping of an internal cabinet part edge (see projectParts()).
EdgeMapping cabinetPartMapping(const project::Item& item, const domain::Part& part, const ProjectedOutline* outline,
                               const ProjectionEdge& edge, geometry::Vec3 n) {
    if (outline) {
        const ProjectionEdge& o = outline->edge(edge.side);
        if (std::abs(o.position - edge.position) <= kOnOutline && o.mapping.editable()) return o.mapping;
    }
    if (part.role == domain::PartRole::Plinth) {
        const auto axis = assemblyAxisOf(item.placement(), n);
        const auto plinth = itemParameter(item, furniture::param::kPlinthHeight);
        if (axis && axis->first == ResizeAxis::Z && !axis->second && plinth &&
            std::abs(part.bounds().max.z - *plinth) <= kOnOutline) {
            EdgeMapping m;
            m.kind = EdgeEditKind::CabinetParameter;
            m.parameter = furniture::param::kPlinthHeight;
            m.assemblyAxis = ResizeAxis::Z;
            m.value = *plinth;
            return m;
        }
    }
    EdgeMapping m;
    m.kind = EdgeEditKind::ConvertCabinet;
    m.parameter = "size";
    m.value = std::abs(edge.position - edge.opposite);
    m.reason = "This edge of '" + part.name + "' comes from the construction of cabinet '" + item.name() +
               "'; moving it converts the cabinet to panels first (Undo brings the cabinet back).";
    return m;
}

drawings::PanelAspect aspectOf(ProjectionView view, const geometry::Transform& world) {
    const auto basis = drawings::viewBasis(toViewKind(view));
    const geometry::Vec3 t = world.zAxis;
    auto parallel = [&](geometry::Vec3 a) { return std::abs(std::abs(geometry::dot(t, a)) - 1.0) < 1e-9; };
    if (parallel(basis.toViewer)) return drawings::PanelAspect::FaceOn;
    if (parallel(basis.right)) return drawings::PanelAspect::EdgeOnVertical;
    if (parallel(basis.up)) return drawings::PanelAspect::EdgeOnHorizontal;
    return drawings::PanelAspect::Oblique;
}

std::array<ProjectionEdge, 4> rectEdges(ProjectionView view, const geometry::Rect2& r, const std::string& itemId,
                                        const std::string& partId) {
    std::array<ProjectionEdge, 4> e;
    for (ViewSide s : kViewSides) e[static_cast<std::size_t>(s)] = rectEdge(view, r, s, itemId, partId);
    return e;
}

} // namespace

drawings::ViewKind toViewKind(ProjectionView view) noexcept {
    switch (view) {
    case ProjectionView::Front: return drawings::ViewKind::Front;
    case ProjectionView::Back: return drawings::ViewKind::Back;
    case ProjectionView::Left: return drawings::ViewKind::Left;
    case ProjectionView::Right: return drawings::ViewKind::Right;
    case ProjectionView::Top: return drawings::ViewKind::Top;
    case ProjectionView::Bottom: break;
    }
    return drawings::ViewKind::Bottom;
}

const char* toString(ProjectionView view) noexcept { return drawings::toString(toViewKind(view)); }

ViewAxes viewAxes(ProjectionView view) noexcept {
    const auto b = drawings::viewBasis(toViewKind(view));
    auto axisOf = [](geometry::Vec3 v, Axis& a, int& s) {
        if (std::abs(v.x) > 0.5) { a = Axis::X; s = v.x > 0 ? 1 : -1; }
        else if (std::abs(v.y) > 0.5) { a = Axis::Y; s = v.y > 0 ? 1 : -1; }
        else { a = Axis::Z; s = v.z > 0 ? 1 : -1; }
    };
    ViewAxes out;
    axisOf(b.right, out.uAxis, out.uSign);
    axisOf(b.up, out.vAxis, out.vSign);
    axisOf(b.toViewer, out.depthAxis, out.depthSign);
    return out;
}

geometry::Vec2 toView(ProjectionView view, geometry::Vec3 p) noexcept {
    const auto b = drawings::viewBasis(toViewKind(view));
    return {geometry::dot(p, b.right), geometry::dot(p, b.up)};
}

double viewDepth(ProjectionView view, geometry::Vec3 p) noexcept {
    return geometry::dot(p, drawings::viewBasis(toViewKind(view)).toViewer);
}

geometry::Vec3 fromView(ProjectionView view, geometry::Vec2 uv, double depth) noexcept {
    const auto b = drawings::viewBasis(toViewKind(view));
    return b.right * uv.x + b.up * uv.y + b.toViewer * depth;
}

geometry::Vec3 viewDeltaToModel(ProjectionView view, geometry::Vec2 delta) noexcept { return fromView(view, delta, 0); }

geometry::Rect2 viewRect(ProjectionView view, const geometry::Aabb& box) noexcept {
    geometry::Rect2 r;
    if (box.empty()) return r;
    for (int i = 0; i < 8; ++i)
        r.expand(toView(view, {(i & 1) ? box.max.x : box.min.x, (i & 2) ? box.max.y : box.min.y,
                               (i & 4) ? box.max.z : box.min.z}));
    return r;
}

ViewSide oppositeSide(ViewSide side) noexcept {
    switch (side) {
    case ViewSide::Left: return ViewSide::Right;
    case ViewSide::Right: return ViewSide::Left;
    case ViewSide::Bottom: return ViewSide::Top;
    case ViewSide::Top: break;
    }
    return ViewSide::Bottom;
}

geometry::Vec2 ProjectionEdge::start() const noexcept {
    return isVertical(side) ? geometry::Vec2{position, extentMin} : geometry::Vec2{extentMin, position};
}

geometry::Vec2 ProjectionEdge::end() const noexcept {
    return isVertical(side) ? geometry::Vec2{position, extentMax} : geometry::Vec2{extentMax, position};
}

const ProjectedPart* Projection::findPart(const std::string& partId) const noexcept {
    for (const auto& p : parts)
        if (p.partId == partId) return &p;
    return nullptr;
}

const ProjectedOutline* Projection::findOutline(const std::string& itemId) const noexcept {
    for (const auto& o : outlines)
        if (o.itemId == itemId) return &o;
    return nullptr;
}

Projection projectParts(const project::Project& project, const project::Resolved& resolved, ProjectionView view) {
    Projection out;
    out.view = view;
    struct Sorted {
        ProjectedPart part;
        std::size_t order;
    };
    std::vector<Sorted> parts;
    for (const auto& item : project.items) {
        const domain::Assembly* assembly = resolved.model.findAssembly(domain::AssemblyId(item.id()));
        if (assembly == nullptr) continue;
        const ProjectedOutline* outline = nullptr;
        if (item.cabinet()) {
            const auto w = itemParameter(item, furniture::param::kWidth);
            const auto d = itemParameter(item, furniture::param::kDepth);
            const auto h = itemParameter(item, furniture::param::kHeight);
            if (w && d && h) {
                ProjectedOutline o;
                o.itemId = item.id();
                o.name = item.name();
                const auto box = geometry::Aabb::fromSize({*w, *d, *h}).transformed(item.placement());
                o.rect = viewRect(view, box);
                const double d0 = viewDepth(view, box.min), d1 = viewDepth(view, box.max);
                o.depthNear = std::max(d0, d1);
                o.depthFar = std::min(d0, d1);
                o.edges = rectEdges(view, o.rect, item.id(), {});
                for (auto& e : o.edges) e.mapping = outlineMapping(item, outwardNormal(view, e.side));
                out.outlines.push_back(std::move(o));
                outline = &out.outlines.back();
            }
        }
        for (const auto& part : assembly->parts) {
            const geometry::Transform world = assembly->placement * part.placement;
            const auto box = part.localBounds().transformed(world);
            if (box.empty()) continue;
            ProjectedPart p;
            p.itemId = item.id();
            p.partId = part.id.str();
            p.name = part.name;
            p.role = part.role;
            p.cabinetPart = item.isCabinet();
            p.rect = viewRect(view, box);
            const double d0 = viewDepth(view, box.min), d1 = viewDepth(view, box.max);
            p.depthNear = std::max(d0, d1);
            p.depthFar = std::min(d0, d1);
            p.axisAligned = drawings::isAxisAligned(world);
            p.aspect = aspectOf(view, world);
            if (p.aspect == drawings::PanelAspect::FaceOn && part.shape && !part.shape->outer.vertices.empty()) {
                const auto local = geometry::tessellate(part.shape->outer, kChordTolerance);
                for (const auto& v : local.vertices)
                    p.contour.vertices.push_back(toView(view, world.applyPoint({v.x, v.y, 0})));
            }
            p.edges = rectEdges(view, p.rect, p.itemId, p.partId);
            for (auto& e : p.edges) {
                const geometry::Vec3 n = outwardNormal(view, e.side);
                if (!p.axisAligned)
                    e.mapping = readOnly("'" + part.name + "' is not placed square to the project axes; its edges "
                                                           "cannot be moved in this view.");
                else if (item.isCabinet())
                    e.mapping = cabinetPartMapping(item, part, outline, e, n);
                else
                    e.mapping = panelMapping(item, part, n);
            }
            out.bounds.expand(p.rect);
            parts.push_back({std::move(p), parts.size()});
        }
    }
    std::stable_sort(parts.begin(), parts.end(), [](const Sorted& a, const Sorted& b) {
        if (a.part.depthNear != b.part.depthNear) return a.part.depthNear < b.part.depthNear;
        if (a.part.depthFar != b.part.depthFar) return a.part.depthFar < b.part.depthFar;
        return a.order < b.order;
    });
    out.parts.reserve(parts.size());
    for (auto& s : parts) out.parts.push_back(std::move(s.part));
    return out;
}

Projection projectParts(const Session& session, ProjectionView view) {
    if (const project::Resolved* r = session.resolved()) return projectParts(session.project(), *r, view);
    Projection empty;
    empty.view = view;
    return empty;
}

// --- hit testing ---------------------------------------------------------------------------------

namespace {

/// Hit of one rectangle with its edges; nullopt when the point is not on it.
std::optional<ProjectionHit> hitRect(const geometry::Rect2& rect, const std::array<ProjectionEdge, 4>& edges,
                                     const geometry::Polygon2* contour, geometry::Vec2 point, double tol) {
    if (rect.empty()) return std::nullopt;
    const geometry::Rect2 grown = rect.inflated(tol);
    if (point.x < grown.min.x || point.x > grown.max.x || point.y < grown.min.y || point.y > grown.max.y)
        return std::nullopt;
    int bestV = -1, bestH = -1;
    double dV = std::numeric_limits<double>::infinity(), dH = dV;
    for (ViewSide s : kViewSides) {
        const auto& e = edges[static_cast<std::size_t>(s)];
        const double d = std::abs((isVertical(s) ? point.x : point.y) - e.position);
        if (d > tol) continue;
        if (isVertical(s) && d < dV) { dV = d; bestV = static_cast<int>(s); }
        if (!isVertical(s) && d < dH) { dH = d; bestH = static_cast<int>(s); }
    }
    ProjectionHit hit;
    if (bestV >= 0 && bestH >= 0) {
        hit.kind = HitKind::Corner;
        const auto& v = edges[static_cast<std::size_t>(bestV)];
        const auto& h = edges[static_cast<std::size_t>(bestH)];
        hit.edge = dV <= dH ? v : h;
        hit.edge2 = dV <= dH ? h : v;
        hit.corner = {v.position, h.position};
        return hit;
    }
    if (bestV >= 0 || bestH >= 0) {
        hit.kind = HitKind::Edge;
        hit.edge = edges[static_cast<std::size_t>(bestV >= 0 ? bestV : bestH)];
        return hit;
    }
    if (point.x < rect.min.x || point.x > rect.max.x || point.y < rect.min.y || point.y > rect.max.y)
        return std::nullopt;
    if (contour && !contour->vertices.empty() &&
        geometry::locatePoint(*contour, point) == geometry::PointLocation::Outside)
        return std::nullopt;
    hit.kind = HitKind::Part;
    return hit;
}

std::optional<ProjectionHit> hitPart(const ProjectedPart& p, geometry::Vec2 point, double tol) {
    auto h = hitRect(p.rect, p.edges, &p.contour, point, tol);
    if (!h) return std::nullopt;
    h->itemId = p.itemId;
    h->partId = p.partId;
    return h;
}

std::optional<ProjectionHit> hitOutline(const ProjectedOutline& o, geometry::Vec2 point, double tol) {
    auto h = hitRect(o.rect, o.edges, nullptr, point, tol);
    if (!h) return std::nullopt;
    h->itemId = o.itemId;
    h->onOutline = true;
    if (h->kind == HitKind::Part) h->kind = HitKind::Outline;
    return h;
}

} // namespace

ProjectionHit hitTest(const Projection& projection, geometry::Vec2 point, double tolerance,
                      const HitPreference& prefer) {
    const double tol = std::isfinite(tolerance) ? std::max(0.0, tolerance) : 0.0;
    if (!prefer.itemId.empty()) {
        if (prefer.partId.empty()) {
            if (const auto* o = projection.findOutline(prefer.itemId))
                if (auto h = hitOutline(*o, point, tol)) return *h;
        } else if (const auto* p = projection.findPart(prefer.partId)) {
            if (auto h = hitPart(*p, point, tol)) return *h;
        }
    }
    for (auto it = projection.parts.rbegin(); it != projection.parts.rend(); ++it)
        if (auto h = hitPart(*it, point, tol)) return *h;
    for (auto it = projection.outlines.rbegin(); it != projection.outlines.rend(); ++it)
        if (auto h = hitOutline(*it, point, tol)) return *h;
    return {};
}

} // namespace fos::app
