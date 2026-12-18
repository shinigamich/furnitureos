// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/domain/fixtures.hpp"
#include "fos/geometry/mesh.hpp"
#include "fos/render/scene.hpp"
#include "fos/render/texture.hpp"

#include "../src/part_mesh.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

using namespace fos;
using namespace fos::render;

namespace {

domain::Model singlePanel(domain::MaterialKind kind, std::string name = "Board") {
    domain::Model m;
    domain::Material mat;
    mat.id = domain::MaterialId("mat.a");
    mat.name = std::move(name);
    mat.kind = kind;
    mat.color = {200, 100, 50};
    m.materials.push_back(mat);
    domain::EdgeBand band;
    band.id = domain::EdgeBandId("eb.red");
    band.color = {255, 0, 0};
    m.edgeBands.push_back(band);
    domain::Assembly a;
    a.id = domain::AssemblyId("a");
    domain::Part p;
    p.id = domain::PartId("a/p");
    p.name = "Panel";
    p.length = 600;
    p.width = 400;
    p.thickness = 18;
    p.material = mat.id;
    p.edge(domain::EdgeSide::L1) = band.id;
    a.parts.push_back(p);
    m.assemblies.push_back(a);
    return m;
}

} // namespace

TEST(RenderAppearance, Heuristics) {
    domain::Material m;
    m.kind = domain::MaterialKind::Glass;
    EXPECT_EQ(appearanceFor(m).finish, Finish::Glass);
    m.kind = domain::MaterialKind::Particleboard;
    m.name = "Natural Oak 18";
    EXPECT_EQ(appearanceFor(m).texture, TextureKind::Wood);
    m.name = "White";
    m.texture = "decors/Carrara_Marble.png";
    EXPECT_EQ(appearanceFor(m).texture, TextureKind::Marble);
    m.texture.clear();
    EXPECT_EQ(appearanceFor(m).finish, Finish::Melamine);
    EXPECT_EQ(appearanceFor(m).texture, TextureKind::None);
    m.kind = domain::MaterialKind::Mdf;
    EXPECT_EQ(appearanceFor(m).finish, Finish::Lacquer);
    m.name = "Anthracite matt";
    EXPECT_EQ(appearanceFor(m).finish, Finish::Matte);
    m.name = "Brushed steel";
    EXPECT_EQ(appearanceFor(m).finish, Finish::BrushedMetal);
    // Ukrainian names, any letter case (UTF-8 Cyrillic is lower-cased before matching).
    m.name = "Алюміній анодований";
    EXPECT_EQ(appearanceFor(m).finish, Finish::BrushedMetal);
    m.name = "ДУБ СОНОМА";
    EXPECT_EQ(appearanceFor(m).texture, TextureKind::Wood);
    m.name = "Мармур Каррара";
    EXPECT_EQ(appearanceFor(m).texture, TextureKind::Marble);
    m.name = "Цегла";
    EXPECT_EQ(appearanceFor(m).texture, TextureKind::Brick);
    m.name = "Білий глянець";
    EXPECT_EQ(appearanceFor(m).finish, Finish::Lacquer);
    m.name = "Антрацит матовий";
    EXPECT_EQ(appearanceFor(m).finish, Finish::Matte);
    m.name = "Паркет"; // floor coverings look like wood
    EXPECT_EQ(appearanceFor(m).texture, TextureKind::Wood);
    m.name = "Laminate floor";
    EXPECT_EQ(appearanceFor(m).texture, TextureKind::Wood);
    m.name = "Laminated chipboard white"; // board names are not floor coverings
    EXPECT_EQ(appearanceFor(m).texture, TextureKind::None);
    m.name = "ЛДСП ламінована біла";
    EXPECT_EQ(appearanceFor(m).texture, TextureKind::None);
    m.name = "Пластик білий"; // no wood keyword hidden inside other words
    EXPECT_EQ(appearanceFor(m).texture, TextureKind::None);

    // Overrides: colour is sRGB -> linear (255 -> 1.0, 0 -> 0), roughness clamped.
    AppearanceOverride o;
    o.color = domain::Color{255, 0, 0};
    o.roughness = 3.0;
    o.texture = TextureKind::Stone;
    const Appearance a = applyOverride(appearanceFor(m), o);
    EXPECT_FLOAT_EQ(a.albedo.x, 1.0f);
    EXPECT_FLOAT_EQ(a.albedo.y, 0.0f);
    EXPECT_FLOAT_EQ(a.roughness, 1.0f);
    EXPECT_EQ(a.texture, TextureKind::Stone);
    // Keys round-trip; unknown keys are refused.
    for (const auto t : {TextureKind::None, TextureKind::Wood, TextureKind::Stone, TextureKind::Marble,
                         TextureKind::Concrete, TextureKind::Brick, TextureKind::Tiles})
        EXPECT_EQ(textureFromKey(toKey(t)), t);
    for (const auto f : {Finish::Matte, Finish::Melamine, Finish::Lacquer, Finish::Wood, Finish::Glass,
                         Finish::BrushedMetal, Finish::Metal})
        EXPECT_EQ(finishFromKey(toKey(f)), f);
    EXPECT_FALSE(textureFromKey("plaid"));
}

