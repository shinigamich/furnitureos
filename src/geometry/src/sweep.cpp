// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/geometry/sweep.hpp"

#include <array>
#include <cmath>
#include <cstdint>

namespace fos::geometry {

SweptBox makeSweptBox(const std::vector<double>& stations, const std::vector<Transform>& frames, double width,
                      double height) {
    SweptBox out;
    const std::size_t n = frames.size();
    if (n < 2 || stations.size() != n || !std::isfinite(width) || !std::isfinite(height) || !(width > 0) ||
        !(height > 0))
        return out;
    // Section corners: 0 = (0, 0), 1 = (W, 0), 2 = (0, H), 3 = (W, H).
    const std::array<Vec3, 4> section{Vec3{0, 0, 0}, Vec3{0, width, 0}, Vec3{0, 0, height}, Vec3{0, width, height}};
    std::vector<std::array<Vec3, 4>> p(n);
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t c = 0; c < 4; ++c) p[i][c] = frames[i].applyPoint(section[c]);

    TriangleMesh& m = out.mesh;
    const auto flat = [&](std::size_t i, std::size_t c) {
        return Vec3{stations[i], section[c].y, section[c].z};
    };
    // One quad: (station, corner) pairs with their world normals and the flat normal.
    struct Corner {
        std::size_t i, c;
        Vec3 normal;
    };
    const auto quad = [&](const std::array<Corner, 4>& q, Vec3 flatNormal) {
        const auto base = static_cast<std::uint32_t>(m.positions.size());
        for (const Corner& k : q) {
            m.positions.push_back(p[k.i][k.c]);
            m.normals.push_back(k.normal);
            out.flatPositions.push_back(flat(k.i, k.c));
            out.flatNormals.push_back(flatNormal);
        }
        for (const std::uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) m.indices.push_back(base + k);
    };
    for (std::size_t i = 0; i + 1 < n; ++i) { // top (z = H): normal +Z of each frame
        const Vec3 a = frames[i].zAxis, b = frames[i + 1].zAxis;
        quad({Corner{i, 2, a}, Corner{i + 1, 2, b}, Corner{i + 1, 3, b}, Corner{i, 3, a}}, {0, 0, 1});
    }
    for (std::size_t i = 0; i + 1 < n; ++i) { // bottom (z = 0): -Z
        const Vec3 a = -frames[i].zAxis, b = -frames[i + 1].zAxis;
        quad({Corner{i, 0, a}, Corner{i, 1, a}, Corner{i + 1, 1, b}, Corner{i + 1, 0, b}}, {0, 0, -1});
    }
    for (std::size_t i = 0; i + 1 < n; ++i) { // side y = 0: -Y (planar)
        const Vec3 a = -frames[i].yAxis;
        quad({Corner{i, 0, a}, Corner{i + 1, 0, a}, Corner{i + 1, 2, a}, Corner{i, 2, a}}, {0, -1, 0});
    }
    for (std::size_t i = 0; i + 1 < n; ++i) { // side y = W: +Y
        const Vec3 a = frames[i].yAxis;
        quad({Corner{i, 1, a}, Corner{i, 3, a}, Corner{i + 1, 3, a}, Corner{i + 1, 1, a}}, {0, 1, 0});
    }
    { // start cap: -X of the first frame
        const Vec3 a = -frames.front().xAxis;
        quad({Corner{0, 0, a}, Corner{0, 2, a}, Corner{0, 3, a}, Corner{0, 1, a}}, {-1, 0, 0});
    }
    { // end cap: +X of the last frame
        const std::size_t l = n - 1;
        const Vec3 a = frames.back().xAxis;
        quad({Corner{l, 0, a}, Corner{l, 1, a}, Corner{l, 3, a}, Corner{l, 2, a}}, {1, 0, 0});
    }

    for (std::size_t c = 0; c < 4; ++c)
        for (std::size_t i = 0; i + 1 < n; ++i) out.edges.push_back({p[i][c], p[i + 1][c]});
    for (const std::size_t i : {std::size_t{0}, n - 1}) {
        out.edges.push_back({p[i][0], p[i][1]});
        out.edges.push_back({p[i][2], p[i][3]});
        out.edges.push_back({p[i][0], p[i][2]});
        out.edges.push_back({p[i][1], p[i][3]});
    }
    return out;
}

} // namespace fos::geometry
