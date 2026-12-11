// SPDX-License-Identifier: AGPL-3.0-only
// Profile parts (ADR-0010) in the viewport: extruded mesh with mitred ends, scene entries,
// picking past a mitre and snap points. Expected numbers derived by hand.
#include "fos/viewport/profile_mesh.hpp"
#include "fos/viewport/scene.hpp"
#include "fos/viewport/snap.hpp"

#include <gtest/gtest.h>

#include <cmath>

using namespace fos;
using geometry::Vec3;
using namespace fos::viewport;

namespace {

/// 40 x 20 bar, x 0..length, y (section u) 0..40, z (section v) 0..20.
domain::ProfilePart bar(double length, double startAngle = 0, double endAngle = 0) {
    domain::ProfilePart p;
    p.id = domain::PartId("rail/profile");
    p.name = "Rail";
    p.section = domain::ProfileSectionId("prof.bar");
    p.outline = domain::rectangleBarOutline(40, 20).value();
    p.length = length;
    p.startCut.angle = startAngle;
    p.endCut.angle = endAngle;
    return p;
}

/// Signed volume of a closed mesh (divergence theorem).
double signedVolume(const geometry::TriangleMesh& m) {
    double v = 0;
    for (std::size_t t = 0; t + 2 < m.indices.size(); t += 3) {
        const Vec3 a = m.positions[m.indices[t]], b = m.positions[m.indices[t + 1]], c = m.positions[m.indices[t + 2]];
        v += dot(a, cross(b, c)) / 6.0;
    }
    return v;
}

domain::Model railModel(const domain::ProfilePart& p, geometry::Transform placement = {}) {
    domain::Model m;
    domain::ProfileSection s;
    s.id = p.section;
    s.name = "Bar";
    s.outline = p.outline;
    s.color = {200, 200, 205};
    m.profileSections.push_back(s);
    domain::Assembly a;
    a.id = domain::AssemblyId("rail");
    a.placement = placement;
    a.profiles.push_back(p);
    m.assemblies.push_back(a);
    return m;
}

} // namespace

TEST(ProfileMesh, SquareEndsGiveTheFullBar) {
    auto g = makeProfileGeometry(bar(500), 0.2);
    ASSERT_TRUE(g.ok()) << g.error().message;
    EXPECT_TRUE(geometry::isWatertight(g.value().mesh));
    // 800 mm2 x 500 mm.
    EXPECT_NEAR(signedVolume(g.value().mesh), 400000.0, 1e-6);
    double minX = 1e9, maxX = -1e9;
    for (const auto& q : g.value().mesh.positions) minX = std::min(minX, q.x), maxX = std::max(maxX, q.x);
    EXPECT_NEAR(minX, 0, 1e-12);
    EXPECT_NEAR(maxX, 500, 1e-12);
}

TEST(ProfileMesh, MitredEndsLieOnTheCutPlanes) {
    // 45 degree width mitres: the start surface is x = u, the end surface x = 500 - u; volume =
    // area x mean length = 800 x (500 + 420) / 2.
    auto g = makeProfileGeometry(bar(500, 45, 45), 0.2);
    ASSERT_TRUE(g.ok()) << g.error().message;
    const auto& m = g.value().mesh;
    EXPECT_TRUE(geometry::isWatertight(m));
    EXPECT_NEAR(signedVolume(m), 368000.0, 1e-6);
    for (std::size_t i = 0; i < m.positions.size(); ++i) {
        const Vec3 q = m.positions[i];
        EXPECT_TRUE(std::abs(q.x - q.y) < 1e-9 || std::abs(q.x - (500 - q.y)) < 1e-9) << q.x << " " << q.y;
        EXPECT_NEAR(length(m.normals[i]), 1.0, 1e-9);
    }
    // The start cap normal points out of the material: -(1, -1, 0) / sqrt 2.
    bool startCap = false;
    for (std::size_t i = 0; i < m.positions.size(); ++i)
        if (std::abs(m.normals[i].x + std::sqrt(0.5)) < 1e-9 && std::abs(m.normals[i].y - std::sqrt(0.5)) < 1e-9)
            startCap = true;
    EXPECT_TRUE(startCap);
    // Invalid parts are refused.
    EXPECT_FALSE(makeProfileGeometry(bar(60, 45, 45), 0.2).ok());
}

TEST(ProfileScene, ProfilesArePartsOfTheScene) {
    Scene scene;
    scene.setModel(railModel(bar(500, 45, 0), geometry::Transform::translation({0, 0, 700})));
    ASSERT_EQ(scene.parts().size(), 1u);
    const ScenePart& p = scene.parts()[0];
    EXPECT_TRUE(p.profile);
    EXPECT_EQ(p.id, "rail/profile");
    EXPECT_EQ(p.color, (domain::Color{200, 200, 205}));
    EXPECT_NEAR(p.size.x, 500, 1e-12);
    EXPECT_NEAR(p.size.y, 40, 1e-12);
    EXPECT_NEAR(p.size.z, 20, 1e-12);
    const auto b = scene.allBounds();
    EXPECT_NEAR(b.min.z, 700, 1e-9);
    EXPECT_NEAR(b.max.z, 720, 1e-9);
    EXPECT_TRUE(scene.diagnostics().empty());
    const auto buffers = scene.buildBuffers();
    EXPECT_EQ(buffers.vertices.size(), scene.localMesh(0).positions.size());
    EXPECT_EQ(buffers.surface.size(), buffers.vertices.size());
}

TEST(ProfileScene, PickingMissesTheCutAwayMitre) {
    Scene scene;
    scene.setModel(railModel(bar(500, 45, 0)));
    // Start surface x = u: at y = 30 the material starts at x = 30, at y = 5 at x = 5.
    const geometry::Ray3 miss{{10, 30, 100}, {0, 0, -1}};
    const geometry::Ray3 hit{{10, 5, 100}, {0, 0, -1}};
    EXPECT_FALSE(scene.pick(miss).has_value());
    const auto h = scene.pickHit(hit);
    ASSERT_TRUE(h.has_value());
    EXPECT_NEAR(h->point.z, 20, 1e-9);
}

TEST(ProfileScene, SnapPointsAreTheCornersOnTheCuts) {
    Scene scene;
    scene.setModel(railModel(bar(500, 45, 0)));
    const auto pts = partSnapPoints(scene, 0);
    // 4 lengthwise corner edges: 2 ends + 1 midpoint each.
    ASSERT_EQ(pts.size(), 12u);
    bool longPoint = false, shortPoint = false;
    for (const auto& s : pts) {
        if (s.kind != SnapKind::OutlineVertex) continue;
        if (std::abs(s.point.x) < 1e-9 && std::abs(s.point.y) < 1e-9) longPoint = true;          // (0, 0)
        if (std::abs(s.point.x - 40) < 1e-9 && std::abs(s.point.y - 40) < 1e-9) shortPoint = true; // (40, 40)
    }
    EXPECT_TRUE(longPoint);
    EXPECT_TRUE(shortPoint);
}

TEST(ProfileScene, InvalidProfileIsReportedNotDrawn) {
    Scene scene;
    scene.setModel(railModel(bar(60, 45, 45)));
    ASSERT_EQ(scene.parts().size(), 1u);
    EXPECT_FALSE(scene.isVisible(0));
    ASSERT_EQ(scene.diagnostics().size(), 1u);
    EXPECT_EQ(scene.diagnostics()[0].code, "viewport.profile.not_shown");
}
