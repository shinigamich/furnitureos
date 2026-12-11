// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/viewport/profile_mesh.hpp"

#include <algorithm>
#include <cmath>

namespace fos::viewport {
using geometry::Vec3;

double profileChordTolerance(const domain::ProfilePart& part) noexcept {
    const geometry::Rect2 b = domain::sectionBounds(part.outline);
    const double size = std::max(b.max.x - b.min.x, b.max.y - b.min.y);
    return std::clamp(size / 3000.0, 0.01, kMaxShapeChordTolerance);
}

core::Result<ShapedPartGeometry> makeProfileGeometry(const domain::ProfilePart& part, double chordTolerance) {
    if (auto ok = domain::validateProfilePart(part); !ok) return ok.error();
    // Unit-thickness extrusion in (u, v, w); w = 0 is the start cap, w = 1 the end cap.
    auto flat = makeShapedPartGeometry(part.outline.outer, part.outline.holes, 1.0, chordTolerance);
    if (!flat) return flat.error();
    ShapedPartGeometry g = std::move(flat.value());
    const auto map = [&](Vec3 q) {
        const geometry::Vec2 p{q.x, q.y};
        const double x0 = domain::profileStartX(part, p);
        const double x1 = domain::profileEndX(part, p);
        return Vec3{x0 + q.z * (x1 - x0), q.x, q.y};
    };
    for (auto& q : g.mesh.positions) q = map(q);
    // (u, v, w) -> (x, y, z) has Jacobian determinant x1 - x0 > 0: orientation is kept, so the
    // face normal from the mapped corners still points outwards. Faces do not share vertices
    // across planes (flat shading), so every vertex gets the normal of its faces.
    for (std::size_t t = 0; t + 2 < g.mesh.indices.size(); t += 3) {
        const auto i0 = g.mesh.indices[t], i1 = g.mesh.indices[t + 1], i2 = g.mesh.indices[t + 2];
        const Vec3 a = g.mesh.positions[i0], b = g.mesh.positions[i1], c = g.mesh.positions[i2];
        const Vec3 n = cross(b - a, c - a);
        const double len = length(n);
        if (!(len > 1e-12)) continue; // degenerate sliver: keep the previous normal
        const Vec3 unit = n * (1.0 / len);
        g.mesh.normals[i0] = g.mesh.normals[i1] = g.mesh.normals[i2] = unit;
    }
    for (auto& e : g.edges) {
        e.a = map(e.a);
        e.b = map(e.b);
    }
    return g;
}

} // namespace fos::viewport
