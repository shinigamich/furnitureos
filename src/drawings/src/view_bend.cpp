// SPDX-License-Identifier: AGPL-3.0-only
#include "view_bend.hpp"

#include "fos/domain/part.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fos::drawings::detail {

namespace {
constexpr double kPointEps = 1e-9;
} // namespace

std::vector<geometry::Edge3> bentPartLines(const domain::Part& part, Vec3 toViewer, double tol) {
    std::vector<geometry::Edge3> out = domain::bentPartMesh(part, tol).edges;
    if (!domain::isBent(part)) return out;
    const domain::PartBend& bend = *part.bend;
    const double L = part.length, W = part.width, T = part.thickness;
    const std::vector<double> st = domain::bendStations(bend, L, T, tol);
    std::vector<double> dn(st.size());
    for (std::size_t i = 0; i < st.size(); ++i) dn[i] = dot(domain::bendSectionFrame(bend, L, T, st[i]).zAxis, toViewer);
    const auto generator = [&](double s) {
        const geometry::Transform f = domain::bendSectionFrame(bend, L, T, s);
        out.push_back({f.applyPoint({0, 0, 0}), f.applyPoint({0, W, 0})});
        out.push_back({f.applyPoint({0, 0, T}), f.applyPoint({0, W, T})});
    };
    for (std::size_t i = 0; i + 1 < st.size(); ++i) {
        if (dn[i] * dn[i + 1] < 0 && std::fabs(dn[i]) > kPointEps && std::fabs(dn[i + 1]) > kPointEps)
            generator(st[i] + (st[i + 1] - st[i]) * dn[i] / (dn[i] - dn[i + 1]));
        else if (i > 0 && std::fabs(dn[i]) <= kPointEps && dn[i - 1] * dn[i + 1] < 0)
            generator(st[i]);
    }
    return out;
}

void appendBentPartLines(const domain::Part& part, const ViewBasis& b, std::vector<HlrEdge>& edges,
                         PartFootprint& fp) {
    fp.partId = part.id.str();
    fp.role = part.role;
    fp.aspect = PanelAspect::Oblique;
    fp.depthNear = -std::numeric_limits<double>::infinity();
    fp.depthFar = std::numeric_limits<double>::infinity();
    // View direction in the part frame (the placement is rigid: transpose of its rotation).
    const geometry::Transform& P = part.placement;
    const Vec3 local{dot(P.xAxis, b.toViewer), dot(P.yAxis, b.toViewer), dot(P.zAxis, b.toViewer)};
    for (const geometry::Edge3& e : bentPartLines(part, local, kBentViewChordTolerance)) {
        const Vec3 w0 = P.applyPoint(e.a), w1 = P.applyPoint(e.b);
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
