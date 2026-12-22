// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/render/renderer.hpp"
#include "fos/render/surface_image.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <initializer_list>

using namespace fos;
using namespace fos::render;

namespace {

struct Px {
    std::uint8_t r, g, b;
};

std::shared_ptr<const ImageTexture> picture(int w, int h, std::initializer_list<Px> pixels) {
    RgbImage im{w, h, {}};
    for (const Px p : pixels) im.rgb.insert(im.rgb.end(), {p.r, p.g, p.b});
    return ImageTexture::make(std::move(im));
}

constexpr Px kRed{255, 0, 0}, kBlue{0, 0, 255}, kGreen{0, 255, 0}, kWhite{255, 255, 255}, kBlack{0, 0, 0};

SurfaceImage surface(std::shared_ptr<const ImageTexture> t, float w, float h, bool mirrored = false) {
    return {std::move(t), w, h, mirrored, false};
}

void expectColor(V3 c, float r, float g, float b) {
    EXPECT_NEAR(c.x, r, 1e-4f);
    EXPECT_NEAR(c.y, g, 1e-4f);
    EXPECT_NEAR(c.z, b, 1e-4f);
}

/// A 600 x 400 x 18 mm panel with its corner at the origin and one band on L1.
domain::Model panel(domain::GrainDirection grain, domain::Color bandColor = {255, 0, 0}) {
    domain::Model m;
    domain::Material mat;
    mat.id = domain::MaterialId("mat.a");
    mat.name = "Board";
    mat.color = {200, 100, 50};
    m.materials.push_back(mat);
    domain::EdgeBand band;
    band.id = domain::EdgeBandId("eb");
    band.color = bandColor;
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
    p.grain = grain;
    p.edge(domain::EdgeSide::L1) = band.id;
    a.parts.push_back(p);
    m.assemblies.push_back(a);
    return m;
}

Scene sceneWith(const domain::Model& m, const SurfaceImage& image) {
    SceneOptions o;
    o.defaultFloor = false;
    o.images["mat.a"] = std::make_shared<const SurfaceImage>(image);
    return buildScene(m, o);
}

/// Picture colour at the point the ray hits, as the integrator looks it up.
V3 seen(const Scene& s, V3 origin, V3 dir) {
    const auto hit = s.bvh.intersect(Ray{origin, dir});
    if (!hit) {
        ADD_FAILURE() << "no hit";
        return {};
    }
    const TriangleShading& sh = s.shading[hit->triangle];
    const Appearance& a = s.appearances[sh.appearance];
    if (!a.image) return {-1, -1, -1};
    const V3 p = origin + dir * hit->t;
    return a.image->color(dot(p, sh.uAxis) + sh.uOffset, dot(p, sh.vAxis) + sh.vOffset);
}
V3 fromAbove(const Scene& s, float x, float y) { return seen(s, {x, y, 1000}, {0, 0, -1}); }

} // namespace

TEST(RenderSurfaceImage, RefusesWrongPixelData) {
    EXPECT_EQ(ImageTexture::make({}), nullptr);
    EXPECT_EQ(ImageTexture::make({2, 2, {0, 0, 0}}), nullptr);
}

TEST(RenderSurfaceImage, SrgbIsSampledAsLinearLight) {
    // sRGB 128 is ((128/255 + 0.055) / 1.055)^2.4 = 0.21586 linear.
    const auto t = picture(1, 1, {{128, 0, 255}});
    expectColor(t->sample(0.5f, 0.5f, 1, false), 0.21586f, 0, 1);
}

TEST(RenderSurfaceImage, RepeatBilinearAndMirrored) {
    // 2 x 1 picture, 200 x 100 mm: pixel centres at u = 50 (red) and u = 150 (blue).
    const auto t = picture(2, 1, {kRed, kBlue});
    const SurfaceImage s = surface(t, 200, 100);
    expectColor(s.color(50, 10), 1, 0, 0);
    expectColor(s.color(150, 10), 0, 0, 1);
    expectColor(s.color(100, 10), 0.5f, 0, 0.5f);  // half way between the centres
    expectColor(s.color(250, 10), 1, 0, 0);        // next repeat
    expectColor(s.color(-50, 10), 0, 0, 1);        // previous repeat
    const SurfaceImage m = surface(t, 200, 100, true);
    expectColor(m.color(250, 10), 0, 0, 1); // the second copy is flipped: blue first
    expectColor(m.color(350, 10), 1, 0, 0);
    expectColor(m.color(-50, 10), 1, 0, 0);
    expectColor(m.color(200, 10), 0, 0, 1); // no seam at the joint
}

TEST(RenderSurfaceImage, MipLevelsAverageInLinearLight) {
    const auto t = picture(2, 2, {kBlack, kWhite, kWhite, kBlack});
    EXPECT_EQ(t->levelCount(), 2);
    expectColor(t->mean(), 0.5f, 0.5f, 0.5f);
    expectColor(t->sample(0.5f, 0.5f, 1, false), 0, 0, 0);
    // Level 1 is one pixel: linear 0.5 is stored as sRGB 188 = 0.50289 linear.
    expectColor(t->sample(0.5f, 0.5f, 2, false), 0.50289f, 0.50289f, 0.50289f);
    expectColor(t->sample(0.5f, 0.5f, 100, false), 0.50289f, 0.50289f, 0.50289f);
    // Half way between the levels (log2 sqrt 2 = 0.5).
    expectColor(t->sample(0.5f, 0.5f, std::sqrt(2.0f), false), 0.251445f, 0.251445f, 0.251445f);
}

