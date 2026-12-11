// SPDX-License-Identifier: AGPL-3.0-only
// Bent parts (ADR-0009) in the viewport scene: swept display mesh, bounds, picking through the
// concave side, snapping and surface attributes. Expected numbers derived by hand.
#include "fos/viewport/scene.hpp"
#include "fos/viewport/snap.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>

using namespace fos;
using geometry::Vec3;
using namespace fos::viewport;

namespace {
constexpr double kHalfPi = std::numbers::pi / 2;
constexpr domain::Color kDecor{222, 204, 170};
constexpr domain::Color kBand{40, 90, 160};

/// Quarter bend toward face A: R_i 300, T 18, lead-in 100, lead-out 50, 600 wide, at the origin.
/// The arc centre is (100, *, 318); the bent body's box is [0, 418] x [0, 600] x [0, 368].
domain::Model bentModel() {
    domain::Model m;
    domain::Material mat;
    mat.id = domain::MaterialId("mat.oak");
    mat.thickness = 18;
    mat.hasGrain = true;
    mat.color = kDecor;
    domain::EdgeBand band;
    band.id = domain::EdgeBandId("eb.blue");
    band.color = kBand;
    m.materials = {mat};
    m.edgeBands = {band};
    domain::Assembly a;
    a.id = domain::AssemblyId("a");
    domain::Part p;
    p.id = domain::PartId("a/door");
    p.name = "Radius door";
    p.thickness = 18;
    p.width = 600;
    p.material = mat.id;
    p.grain = domain::GrainDirection::AlongLength;
    p.edge(domain::EdgeSide::L1) = band.id;
    domain::PartBend b;
    b.radius = 300;
    b.angle = 90;
    b.straightBefore = 100;
    p.bend = b;
    p.length = 150 + kHalfPi * 309;
    a.parts = {p};
    m.assemblies = {a};
    return m;
}
} // namespace

TEST(BentScene, MeshAndBoundsAreTheBentBody) {
    Scene s;
    s.setModel(bentModel());
    ASSERT_EQ(s.parts().size(), 1u);
    EXPECT_TRUE(s.parts()[0].bent);
    EXPECT_FALSE(s.parts()[0].contoured);
    EXPECT_NEAR(s.parts()[0].size.x, 150 + kHalfPi * 309, 1e-9); // flat blank stays the size
    EXPECT_TRUE(geometry::isWatertight(s.localMesh(0)));
    const auto box = s.localBounds(0);
    EXPECT_NEAR(box.max.x, 418, 1e-9);
    EXPECT_NEAR(box.max.z, 368, 1e-9);
    EXPECT_NEAR(s.allBounds().max.z, 368, 1e-9);
    EXPECT_TRUE(s.diagnostics().empty());
    // Buffers: one surface entry per vertex, as for every part.
    const auto buf = s.buildBuffers();
    EXPECT_EQ(buf.vertices.size(), s.localMesh(0).positions.size());
    EXPECT_EQ(buf.surface.size(), buf.vertices.size());
}

TEST(BentScene, PickingFollowsTheCurve) {
    Scene s;
    s.setModel(bentModel());
    // Ray along +Y at x = 200, z = 100: inside the bounding box but in the concave void
    // (distance to the arc centre sqrt(100^2 + 218^2) = 239.8 < 300): no hit.
    EXPECT_FALSE(s.pick({{200, -100, 100}, {0, 1, 0}}).has_value());
    // At z = 300 the material spans x 100 + sqrt(300^2 - 18^2) = 399.46 .. 100 + sqrt(318^2 - 18^2) = 417.49.
    const auto hit = s.pickHit({{410, -100, 300}, {0, 1, 0}});
    ASSERT_TRUE(hit.has_value());
    EXPECT_NEAR(hit->t, 100, 1e-9); // enters at the side y = 0
    // From above at x = 50 the flat lead-in is hit on face A (z = 18).
    const auto top = s.pickHit({{50, 300, 1000}, {0, 0, -1}});
    ASSERT_TRUE(top.has_value());
    EXPECT_NEAR(top->point.z, 18, 1e-9);
}

TEST(BentScene, SnapPointsAreTheEndSections) {
    Scene s;
    s.setModel(bentModel());
    const auto pts = partSnapPoints(s, 0);
    ASSERT_EQ(pts.size(), 16u); // 2 ends x (4 corners + 4 edge midpoints)
    // The end of the lead-out: face B at (418, *, 368), face A at (400, *, 368).
    bool endA = false;
    for (const auto& p : pts)
        if (p.kind == SnapKind::Corner && std::abs(p.point.x - 400) < 1e-9 && std::abs(p.point.z - 368) < 1e-9) endA = true;
    EXPECT_TRUE(endA);
}

TEST(BentScene, SurfaceUsesFlatCoordinatesAndBentGrain) {
    Scene s;
    s.setModel(bentModel());
    const auto buf = s.buildBuffers();
    const auto& mesh = s.localMesh(0);
    std::size_t faces = 0, banded = 0;
    for (std::size_t v = 0; v < mesh.positions.size(); ++v) {
        const SurfaceVertex& sv = buf.surface[v];
        const Vec3 n = mesh.normals[v];
        // Vertices of faces A / B stay board faces even where the bent normal is horizontal.
        if (std::abs(n.x) > 0.99 && std::abs(mesh.positions[v].z - 368) < 1e-9 &&
            static_cast<int>(sv.kind) == static_cast<int>(SurfaceKind::BoardFace)) {
            ++faces;
            // Grain along the length follows the bend: vertical (+Z) at the lead-out.
            EXPECT_NEAR(sv.gz, 1.f, 1e-6f);
        }
        if (static_cast<int>(sv.kind) == static_cast<int>(SurfaceKind::BandedEdge)) ++banded;
    }
    EXPECT_EQ(faces, 4u); // the last top and bottom quads end at z = 368: two vertices each
    EXPECT_GT(banded, 0u); // edge L1 (y = 0) is banded along the whole curve
}