TEST(RenderTexture, DeterministicPatterns) {
    const V3 base{0.5f, 0.4f, 0.3f};
    // None is the identity.
    const auto none = evalTexture(TextureKind::None, base, 0.3f, 12, 34, 0.1f);
    EXPECT_EQ(none.color, base);
    EXPECT_FLOAT_EQ(none.roughness, 0.3f);
    // Tiles: 600 mm tiles with 3 mm grout; u = 601.5 lies in the grout (600..603): matte grey.
    const auto grout = evalTexture(TextureKind::Tiles, base, 0.3f, 601.5f, 100, 0);
    EXPECT_FLOAT_EQ(grout.roughness, 1.0f);
    const auto tile = evalTexture(TextureKind::Tiles, base, 0.3f, 300, 100, 0);
    EXPECT_FLOAT_EQ(tile.roughness, 0.3f);
    // Brick joints: rows of 65 + 10 mm; v = 70 is in the bed joint.
    EXPECT_FLOAT_EQ(evalTexture(TextureKind::Brick, base, 0.8f, 100, 70, 0).roughness, 1.0f);
    // Same inputs -> same output; wood varies along v (across the grain) and stays near the base.
    for (const auto k : {TextureKind::Wood, TextureKind::Stone, TextureKind::Marble, TextureKind::Concrete}) {
        const auto a = evalTexture(k, base, 0.4f, 123.f, 456.f, 0.3f);
        const auto b = evalTexture(k, base, 0.4f, 123.f, 456.f, 0.3f);
        EXPECT_EQ(a.color, b.color);
        float mn = 9, mx = 0;
        for (int i = 0; i < 400; ++i) {
            const float l = luminance(evalTexture(k, base, 0.4f, -300.0f + 7.0f * static_cast<float>(i), 3.0f * static_cast<float>(i), 0.3f).color);
            mn = std::min(mn, l);
            mx = std::max(mx, l);
        }
        EXPECT_GT(mx - mn, 0.01f) << toKey(k);       // there is a pattern
        EXPECT_LT(mx, 1.0f) << toKey(k); // stays a reflectance (stone has light quartz grains)
    }
    EXPECT_GE(valueNoise(-3.7f, 2.2f), 0.0f);
    EXPECT_LE(valueNoise(-3.7f, 2.2f), 1.0f);
}

TEST(RenderScene, BasicCabinetTrianglesAndBands) {
    const domain::Model model = domain::fixtures::basicCabinet();
    SceneOptions o;
    o.defaultFloor = false;
    const Scene s = buildScene(model, o);
    // 6 box parts x 12 triangles, no floor, no handles in the fixture.
    EXPECT_EQ(s.partCount, 6u);
    EXPECT_EQ(s.bvh.triangleCount(), 72u);
    ASSERT_EQ(s.shading.size(), 72u);
    for (const auto& sh : s.shading) EXPECT_NEAR(length(sh.normal), 1.0f, 1e-5f);
    // Bounds: carcass 800 wide, 563 deep incl. the back, 720 high.
    EXPECT_NEAR(s.furnitureMax.x - s.furnitureMin.x, 800.0f, 1e-3f);
    EXPECT_NEAR(s.furnitureMax.z - s.furnitureMin.z, 720.0f, 1e-3f);
    // With the default floor: one more 12-triangle slab whose top is at z = 0.
    const Scene f = buildScene(model, SceneOptions{});
    EXPECT_EQ(f.bvh.triangleCount(), 84u);
    EXPECT_NEAR(f.bvh.boundsMin().z, -20.0f, 1e-3f);
}

