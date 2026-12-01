// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/viewport/view_cube.hpp"

#include "fos/core/units.hpp"
#include "fos/geometry/ray.hpp"

#include <cmath>

namespace fos::viewport {
using geometry::Vec2;
using geometry::Vec3;

namespace {
int signOf(double c) noexcept {
    if (std::abs(c) < 1.0 - kViewCubeBorder) return 0;
    return c > 0 ? 1 : -1;
}
double comp(Vec3 v, int axis) noexcept { return axis == 0 ? v.x : axis == 1 ? v.y : v.z; }
int comp(ViewCubeRegion r, int axis) noexcept { return axis == 0 ? r.x : axis == 1 ? r.y : r.z; }
Vec3 axisVec(int axis, double value) noexcept {
    Vec3 v{0, 0, 0};
    (axis == 0 ? v.x : axis == 1 ? v.y : v.z) = value;
    return v;
}
} // namespace

std::optional<ViewCubeRegion> viewCubeHit(const geometry::ViewBasis& view, double u, double v) noexcept {
    if (!std::isfinite(u) || !std::isfinite(v)) return std::nullopt;
    const geometry::Ray3 ray{view.right * u + view.up * v + view.towardViewer * 4.0, -view.towardViewer};
    const auto hit = geometry::intersectRayAabb(ray, geometry::Aabb{{-1, -1, -1}, {1, 1, 1}});
    if (!hit) return std::nullopt;
    const Vec3 p = ray.at(hit->tMin);
    // The face hit is the coordinate with the largest magnitude (== 1); it always contributes.
    int face = 0;
    for (int a = 1; a < 3; ++a)
        if (std::abs(comp(p, a)) > std::abs(comp(p, face))) face = a;
    ViewCubeRegion r;
    int* out[3] = {&r.x, &r.y, &r.z};
    for (int a = 0; a < 3; ++a) *out[a] = a == face ? (comp(p, a) > 0 ? 1 : -1) : signOf(comp(p, a));
    return r;
}

std::optional<std::pair<double, double>> yawPitchFor(Vec3 d, double currentYaw) noexcept {
    const double len = geometry::length(d);
    if (!std::isfinite(len) || len == 0) return std::nullopt;
    d = d * (1.0 / len);
    const double pitch = core::radToDeg(std::asin(std::clamp(d.z, -1.0, 1.0)));
    const double horizontal = std::hypot(d.x, d.y);
    double yaw = 0;
    if (horizontal < 1e-9) {
        yaw = std::isfinite(currentYaw) ? std::round(currentYaw / 90.0) * 90.0 : 0.0;
        yaw = std::remainder(yaw, 360.0);
        if (yaw == -180.0) yaw = 180.0;
    } else {
        yaw = core::radToDeg(std::atan2(d.x, -d.y));
    }
    return std::pair{yaw, pitch};
}

std::vector<std::array<Vec2, 4>> viewCubeRegionQuads(const geometry::ViewBasis& view, ViewCubeRegion region) {
    std::vector<std::array<Vec2, 4>> out;
    const double inner = 1.0 - kViewCubeBorder;
    // Interval of a cell along an in-face axis for the region sign on that axis.
    auto interval = [&](int s) { return s == 0 ? std::pair{-inner, inner} : s > 0 ? std::pair{inner, 1.0} : std::pair{-1.0, -inner}; };
    for (int face = 0; face < 3; ++face) {
        const int s = comp(region, face);
        if (s == 0) continue;
        const Vec3 normal = axisVec(face, s);
        if (geometry::dot(normal, view.towardViewer) <= 1e-9) continue;
        const int a = (face + 1) % 3, b = (face + 2) % 3;
        const auto [a0, a1] = interval(comp(region, a));
        const auto [b0, b1] = interval(comp(region, b));
        const Vec3 corners[4] = {normal + axisVec(a, a0) + axisVec(b, b0), normal + axisVec(a, a1) + axisVec(b, b0),
                                 normal + axisVec(a, a1) + axisVec(b, b1), normal + axisVec(a, a0) + axisVec(b, b1)};
        std::array<Vec2, 4> q;
        for (int i = 0; i < 4; ++i) q[static_cast<std::size_t>(i)] = Vec2{geometry::dot(corners[i], view.right), geometry::dot(corners[i], view.up)};
        out.push_back(q);
    }
    return out;
}

} // namespace fos::viewport
