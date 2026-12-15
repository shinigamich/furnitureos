// SPDX-License-Identifier: AGPL-3.0-only
#include "part_mesh.hpp"

#include "fos/geometry/mesh.hpp"
#include "fos/geometry/triangulate.hpp"

#include <cmath>
#include <cstdint>

namespace fos::render::detail {
using geometry::Vec2;
using geometry::Vec3;

std::vector<PartTriangle> boxTriangles(const domain::Part& part) {
    std::vector<PartTriangle> out;
    const geometry::TriangleMesh m = geometry::makeBox({part.length, part.width, part.thickness});
    if (m.empty()) return out;
    // makeBox face order: ZMax (A), ZMin (B), YMin (L1), YMax (L2), XMin (W1), XMax (W2).
    constexpr domain::EdgeSide kSides[4] = {domain::EdgeSide::L1, domain::EdgeSide::L2, domain::EdgeSide::W1,
                                            domain::EdgeSide::W2};
    for (std::size_t t = 0; t < m.triangleCount(); ++t) {
        const std::size_t face = t / 2;
        PartTriangle pt;
        pt.a = m.positions[m.indices[3 * t]];
        pt.b = m.positions[m.indices[3 * t + 1]];
        pt.c = m.positions[m.indices[3 * t + 2]];
        pt.normal = m.normals[m.indices[3 * t]];
        pt.cap = face < 2;
        if (!pt.cap) pt.band = &part.edges[static_cast<std::size_t>(kSides[face - 2])];
        out.push_back(pt);
    }
    return out;
}

core::Result<std::vector<PartTriangle>> shapedTriangles(const domain::Part& part, double chordTolerance) {
    const domain::PartShape& shape = *part.shape;
    const double th = part.thickness;
    if (!(std::isfinite(th) && th > 0))
        return core::makeError(core::ErrorCode::InvalidArgument, "Part '" + part.id.str() + "' has no positive thickness.");
    const geometry::Polygon2 outer = geometry::tessellate(shape.outer, chordTolerance);
    std::vector<geometry::Polygon2> holes;
    for (const auto& c : shape.cutouts) holes.push_back(geometry::tessellate(c, chordTolerance));
    auto tri = geometry::triangulateWithHoles(outer, holes);
    if (!tri.ok()) return tri.error();
    const std::vector<Vec2>& v = tri.value().points;
    std::vector<PartTriangle> out;
    for (const auto& t : tri.value().triangles) {
        const Vec2 p0 = v[t[0]], p1 = v[t[1]], p2 = v[t[2]];
        PartTriangle top{{p0.x, p0.y, th}, {p1.x, p1.y, th}, {p2.x, p2.y, th}, {0, 0, 1}, true, nullptr};
        PartTriangle bottom{{p0.x, p0.y, 0}, {p2.x, p2.y, 0}, {p1.x, p1.y, 0}, {0, 0, -1}, true, nullptr};
        out.push_back(top);
        out.push_back(bottom);
    }
    // Side walls: rings outer (CCW) then holes (CW); outward = right of the traversal. A ring point
    // equal to a contour vertex k starts outer segment k.
    const auto& rs = tri.value().ringStart;
    const auto vertexIndex = [&](Vec2 p) -> int {
        for (std::size_t k = 0; k < shape.outer.vertices.size(); ++k)
            if (shape.outer.vertices[k].point == p) return static_cast<int>(k);
        return -1;
    };
    for (std::size_t r = 0; r + 1 < rs.size(); ++r) {
        const std::size_t s = rs[r], n = rs[r + 1] - rs[r];
        int seg = -1;
        if (r == 0)
            for (std::size_t i = n; i-- > 0 && seg < 0;) seg = vertexIndex(v[s + i]);
        for (std::size_t i = 0; i < n; ++i) {
            if (r == 0)
                if (const int k = vertexIndex(v[s + i]); k >= 0) seg = k;
            const Vec2 a = v[s + i], b = v[s + (i + 1) % n];
            const Vec2 d = b - a;
            const double l = geometry::length(d);
            if (l <= 0) continue;
            const Vec3 nrm{d.y / l, -d.x / l, 0};
            const std::optional<domain::EdgeBandId>* band = nullptr;
            if (r == 0 && seg >= 0 && static_cast<std::size_t>(seg) < shape.outerEdges.size())
                band = &shape.outerEdges[static_cast<std::size_t>(seg)];
            static const std::optional<domain::EdgeBandId> kRaw;
            if (r == 0 && band == nullptr) band = &kRaw;
            const Vec3 a0{a.x, a.y, 0}, b0{b.x, b.y, 0}, b1{b.x, b.y, th}, a1{a.x, a.y, th};
            out.push_back({a0, b0, b1, nrm, false, band});
            out.push_back({a0, b1, a1, nrm, false, band});
        }
    }
    return out;
}

std::vector<PartTriangle> bentTriangles(const domain::Part& part, double chordTolerance) {
    std::vector<PartTriangle> out;
    const geometry::SweptBox body = domain::bentPartMesh(part, chordTolerance);
    const geometry::TriangleMesh& m = body.mesh;
    if (m.empty()) return out;
    const domain::PartBend& bend = *part.bend;
    for (std::size_t t = 0; t < m.triangleCount(); ++t) {
        const std::uint32_t i0 = m.indices[3 * t], i1 = m.indices[3 * t + 1], i2 = m.indices[3 * t + 2];
        PartTriangle pt;
        pt.a = m.positions[i0];
        pt.b = m.positions[i1];
        pt.c = m.positions[i2];
        const Vec3 n = geometry::cross(pt.b - pt.a, pt.c - pt.a);
        const double len = geometry::length(n);
        if (!(len > 0)) continue;
        pt.normal = n * (1.0 / len);
        const Vec3 fn = body.flatNormals[i0];
        pt.cap = std::fabs(fn.z) > 0.5;
        const double s0 = (body.flatPositions[i0].x + body.flatPositions[i1].x + body.flatPositions[i2].x) / 3.0;
        const geometry::Transform f = domain::bendSectionFrame(bend, part.length, part.thickness, s0);
        pt.localFrame = true;
        if (pt.cap || std::fabs(fn.y) > 0.5) {
            // Faces A/B: (length, width); sides L1/L2: (length, thickness), as flat edges (u along
            // the edge, v = local z).
            pt.lengthAxis = f.xAxis;
            pt.widthAxis = pt.cap ? f.yAxis : f.zAxis;
            pt.uvOrigin = f.origin - f.xAxis * s0;
        } else {
            pt.lengthAxis = f.yAxis; // end faces W1/W2: (width, thickness)
            pt.widthAxis = f.zAxis;
            pt.uvOrigin = f.origin;
        }
        if (!pt.cap) {
            const domain::EdgeSide side = std::fabs(fn.y) > 0.5 ? (fn.y < 0 ? domain::EdgeSide::L1 : domain::EdgeSide::L2)
                                                                : (fn.x < 0 ? domain::EdgeSide::W1 : domain::EdgeSide::W2);
            pt.band = &part.edges[static_cast<std::size_t>(side)];
        }
        out.push_back(pt);
    }
    return out;
}

core::Result<std::vector<PartTriangle>> profileTriangles(const domain::ProfilePart& part, double chordTolerance) {
    if (auto ok = domain::validateProfilePart(part); !ok) return ok.error();
    const geometry::Polygon2 outer = geometry::tessellate(part.outline.outer, chordTolerance);
    std::vector<geometry::Polygon2> holes;
    for (const auto& c : part.outline.holes) holes.push_back(geometry::tessellate(c, chordTolerance));
    auto tri = geometry::triangulateWithHoles(outer, holes);
    if (!tri.ok()) return tri.error();
    const std::vector<Vec2>& v = tri.value().points;
    // Section point p at the start (w = 0) or end (w = 1) cut surface, in the profile frame.
    const auto at = [&](Vec2 p, int w) {
        return Vec3{w == 0 ? domain::profileStartX(part, p) : domain::profileEndX(part, p), p.x, p.y};
    };
    const auto withNormal = [](Vec3 a, Vec3 b, Vec3 c, bool cap) {
        Vec3 n = geometry::cross(b - a, c - a);
        const double l = geometry::length(n);
        n = l > 1e-12 ? n * (1.0 / l) : Vec3{1, 0, 0};
        return PartTriangle{a, b, c, n, cap, nullptr};
    };
    std::vector<PartTriangle> out;
    // Caps: the section triangles are counter-clockwise in (u, v), i.e. their normal is +X in the
    // profile frame; the end cap keeps that order, the start cap is reversed.
    for (const auto& t : tri.value().triangles) {
        const Vec2 p0 = v[t[0]], p1 = v[t[1]], p2 = v[t[2]];
        out.push_back(withNormal(at(p0, 1), at(p1, 1), at(p2, 1), true));
        out.push_back(withNormal(at(p0, 0), at(p2, 0), at(p1, 0), true));
    }
    // Walls: rings outer (CCW) then holes (CW); outward = right of the traversal in (u, v), which is
    // the orientation (start a, start b, end b) in the profile frame.
    const auto& rs = tri.value().ringStart;
    for (std::size_t r = 0; r + 1 < rs.size(); ++r) {
        const std::size_t s = rs[r], n = rs[r + 1] - rs[r];
        for (std::size_t i = 0; i < n; ++i) {
            const Vec2 a = v[s + i], b = v[s + (i + 1) % n];
            if (geometry::length(b - a) <= 0) continue;
            const Vec3 a0 = at(a, 0), b0 = at(b, 0), b1 = at(b, 1), a1 = at(a, 1);
            out.push_back(withNormal(a0, b0, b1, false));
            out.push_back(withNormal(a0, b1, a1, false));
        }
    }
    return out;
}

} // namespace fos::render::detail
