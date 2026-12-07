// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/tools3d_pick.hpp"

#include "edit_tools_detail.hpp"
#include "fos/geometry/segment.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace fos::app {

namespace {

double get(geometry::Vec3 v, Axis a) { return detail::axisValue(v, a); }
void set(geometry::Vec3& v, Axis a, double value) { (a == Axis::X ? v.x : a == Axis::Y ? v.y : v.z) = value; }

/// Corners of a face rectangle in order around it.
std::array<geometry::Vec3, 4> corners(const PickedFace& f) {
    const auto [u, v] = planeAxes(f.axis);
    std::array<geometry::Vec3, 4> out{f.rect.min, f.rect.min, f.rect.max, f.rect.min};
    set(out[1], u, get(f.rect.max, u));
    set(out[3], v, get(f.rect.max, v));
    return out;
}


} // namespace

Axis nextDrawAxis(Axis axis) { return axis == Axis::Z ? Axis::Y : axis == Axis::Y ? Axis::X : Axis::Z; }

DrawPlane drawPlaneThrough(geometry::Vec3 point, Axis axis, const PickedFace* face, bool flip) {
    DrawPlane plane = face && face->axis == axis ? drawPlaneOnFace(*face) : DrawPlane{axis, get(point, axis), true};
    if (flip) plane.growPositive = !plane.growPositive;
    return plane;
}

std::optional<std::pair<DrawPlane, geometry::Vec3>> drawStartFromRay(const project::Resolved& resolved,
                                                                     const geometry::Ray3& ray,
                                                                     const std::string& partId, double grid) {
    DrawPlane plane;
    geometry::Vec3 point;
    if (partId.empty()) {
        const auto floor = intersectAxisPlane(ray, Axis::Z, 0.0);
        if (!floor) return std::nullopt;
        plane = {Axis::Z, 0.0, true};
        point = *floor;
    } else {
        const auto any = faceAt(resolved, partId, {});
        if (!any) return std::nullopt;
        const auto range = geometry::intersectRayAabb(ray, any->partBox);
        if (!range) return std::nullopt;
        const auto face = faceAt(resolved, partId, ray.at(range->tMin));
        if (!face) return std::nullopt;
        plane = drawPlaneOnFace(*face);
        point = ray.at(range->tMin);
    }
    const auto [u, v] = planeAxes(plane.axis);
    for (Axis a : {u, v})
        if (grid > 0) set(point, a, std::round(get(point, a) / grid) * grid);
    set(point, plane.axis, plane.offset);
    return std::pair{plane, point};
}

std::vector<PickedFace> partFaces(const PickedFace& face) {
    std::vector<PickedFace> out;
    for (Axis a : {Axis::X, Axis::Y, Axis::Z})
        for (bool positive : {false, true}) {
            PickedFace f = face;
            f.axis = a;
            f.positive = positive;
            f.offset = positive ? get(face.partBox.max, a) : get(face.partBox.min, a);
            f.rect = face.partBox;
            set(f.rect.min, a, f.offset);
            set(f.rect.max, a, f.offset);
            out.push_back(f);
        }
    return out;
}

bool isEdgeFace(const PickedFace& face) {
    const geometry::Vec3 size = face.partBox.size();
    const double thinnest = std::min({size.x, size.y, size.z});
    const auto [u, v] = planeAxes(face.axis);
    const double a = get(size, u), b = get(size, v);
    const double small = std::min(a, b), large = std::max(a, b);
    return small <= thinnest + 1e-6 && small < large - 1e-6;
}

std::optional<double> screenDistanceToFace(const PickedFace& face, geometry::Vec2 cursor,
                                           const ScreenProjector& project) {
    std::array<geometry::Vec2, 4> s;
    const auto c = corners(face);
    for (std::size_t i = 0; i < 4; ++i) {
        const auto p = project(c[i]);
        if (!p) return std::nullopt;
        s[i] = *p;
    }
    // Inside the (convex) projected quad: the cursor is on the same side of every edge.
    int positive = 0, negative = 0;
    double best = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < 4; ++i) {
        const geometry::Vec2 a = s[i], b = s[(i + 1) % 4];
        const double side = geometry::cross(b - a, cursor - a);
        if (side > 1e-9) ++positive;
        if (side < -1e-9) ++negative;
        best = std::min(best, geometry::distancePointSegment(cursor, {a, b}));
    }
    if (positive == 0 || negative == 0) return 0.0;
    return best;
}

std::optional<FacePick> pickWithEdgeTolerance(const std::optional<FacePick>& direct, double directT,
                                              const std::vector<PickedFace>& nearby, const geometry::Ray3& ray,
                                              geometry::Vec2 cursor, const ScreenProjector& project,
                                              double tolerancePx) {
    if (direct && isEdgeFace(direct->face)) return direct;
    std::optional<FacePick> best;
    double bestDistance = std::numeric_limits<double>::infinity();
    for (const auto& part : nearby)
        for (const auto& f : partFaces(part)) {
            if (!isEdgeFace(f)) continue;
            const double facing = get(ray.direction, f.axis) * (f.positive ? 1.0 : -1.0);
            if (!(facing < -1e-9)) continue; // seen edge-on or from behind
            const auto d = screenDistanceToFace(f, cursor, project);
            if (!d || *d > tolerancePx || !(*d < bestDistance - 1e-9)) continue;
            const double t = (f.offset - get(ray.origin, f.axis)) / get(ray.direction, f.axis);
            if (!std::isfinite(t) || t < 0) continue;
            if (direct && t > directT + 1.0) continue; // behind the surface under the cursor
            geometry::Vec3 point = ray.at(t);
            for (Axis a : {Axis::X, Axis::Y, Axis::Z})
                set(point, a, std::clamp(get(point, a), get(f.rect.min, a), get(f.rect.max, a)));
            best = FacePick{f, point};
            bestDistance = *d;
        }
    return best ? best : direct;
}

} // namespace fos::app