TEST(RenderScene, EdgeBandColourAndGrainMapping) {
    domain::Model m = singlePanel(domain::MaterialKind::Particleboard);
    m.assemblies[0].parts[0].grain = domain::GrainDirection::AlongWidth;
    SceneOptions o;
    o.defaultFloor = false;
    const Scene s = buildScene(m, o);
    ASSERT_EQ(s.shading.size(), 12u);
    // makeBox order: A (0,1), B (2,3), L1 (4,5) banded red, L2 (6,7) raw.
    const Appearance& l1 = s.appearances[s.shading[4].appearance];
    EXPECT_FLOAT_EQ(l1.albedo.x, 1.0f);
    EXPECT_FLOAT_EQ(l1.albedo.y, 0.0f);
    const Appearance& l2 = s.appearances[s.shading[6].appearance];
    EXPECT_EQ(l2.finish, Finish::Matte); // raw particleboard core
    // Grain along the width: u on face A follows the part's local y = world y (identity placement).
    EXPECT_NEAR(s.shading[0].uAxis.y, 1.0f, 1e-6f);
    EXPECT_NEAR(s.shading[0].uAxis.x, 0.0f, 1e-6f);
}

TEST(RenderScene, ContouredPartWithCutoutAndGlass) {
    domain::Model m = singlePanel(domain::MaterialKind::Particleboard);
    domain::Part& p = m.assemblies[0].parts[0];
    p.edges = {};
    domain::PartShape shape;
    shape.outer = geometry::rectangleContour(600, 400);
    shape.cutouts.push_back(geometry::circleContour({300, 200}, 50));
    p.shape = shape;
    SceneOptions o;
    o.defaultFloor = false;
    const Scene s = buildScene(m, o);
    EXPECT_TRUE(s.diagnostics.empty());
    EXPECT_GT(s.bvh.triangleCount(), 12u);
    // A ray straight down through the cut-out centre misses the part; one through the board hits.
    EXPECT_FALSE(s.bvh.intersect({{300, 200, 100}, {0, 0, -1}}));
    const auto h = s.bvh.intersect({{100, 100, 100}, {0, 0, -1}});
    ASSERT_TRUE(h);
    EXPECT_NEAR(h->t, 82.0f, 1e-3f); // top face at z = 18

    // A contour that cannot be triangulated (cut-out outside the outline) falls back to the box.
    p.shape->cutouts[0] = geometry::circleContour({900, 200}, 50);
    const Scene fb = buildScene(m, o);
    ASSERT_EQ(fb.diagnostics.size(), 1u);
    EXPECT_EQ(fb.diagnostics[0].code, "render.shape.fallback_box");
    EXPECT_EQ(fb.bvh.triangleCount(), 12u);

    // Glass material -> glass appearance on every face (edges included).
    const Scene g = buildScene(singlePanel(domain::MaterialKind::Glass), o);
    for (const auto& sh : g.shading) EXPECT_EQ(g.appearances[sh.appearance].finish, Finish::Glass);
}

TEST(RenderScene, RoomSolidsFacingInterior) {
    SceneOptions o;
    // A 100 mm thick wall slab at y in [3000, 3100] behind a room interior y in [0, 3000].
    ExtraSolid wall;
    wall.kind = SolidKind::Wall;
    wall.mesh = geometry::transformed(geometry::makeBox({4000, 100, 2600}),
                                      geometry::Transform::translation({0, 3000, 0}));
    o.roomSolids.push_back(wall);
    o.roomInterior = geometry::Aabb{{0, 0, 0}, {4000, 3000, 2600}};
    const Scene s = buildScene(domain::Model{}, o);
    // The wall's YMin face (triangles 4, 5) faces the interior; YMax (6, 7) faces away.
    EXPECT_TRUE(s.shading[4].flags & kFlagInteriorFacing);
    EXPECT_FALSE(s.shading[6].flags & kFlagInteriorFacing);
    EXPECT_TRUE(s.shading[6].flags & kFlagRoom);
    EXPECT_FALSE(s.hasCeiling);
    // Default floor added (no Floor solid): 12 + 12 triangles.
    EXPECT_EQ(s.bvh.triangleCount(), 24u);
    // Wall mapping: u runs horizontally along the wall, v vertically.
    EXPECT_NEAR(std::abs(s.shading[4].uAxis.x), 1.0f, 1e-6f);
    EXPECT_NEAR(s.shading[4].vAxis.z, 1.0f, 1e-6f);
}

