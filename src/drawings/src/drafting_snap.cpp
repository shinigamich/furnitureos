// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/drawings/drafting_snap.hpp"

#include "drafting_internal.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fos::drawings {

const char* toString(SnapKind k) noexcept {
    switch (k) {
    case SnapKind::Endpoint: return "endpoint";
    case SnapKind::Midpoint: return "midpoint";
    case SnapKind::Center: return "center";
    case SnapKind::Quadrant: return "quadrant";
    case SnapKind::Intersection: return "intersection";
    case SnapKind::Perpendicular: return "perpendicular";
    }
    return "endpoint";
}

double distanceToSegment(Vec2 p, Vec2 a, Vec2 b) noexcept {
    const Vec2 ab = b - a;
    const double l2 = dot(ab, ab);
    if (l2 <= 0) return length(p - a);
    const double t = std::clamp(dot(p - a, ab) / l2, 0.0, 1.0);
    return length(p - (a + ab * t));
}

namespace {

int rank(SnapKind k) noexcept {
    switch (k) {
    case SnapKind::Endpoint: return 0;
    case SnapKind::Intersection: return 1;
    case SnapKind::Center: return 2;
    case SnapKind::Midpoint: return 3;
    case SnapKind::Quadrant: return 4;
    case SnapKind::Perpendicular: return 5;
    }
    return 6;
}

bool onArc(double angleDeg, double startDeg, double endDeg) noexcept {
    auto norm = [](double a) {
        a = std::fmod(a, 360.0);
        return a < 0 ? a + 360.0 : a;
    };
    const double s = norm(startDeg), a = norm(angleDeg);
    double sweep = norm(endDeg - startDeg);
    if (sweep <= 1e-12) sweep = 360.0;
    return norm(a - s) <= sweep + 1e-9;
}

struct Picker {
    const DraftSheetRender& render;
    Vec2 cursor;
    double tolerance;
    std::optional<SnapResult> best;

    std::optional<DraftAnchor> modelAnchor(const std::string& viewId, const std::string& partId, Vec2 p) const {
        if (viewId.empty() || partId.empty()) return std::nullopt;
        const RenderedSheetView* v = render.findView(viewId);
        return v != nullptr ? anchorAt(*v, partId, p) : std::nullopt;
    }
    void offer(Vec2 p, SnapKind kind, std::optional<DraftAnchor> anchor, const std::string& viewId,
               const std::string& partId, const std::string& entityId) {
        const double d = length(p - cursor);
        if (!(d <= tolerance)) return;
        if (best) {
            if (d > best->distance + 1e-9) return;
            if (std::fabs(d - best->distance) <= 1e-9 && rank(kind) >= rank(best->kind)) return;
        }
        best = SnapResult{p, kind, d, std::move(anchor), viewId, partId, entityId};
    }
    void offerOnSegment(const SnapSegment& s, Vec2 p, SnapKind kind) {
        const double d = length(p - cursor);
        if (!(d <= tolerance)) return;
        offer(p, kind, s.entityId.empty() ? modelAnchor(s.viewId, s.partId, p) : std::nullopt, s.viewId, s.partId,
              s.entityId);
    }
};

std::optional<Vec2> intersect(const SnapSegment& s, const SnapSegment& t) {
    const Vec2 r = s.b - s.a, q = t.b - t.a;
    const double den = cross(r, q);
    const double scale = length(r) * length(q);
    if (std::fabs(den) <= 1e-12 * std::max(scale, 1e-12)) return std::nullopt;
    const double u = cross(t.a - s.a, q) / den, v = cross(t.a - s.a, r) / den;
    const double e = 1e-9;
    if (u < -e || u > 1 + e || v < -e || v > 1 + e) return std::nullopt;
    return s.a + r * u;
}

} // namespace

