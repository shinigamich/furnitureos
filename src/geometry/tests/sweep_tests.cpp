// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/geometry/sweep.hpp"

#include <gtest/gtest.h>

#include <cmath>

using namespace fos;
using namespace fos::geometry;

namespace {
/// Frame of a quarter ring about the axis through (0, *, 120): section origin on radius 120,
/// the section's +Z pointing to the centre (as a bend whose inner face is z = height).
Transform ringFrame(double phi) {
    Transform t;
    t.xAxis = {std::cos(phi), 0, std::sin(phi)};
    t.yAxis = {0, 1, 0};
    t.zAxis = {-std::sin(phi), 0, std::cos(phi)};
    t.origin = {120 * std::sin(phi), 0, 120 * (1 - std::cos(phi))};
    return t;
}
} // namespace

TEST(SweptBox, StraightSweepIsTheBox) {
    const std::vector<double> st{0, 300, 1000};
    const std::vector<Transform> fr{Transform::translation({0, 0, 0}), Transform::translation({300, 0, 0}),
                                    Transform::translation({1000, 0, 0})};
    const SweptBox s = makeSweptBox(st, fr, 400, 18);
    ASSERT_FALSE(s.mesh.empty());
    // 2 spans x 4 long faces + 2 caps = 10 quads = 40 vertices, 20 triangles.
    EXPECT_EQ(s.mesh.positions.size(), 40u);
    EXPECT_EQ(s.mesh.triangleCount(), 20u);
    EXPECT_TRUE(isWatertight(s.mesh));
    EXPECT_NEAR(volume(s.mesh), 1000.0 * 400 * 18, 1e-6);
    const Aabb b = bounds(s.mesh);
    EXPECT_NEAR(b.max.x, 1000, 1e-12);
    EXPECT_NEAR(b.max.y, 400, 1e-12);
    EXPECT_NEAR(b.max.z, 18, 1e-12);
    ASSERT_EQ(s.flatPositions.size(), s.mesh.positions.size());
    ASSERT_EQ(s.flatNormals.size(), s.mesh.positions.size());
    // Straight sweep: flat = swept everywhere.
    for (std::size_t i = 0; i < s.flatPositions.size(); ++i) {
        EXPECT_NEAR(s.flatPositions[i].x, s.mesh.positions[i].x, 1e-12);
        EXPECT_NEAR(s.flatPositions[i].z, s.mesh.positions[i].z, 1e-12);
    }
    // Edges: 4 long edges x 2 spans + 2 end rectangles x 4.
    EXPECT_EQ(s.edges.size(), 16u);
}

TEST(SweptBox, QuarterRingVolumeAndSmoothNormals) {
    const double q = 3.14159265358979323846 / 4;
    const std::vector<double> st{0, 1, 2}; // stations only label the vertices
    const std::vector<Transform> fr{ringFrame(0), ringFrame(q), ringFrame(2 * q)};
    const SweptBox s = makeSweptBox(st, fr, 50, 20); // radii 100 (z = 20) .. 120 (z = 0)
    ASSERT_FALSE(s.mesh.empty());
    EXPECT_TRUE(isWatertight(s.mesh));
    // Two chords of 45 deg: section area (120^2 - 100^2) * sin(45 deg), times the width 50.
    EXPECT_NEAR(volume(s.mesh), 4400.0 * std::sin(q) * 50, 1e-6);
    // Top face (z = 20, the inner face) normals point to the centre at each station.
    EXPECT_NEAR(s.mesh.normals[1].x, -std::sin(q), 1e-12); // second vertex of the first top quad: station 1
    EXPECT_NEAR(s.mesh.normals[1].z, std::cos(q), 1e-12);
    EXPECT_DOUBLE_EQ(s.flatNormals[1].z, 1);
    EXPECT_DOUBLE_EQ(s.flatPositions[1].x, 1);
    EXPECT_DOUBLE_EQ(s.flatPositions[1].z, 20);
    // End cap normal = tangent at 90 deg = +Z.
    const std::size_t endCap = s.mesh.positions.size() - 4;
    EXPECT_NEAR(s.mesh.normals[endCap].z, 1, 1e-12);
}

TEST(SweptBox, InvalidInputGivesEmpty) {
    const std::vector<Transform> fr{Transform::translation({0, 0, 0}), Transform::translation({1, 0, 0})};
    EXPECT_TRUE(makeSweptBox({0, 1}, fr, 0, 18).mesh.empty());
    EXPECT_TRUE(makeSweptBox({0, 1}, fr, 10, std::nan("")).mesh.empty());
    EXPECT_TRUE(makeSweptBox({0}, {fr[0]}, 10, 10).mesh.empty());
    EXPECT_TRUE(makeSweptBox({0, 1, 2}, fr, 10, 10).mesh.empty());
}