// Bent part (ADR-0009): the swept body, bands on its long edge, texture along the bend.
// Quarter bend toward A: R_i 300, T 18, lead-in 100, 400 wide; arc centre (100, *, 318).
TEST(RenderScene, BentPartIsTheSweptBody) {
    domain::Model m = singlePanel(domain::MaterialKind::Particleboard);
    domain::Part& p = m.assemblies[0].parts[0];
    domain::PartBend b;
    b.radius = 300;
    b.angle = 90;
    b.straightBefore = 100;
    p.bend = b;
    p.length = 150 + 3.14159265358979323846 / 2 * 309; // lead-out 50
    SceneOptions o;
    o.defaultFloor = false;
    const Scene s = buildScene(m, o);
    EXPECT_TRUE(s.diagnostics.empty());
    EXPECT_EQ(s.partCount, 1u);
    EXPECT_GT(s.bvh.triangleCount(), 12u);
    EXPECT_NEAR(s.furnitureMax.x, 418.0f, 1e-3f);
    EXPECT_NEAR(s.furnitureMax.z, 368.0f, 1e-3f);
    // Down through the concave side at x = 300 (inside the bounding box): the ray meets the arc
    // inner face A at z = 318 - sqrt(300^2 - 200^2) = 94.39.
    const auto h = s.bvh.intersect({{300, 200, 500}, {0, 0, -1}});
    ASSERT_TRUE(h);
    // Chords (render chord tolerance 635.4 / 2000 = 0.32 mm) lie inside each circle, so the hit is
    // slightly above the exact face, by up to the tolerance over the face's slope.
    EXPECT_GT(500.0f - h->t, 94.38f);
    EXPECT_LT(500.0f - h->t, 94.39f + 0.5f);
    // Horizontally at z = 300 from x = 1000 toward -X: the lead-out ends at z = 368, so the ray
    // hits the outer face B of the arc at x = 100 + sqrt(318^2 - 18^2) = 417.49.
    const auto side = s.bvh.intersect({{1000, 200, 300}, {-1, 0, 0}});
    ASSERT_TRUE(side);
    EXPECT_LT(1000.0f - side->t, 417.50f);
    EXPECT_GT(1000.0f - side->t, 417.49f - 0.5f);
    // Face A on the lead-out (normal -X): its texture u follows the bent length, i.e. +Z.
    bool found = false;
    for (const TriangleShading& sh : s.shading)
        if (sh.normal.x < -0.999f && sh.uAxis.z > 0.999f) found = true;
    EXPECT_TRUE(found);
}

// A handle on a bent front sits on the bent face (ADR-0009). Door: R_i 300 toward A, lead-in 100,
// lead-out 400 (L = 100 + pi/2 x 309 + 400), holes on face A at u = 700 and 828, v = 300. The
// lead-out face A is the plane x = 100 + 300 = 400 (normal -X), the holes at z = 318 + (u - 585.38),
// so the bar (24..36 mm off the face) spans x 364..376, y 294..306.
TEST(RenderScene, HandleFollowsABentFront) {
    domain::Model m = singlePanel(domain::MaterialKind::Particleboard);
    domain::Assembly& a = m.assemblies[0];
    domain::Part& p = a.parts[0];
    p.width = 600;
    domain::PartBend b;
    b.radius = 300;
    b.angle = 90;
    b.straightBefore = 100;
    p.bend = b;
    const double arcEnd = 100 + 3.14159265358979323846 / 2 * 309;
    p.length = arcEnd + 400;
    domain::HardwareDefinition handle;
    handle.id = domain::HardwareId("hw.handle");
    handle.kind = domain::HardwareKind::Handle;
    m.hardwareCatalog.push_back(handle);
    domain::HardwareInstance inst;
    inst.id = domain::HardwareInstanceId("h1");
    inst.definition = handle.id;
    inst.parts = {p.id};
    a.hardware.push_back(inst);
    for (const double u : {700.0, 828.0}) {
        domain::Operation op;
        op.id = domain::OperationId("h1." + std::to_string(static_cast<int>(u)));
        op.source = "h1";
        op.shape = domain::Hole{domain::Face::A, u, 300, 5, 12, false};
        p.operations.push_back(op);
    }
    SceneOptions o;
    o.defaultFloor = false;
    const Scene s = buildScene(m, o);
    const float zMid = static_cast<float>(318 + (764 - arcEnd));
    const auto hit = s.bvh.intersect({{370, -100, zMid}, {0, 1, 0}});
    ASSERT_TRUE(hit);
    EXPECT_NEAR(hit->t, 394.0f, 1e-2f); // the bar's side y = 294
}

