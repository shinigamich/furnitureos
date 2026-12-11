// SPDX-License-Identifier: AGPL-3.0-only
#include "view_profile.hpp"

#include "fos/core/units.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace fos::drawings::detail {
namespace {

constexpr double kPointEps = 1e-9;
constexpr double kSharpTurnDeg = 1.0;

double rad(double deg) { return deg * std::numbers::pi / 180.0; }

/// Unit tangent of segment `s` at its start (atStart) or end, in the direction of travel.
geometry::Vec2 tangent(const geometry::ContourSegmentInfo& s, bool atStart) {
    if (!s.isArc) {
        const geometry::Vec2 d = s.end - s.start;
        const double l = std::hypot(d.x, d.y);
        return l > 0 ? geometry::Vec2{d.x / l, d.y / l} : geometry::Vec2{1, 0};
    }
    const double phi = rad(s.startAngle + (atStart ? 0.0 : s.sweep));
    const double sign = s.sweep >= 0 ? 1.0 : -1.0;
    return {-std::sin(phi) * sign, std::cos(phi) * sign};
}

/// Points along segment `s` (start included, end excluded); arcs as chords within `tol`.
void segmentPoints(const geometry::ContourSegmentInfo& s, double tol, std::vector<geometry::Vec2>& out) {
    out.push_back(s.start);
    if (!s.isArc) return;
    const double r = s.radius;
    const double half = r > tol ? std::acos(std::clamp(1.0 - tol / r, -1.0, 1.0)) : std::numbers::pi / 2;
    const double step = std::max(2.0 * half, rad(1.0));
    const int n = std::max(1, static_cast<int>(std::ceil(std::fabs(rad(s.sweep)) / step)));
    for (int k = 1; k < n; ++k) {
        const double phi = rad(s.startAngle + s.sweep * k / n);
        out.push_back({s.center.x + r * std::cos(phi), s.center.y + r * std::sin(phi)});
    }
}

} // namespace

std::vector<geometry::Edge3> profileLines(const domain::ProfilePart& part, Vec3 toViewer, double tol) {
    std::vector<geometry::Edge3> out;
    const auto onStart = [&](geometry::Vec2 p) { return Vec3{domain::profileStartX(part, p), p.x, p.y}; };
    const auto onEnd = [&](geometry::Vec2 p) { return Vec3{domain::profileEndX(part, p), p.x, p.y}; };
    const auto lengthwise = [&](geometry::Vec2 p) { out.push_back({onStart(p), onEnd(p)}); };
    const geometry::Vec2 d{toViewer.y, toViewer.z}; // viewer direction in the section plane
    const bool sideways = std::hypot(d.x, d.y) > kPointEps;

    std::vector<const geometry::Contour*> contours{&part.outline.outer};
    for (const auto& h : part.outline.holes) contours.push_back(&h);
    for (const geometry::Contour* c : contours) {
        const std::size_t n = c->size();
        if (n < 2) continue;
        std::vector<geometry::Vec2> pts;
        for (std::size_t i = 0; i < n; ++i) {
            const geometry::ContourSegmentInfo s = geometry::segmentInfo(*c, i);
            const geometry::ContourSegmentInfo prev = geometry::segmentInfo(*c, (i + n - 1) % n);
            // Sharp corner at the segment start: a lengthwise edge.
            const geometry::Vec2 t0 = tangent(prev, false), t1 = tangent(s, true);
            const double turn = std::atan2(std::fabs(cross(t0, t1)), dot(t0, t1));
            const bool sharp = turn > rad(kSharpTurnDeg);
            if (sharp) lengthwise(s.start);
            segmentPoints(s, tol, pts);
            // Silhouette points of an arc: radius perpendicular to the viewer direction.
            if (s.isArc && sideways) {
                const double base = std::atan2(d.y, d.x) * 180.0 / std::numbers::pi;
                for (const double a : {base + 90.0, base - 90.0}) {
                    // Is angle a in [start, end) of the sweep (mod 360)? Each contour vertex is then
                    // tested once, as the start of its segment; a sharp vertex already has its line.
                    double rel = std::fmod((a - s.startAngle) * (s.sweep >= 0 ? 1.0 : -1.0), 360.0);
                    if (rel < 0) rel += 360.0;
                    if (rel > 360.0 - 1e-6) rel = 0.0;
                    if (rel <= 1e-6 && sharp) continue;
                    if (rel < std::fabs(s.sweep) - 1e-6)
                        lengthwise({s.center.x + s.radius * std::cos(rad(a)), s.center.y + s.radius * std::sin(rad(a))});
                }
            }
        }
        for (std::size_t i = 0; i < pts.size(); ++i) {
            const geometry::Vec2 a = pts[i], b = pts[(i + 1) % pts.size()];
            out.push_back({onStart(a), onStart(b)});
            out.push_back({onEnd(a), onEnd(b)});
        }
    }
    return out;
}

void appendProfileLines(const domain::ProfilePart& part, const geometry::Transform& T, const ViewBasis& b,
                        std::vector<HlrEdge>& edges, PartFootprint& fp) {
    fp.partId = part.id.str();
    fp.role = domain::PartRole::Generic;
    fp.aspect = PanelAspect::Oblique;
    fp.depthNear = -std::numeric_limits<double>::infinity();
    fp.depthFar = std::numeric_limits<double>::infinity();
    const Vec3 local{dot(T.xAxis, b.toViewer), dot(T.yAxis, b.toViewer), dot(T.zAxis, b.toViewer)};
    for (const geometry::Edge3& e : profileLines(part, local, kProfileViewChordTolerance)) {
        const Vec3 w0 = T.applyPoint(e.a), w1 = T.applyPoint(e.b);
        const Vec2 a = projectPoint(b, w0), c = projectPoint(b, w1);
        const double d0 = depthOf(b, w0), d1 = depthOf(b, w1);
        fp.rect.expand(a);
        fp.rect.expand(c);
        fp.depthNear = std::max({fp.depthNear, d0, d1});
        fp.depthFar = std::min({fp.depthFar, d0, d1});
        if (std::hypot(c.x - a.x, c.y - a.y) <= kPointEps) continue;
        edges.push_back({a, c, std::max(d0, d1), part.id.str()});
    }
}

} // namespace fos::drawings::detail