std::optional<SnapResult> snapPoint(const DraftSheetRender& render, Vec2 cursor, const SnapOptions& o,
                                    std::optional<Vec2> from) {
    if (!(o.tolerance > 0)) return std::nullopt;
    Picker pk{render, cursor, o.tolerance, std::nullopt};
    auto wanted = [&](const std::string& entityId) { return entityId.empty() ? o.viewGeometry : o.userGeometry; };
    std::vector<const SnapSegment*> near;
    for (const SnapSegment& s : render.segments) {
        if (!wanted(s.entityId)) continue;
        if (o.endpoints) {
            if (length(s.a - cursor) <= o.tolerance)
                pk.offer(s.a, SnapKind::Endpoint,
                         s.entityId.empty() ? pk.modelAnchor(s.viewId, s.partId, s.a) : s.anchorA, s.viewId, s.partId,
                         s.entityId);
            if (length(s.b - cursor) <= o.tolerance)
                pk.offer(s.b, SnapKind::Endpoint,
                         s.entityId.empty() ? pk.modelAnchor(s.viewId, s.partId, s.b) : s.anchorB, s.viewId, s.partId,
                         s.entityId);
        }
        if (o.midpoints) pk.offerOnSegment(s, (s.a + s.b) * 0.5, SnapKind::Midpoint);
        if (distanceToSegment(cursor, s.a, s.b) <= o.tolerance) near.push_back(&s);
    }
    for (const SnapCircle& c : render.circles) {
        if (!wanted(c.entityId)) continue;
        const std::optional<DraftAnchor> centerAnchor =
            c.entityId.empty() ? pk.modelAnchor(c.viewId, c.partId, c.center) : c.centerAnchor;
        if (o.centers) pk.offer(c.center, SnapKind::Center, centerAnchor, c.viewId, c.partId, c.entityId);
        auto onCurve = [&](Vec2 p, SnapKind kind) {
            pk.offer(p, kind, c.entityId.empty() ? pk.modelAnchor(c.viewId, c.partId, p) : std::nullopt, c.viewId,
                     c.partId, c.entityId);
        };
        if (o.quadrants)
            for (double a : {0.0, 90.0, 180.0, 270.0})
                if (c.full || onArc(a, c.startDeg, c.endDeg)) onCurve(c.center + detail::unitAt(a) * c.radius, SnapKind::Quadrant);
        if (o.endpoints && !c.full) {
            onCurve(c.center + detail::unitAt(c.startDeg) * c.radius, SnapKind::Endpoint);
            onCurve(c.center + detail::unitAt(c.endDeg) * c.radius, SnapKind::Endpoint);
        }
    }
    if (o.intersections)
        for (std::size_t i = 0; i < near.size(); ++i)
            for (std::size_t j = i + 1; j < near.size(); ++j)
                if (auto p = intersect(*near[i], *near[j])) pk.offerOnSegment(*near[i], *p, SnapKind::Intersection);
    if (o.perpendicular && from)
        for (const SnapSegment* s : near) {
            const Vec2 ab = s->b - s->a;
            const double l2 = dot(ab, ab);
            if (l2 <= 0) continue;
            const double t = dot(*from - s->a, ab) / l2;
            if (t < -1e-9 || t > 1 + 1e-9) continue;
            pk.offerOnSegment(*s, s->a + ab * t, SnapKind::Perpendicular);
        }
    return pk.best;
}

namespace {

double distanceTo(const Primitive& prim, Vec2 p, double tolerance) {
    return std::visit(
        [&](const auto& x) -> double {
            using T = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<T, Line>) {
                return distanceToSegment(p, x.a, x.b);
            } else if constexpr (std::is_same_v<T, Polyline>) {
                double d = std::numeric_limits<double>::infinity();
                const std::size_t n = x.points.size();
                for (std::size_t i = 0; i + 1 < n; ++i) d = std::min(d, distanceToSegment(p, x.points[i], x.points[i + 1]));
                if (x.closed && n > 2) d = std::min(d, distanceToSegment(p, x.points[n - 1], x.points[0]));
                return d;
            } else if constexpr (std::is_same_v<T, Circle>) {
                return std::fabs(length(p - x.center) - x.radius);
            } else if constexpr (std::is_same_v<T, Arc>) {
                const double a = detail::angleDegOf(p - x.center);
                if (onArc(a, x.startDeg, x.endDeg)) return std::fabs(length(p - x.center) - x.radius);
                return std::min(length(p - (x.center + detail::unitAt(x.startDeg) * x.radius)),
                                length(p - (x.center + detail::unitAt(x.endDeg) * x.radius)));
            } else if constexpr (std::is_same_v<T, Text>) {
                return textBox(x).contains(p, tolerance) ? 0.0 : std::numeric_limits<double>::infinity();
            } else {
                return length(p - x.position);
            }
        },
        prim);
}

} // namespace

std::string entityAt(const DraftSheetRender& render, Vec2 paper, double tolerance) {
    std::string best;
    double bestD = tolerance;
    const std::string prefix = "draft/";
    for (const Primitive& prim : render.sheet.primitives) {
        const std::string& el = elementIdOf(prim);
        if (el.size() <= prefix.size() || el.compare(0, prefix.size(), prefix) != 0) continue;
        const double d = distanceTo(prim, paper, tolerance);
        if (d <= bestD) {
            bestD = d;
            best = el.substr(prefix.size());
        }
    }
    return best;
}

std::vector<std::string> entitiesInside(const DraftSheetRender& render, const Rect2& box) {
    std::vector<std::string> out;
    for (const DraftEntityState& e : render.entities)
        if (e.visible && !e.bounds.empty() && box.contains(e.bounds.min) && box.contains(e.bounds.max))
            out.push_back(e.id);
    return out;
}

std::string viewAt(const DraftSheetRender& render, Vec2 paper) {
    std::string best;
    double area = std::numeric_limits<double>::infinity();
    for (const RenderedSheetView& v : render.views)
        if (v.ok && v.paperBounds.contains(paper) && v.paperBounds.width() * v.paperBounds.height() < area) {
            area = v.paperBounds.width() * v.paperBounds.height();
            best = v.id;
        }
    return best;
}

} // namespace fos::drawings