namespace {

/// 40 x 20 bar, 600 mm, start square, end mitred 45 degrees in the width plane (ADR-0010).
domain::ProfilePart mitredBar() {
    domain::ProfilePart p;
    p.id = domain::PartId("bar/profile");
    p.name = "Rail";
    p.section = domain::ProfileSectionId("prof.bar");
    p.outline = domain::rectangleBarOutline(40, 20).value();
    p.length = 600;
    p.endCut.angle = 45;
    return p;
}

/// Signed volume of a closed triangle set (divergence theorem); positive when outward-oriented.
double signedVolume(const std::vector<detail::PartTriangle>& tris) {
    double v = 0;
    for (const auto& t : tris) v += geometry::dot(t.a, geometry::cross(t.b, t.c)) / 6.0;
    return v;
}

} // namespace

TEST(RenderProfile, ExtrudedSectionIsClosedOutwardAndMitred) {
    const domain::ProfilePart bar = mitredBar();
    auto tris = detail::profileTriangles(bar, 0.1);
    ASSERT_TRUE(tris) << tris.error().message;
    // Square bar 40 x 20 x 600 minus the 45 degree mitre triangle (40 x 40 / 2) over 20 mm height.
    EXPECT_NEAR(signedVolume(tris.value()), 40.0 * 20 * 600 - 40.0 * 40 / 2 * 20, 1e-6);
    // Every triangle's stored normal agrees with its winding, and the caps are flagged.
    std::size_t caps = 0;
    for (const auto& t : tris.value()) {
        const geometry::Vec3 n = geometry::cross(t.b - t.a, t.c - t.a);
        EXPECT_GT(geometry::dot(n, t.normal), 0.0);
        if (t.cap) ++caps;
        EXPECT_EQ(t.band, nullptr);
    }
    EXPECT_EQ(caps, 4u); // two triangles per rectangular end
    // The long point (u = 0, angle > 0) is at x = 600, the short point (u = 40) at x = 560.
    double maxXAtU40 = 0, maxXAtU0 = 0;
    for (const auto& t : tris.value())
        for (const geometry::Vec3& q : {t.a, t.b, t.c}) {
            if (std::abs(q.y - 40) < 1e-9) maxXAtU40 = std::max(maxXAtU40, q.x);
            if (std::abs(q.y) < 1e-9) maxXAtU0 = std::max(maxXAtU0, q.x);
        }
    EXPECT_NEAR(maxXAtU0, 600, 1e-9);
    EXPECT_NEAR(maxXAtU40, 560, 1e-9);
}

TEST(RenderProfile, TubeKeepsItsHoleAndInvalidPartsAreRefused) {
    domain::ProfilePart tube = mitredBar();
    tube.outline = domain::rectangularTubeOutline(40, 20, 2).value();
    tube.endCut.angle = 0;
    auto tris = detail::profileTriangles(tube, 0.1);
    ASSERT_TRUE(tris) << tris.error().message;
    EXPECT_NEAR(signedVolume(tris.value()), (40.0 * 20 - 36.0 * 16) * 600, 1e-6);
    tube.length = -1;
    EXPECT_FALSE(detail::profileTriangles(tube, 0.1));
}

TEST(RenderScene, ProfilePartIsDrawnWithItsSectionAppearance) {
    domain::Model m;
    domain::ProfileSection sec;
    sec.id = domain::ProfileSectionId("prof.bar");
    sec.name = "Rail 40x20";
    sec.material = "Aluminium";
    sec.finish = "anodised silver";
    sec.color = {190, 190, 195};
    sec.outline = domain::rectangleBarOutline(40, 20).value();
    m.profileSections.push_back(sec);
    domain::Assembly a;
    a.id = domain::AssemblyId("bar");
    domain::ProfilePart p = mitredBar();
    p.endCut.angle = 0;
    p.placement = geometry::Transform::translation({100, 200, 300});
    a.profiles.push_back(p);
    m.assemblies.push_back(a);
    SceneOptions o;
    o.defaultFloor = false;
    const Scene s = buildScene(m, o);
    EXPECT_TRUE(s.diagnostics.empty());
    EXPECT_EQ(s.partCount, 1u);
    EXPECT_TRUE(s.hasFurniture);
    EXPECT_NEAR(s.furnitureMax.x, 700.0f, 1e-3f);
    EXPECT_NEAR(s.furnitureMax.z, 320.0f, 1e-3f);
    // Straight down onto the bar's top (section v = 20 -> z = 320).
    const auto h = s.bvh.intersect({{400, 220, 1000}, {0, 0, -1}});
    ASSERT_TRUE(h);
    EXPECT_NEAR(1000.0f - h->t, 320.0f, 1e-3f);
    EXPECT_EQ(s.appearances[s.shading[h->triangle].appearance].finish, Finish::BrushedMetal);
}