TEST(RenderSurfaceImage, LongerSideFollowsTheGrainWithoutMirroring) {
    // Landscape 2 x 2 square: left to right is u, the top row is at higher v.
    const SurfaceImage q = surface(picture(2, 2, {kRed, kBlue, kGreen, kWhite}), 200, 200);
    EXPECT_FALSE(q.turned());
    expectColor(q.color(50, 150), 1, 0, 0);  // top left
    expectColor(q.color(150, 150), 0, 0, 1); // top right
    expectColor(q.color(50, 50), 0, 1, 0);   // bottom left
    // Portrait 1 x 2 (red above blue): the vertical side runs along u, its top at higher u.
    SurfaceImage p = surface(picture(1, 2, {kRed, kBlue}), 100, 200);
    EXPECT_TRUE(p.turned());
    expectColor(p.color(50, 10), 0, 0, 1);
    expectColor(p.color(150, 10), 1, 0, 0);
    p.rotated = true; // turned back by the user
    EXPECT_FALSE(p.turned());
    expectColor(p.color(10, 150), 1, 0, 0);
    expectColor(p.color(10, 50), 0, 0, 1);
}

TEST(RenderSurfaceImage, GrainAlongLengthAndAlongWidth) {
    const auto t = picture(2, 1, {kRed, kBlue});
    // Grain along the length: the picture is 600 mm long: red half at x < 300.
    const Scene length = sceneWith(panel(domain::GrainDirection::AlongLength), surface(t, 600, 100));
    expectColor(fromAbove(length, 150, 100), 1, 0, 0);
    expectColor(fromAbove(length, 150, 300), 1, 0, 0);
    expectColor(fromAbove(length, 450, 100), 0, 0, 1);
    // Face B shows the same halves along the grain.
    expectColor(seen(length, {150, 200, -1000}, {0, 0, 1}), 1, 0, 0);
    // Grain along the width: a 400 mm long picture, red half at y < 200, whatever x.
    const Scene width = sceneWith(panel(domain::GrainDirection::AlongWidth), surface(t, 400, 100));
    expectColor(fromAbove(width, 100, 100), 1, 0, 0);
    expectColor(fromAbove(width, 500, 100), 1, 0, 0);
    expectColor(fromAbove(width, 100, 300), 0, 0, 1);
}

TEST(RenderSurfaceImage, OnlyMatchingEdgeBandsShowThePicture) {
    const SurfaceImage green = surface(picture(1, 1, {kGreen}), 100, 100);
    // Band of another colour: plain, no picture.
    const Scene other = sceneWith(panel(domain::GrainDirection::None), green);
    expectColor(seen(other, {300, -1000, 9}, {0, 1, 0}), -1, -1, -1);
    // Band of the material's colour (matching decor): the picture; the raw edge never.
    const Scene same = sceneWith(panel(domain::GrainDirection::None, {200, 100, 50}), green);
    expectColor(seen(same, {300, -1000, 9}, {0, 1, 0}), 0, 1, 0);
    expectColor(seen(same, {300, 1400, 9}, {0, -1, 0}), -1, -1, -1);
}

TEST(RenderSurfaceImage, ChosenBuiltInTextureReplacesThePicture) {
    Appearance a;
    a.image = std::make_shared<const SurfaceImage>(surface(picture(1, 1, {kGreen}), 100, 100));
    AppearanceOverride o;
    o.roughness = 0.2;
    EXPECT_NE(applyOverride(a, o).image, nullptr);
    o.texture = TextureKind::Stone;
    EXPECT_EQ(applyOverride(a, o).image, nullptr);
}

TEST(RenderSurfaceImage, RenderedPanelShowsThePictureColour) {
    const auto scene = std::make_shared<const Scene>(
        sceneWith(panel(domain::GrainDirection::None), surface(picture(1, 1, {{30, 200, 30}}), 500, 500)));
    const auto light = std::make_shared<const Lighting>(makeLighting(LightPreset::Studio, *scene));
    RenderCamera cam;
    cam.eye = {300, 200, 1500};
    cam.target = {300, 200, 18};
    cam.up = {0, 1, 0};
    cam.fovYDeg = 90;
    // 90 degrees over 100 rows: tan(45) * 2 / 100 per pixel.
    EXPECT_NEAR(CameraRays(cam, 100, 100).pixelAngle(), 0.02f, 1e-6f);
    cam.fovYDeg = 10;
    RenderSettings s;
    s.width = 32;
    s.height = 32;
    Renderer r(scene, light, cam, s);
    r.renderPasses(8);
    const Image8 img = r.snapshot({});
    const std::size_t i = (16u * 32u + 16u) * 4u;
    EXPECT_GT(img.rgba[i + 1], 2 * img.rgba[i]);
    EXPECT_GT(img.rgba[i + 1], 2 * img.rgba[i + 2]);
}
