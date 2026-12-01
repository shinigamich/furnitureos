// SPDX-License-Identifier: AGPL-3.0-only
// Qt-free navigation math: pivot orbit, animation interpolation, ray/plane, adaptive grid and
// the view cube (expected values computed by hand in the comments).
#include "fos/viewport/camera.hpp"
#include "fos/viewport/grid.hpp"
#include "fos/viewport/view_cube.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace fos;
using geometry::Vec3;
using viewport::Camera;
using viewport::CameraProjection;
using viewport::ViewCubeRegion;

namespace {
void expectVec(Vec3 a, Vec3 b, double eps = 1e-9) {
    EXPECT_NEAR(a.x, b.x, eps);
    EXPECT_NEAR(a.y, b.y, eps);
    EXPECT_NEAR(a.z, b.z, eps);
}
} // namespace

TEST(Navigation, OrbitAboutKeepsThePivotOnItsPixel) {
    for (auto proj : {CameraProjection::Perspective, CameraProjection::Orthographic}) {
        Camera c;
        c.setProjection(proj);
        c.setViewportSize(800, 600);
        c.setTarget({400, 300, 360});
        c.setDistance(2500);
        const Vec3 pivot{120, 20, 700}; // a cabinet corner, off the target
        const auto before = c.projectToPixel(pivot);
        ASSERT_TRUE(before);
        c.orbitAbout(pivot, 37, -21);
        const auto after = c.projectToPixel(pivot);
        ASSERT_TRUE(after);
        EXPECT_NEAR(after->x, before->x, 1e-6);
        EXPECT_NEAR(after->y, before->y, 1e-6);
        EXPECT_NEAR(c.distance(), 2500, 1e-9);
        // Same orientation change as orbit(): yaw -= 37 * 0.4, pitch += -21 * 0.4.
        Camera o;
        o.orbit(37, -21);
        EXPECT_NEAR(c.yaw(), o.yaw(), 1e-9);
        EXPECT_NEAR(c.pitch(), o.pitch(), 1e-9);
    }
}

TEST(Navigation, OrbitAboutTheTargetEqualsOrbit) {
    Camera a, b;
    a.setTarget({10, 20, 30});
    b.setTarget({10, 20, 30});
    a.orbit(15, 40);
    b.orbitAbout({10, 20, 30}, 15, 40);
    expectVec(a.eye(), b.eye(), 1e-9);
}

TEST(Navigation, InterpolationTakesTheShortWayAndZoomsGeometrically) {
    Camera a, b;
    a.setOrientation(170, 0);
    b.setOrientation(-170, 30);
    a.setTarget({0, 0, 0});
    b.setTarget({100, 200, -40});
    a.setDistance(1000);
    b.setDistance(4000);
    // Shorter way from 170 to -170 (= 190) is +20 degrees: the midpoint is 180 (not 0).
    const Camera m = Camera::interpolate(a, b, 0.5);
    EXPECT_NEAR(std::abs(m.yaw()), 180.0, 1e-9);
    EXPECT_NEAR(m.pitch(), 15.0, 1e-9);
    expectVec(m.target(), {50, 100, -20});
    EXPECT_NEAR(m.distance(), 2000.0, 1e-6); // sqrt(1000 * 4000)
    const Camera end = Camera::interpolate(a, b, 7.0); // clamped to 1
    EXPECT_NEAR(end.yaw(), -170.0, 1e-9);
    EXPECT_NEAR(end.distance(), 4000.0, 1e-6);
    const Camera start = Camera::interpolate(a, b, 0.0);
    EXPECT_NEAR(start.yaw(), 170.0, 1e-9);
}

TEST(Navigation, EaseInOut) {
    EXPECT_DOUBLE_EQ(viewport::easeInOut(0), 0);
    EXPECT_DOUBLE_EQ(viewport::easeInOut(0.5), 0.5);
    EXPECT_DOUBLE_EQ(viewport::easeInOut(1), 1);
    EXPECT_DOUBLE_EQ(viewport::easeInOut(0.25), 0.15625); // 3/16 - 2/64
    EXPECT_DOUBLE_EQ(viewport::easeInOut(-3), 0);
}

TEST(Navigation, RayPlaneIntersection) {
    const geometry::Ray3 down{{0, 0, 1000}, {0, 0, -1}};
    const auto p = viewport::intersectRayPlane(down, {5, 5, 0}, {0, 0, 1});
    ASSERT_TRUE(p);
    expectVec(*p, {0, 0, 0});
    // Oblique: (0,0,100) + t(1,0,-1) reaches z = 0 at t = 100 -> (100, 0, 0); normal length irrelevant.
    const auto q = viewport::intersectRayPlane({{0, 0, 100}, {1, 0, -1}}, {0, 0, 0}, {0, 0, 7});
    ASSERT_TRUE(q);
    expectVec(*q, {100, 0, 0}, 1e-9);
    EXPECT_FALSE(viewport::intersectRayPlane({{0, 0, 100}, {1, 0, 0}}, {0, 0, 0}, {0, 0, 1})); // parallel
    EXPECT_FALSE(viewport::intersectRayPlane({{0, 0, 100}, {0, 0, 1}}, {0, 0, 0}, {0, 0, 1})); // behind
    EXPECT_FALSE(viewport::intersectRayPlane(down, {0, 0, 0}, {0, 0, 0}));                     // no normal
}

TEST(Navigation, RayFromScreenCentreAndCornerHitsTheFloorWhereExpected) {
    // Top view, orthographic, target (400, 300, 0), distance 1000, 800 x 600 px:
    // half height = 1000 tan 15 = 267.949 mm over 300 px; the top-left pixel corner (0, 0) is
    // 267.949 * 4/3 = 357.265 mm left and 267.949 mm "up" (= +Y in the top view) of the target.
    Camera c;
    c.setProjection(CameraProjection::Orthographic);
    c.setPreset(Camera::Preset::Top);
    c.setViewportSize(800, 600);
    c.setTarget({400, 300, 0});
    c.setDistance(1000);
    const double hh = 1000 * std::tan(15.0 * std::numbers::pi / 180.0);
    auto floor = [&](double px, double py) {
        auto r = c.rayThroughPixel(px, py);
        r.origin = r.origin - r.direction * 1e5;
        return viewport::intersectRayPlane(r, {0, 0, 0}, {0, 0, 1});
    };
    expectVec(*floor(400, 300), {400, 300, 0}, 1e-6);
    expectVec(*floor(0, 0), {400 - hh * 4.0 / 3.0, 300 + hh, 0}, 1e-6);
    EXPECT_NEAR(c.pixelsPerMm(), 600 / (2 * hh), 1e-12);
}

TEST(Grid, AdaptiveSpacing) {
    using viewport::adaptiveGridSpacing;
    // 0.37321 px/mm (distance 3000, 600 px): 8 px = 21.4 mm -> 100 mm minor, 1 m major.
    EXPECT_EQ(adaptiveGridSpacing(600 / (2 * 3000 * std::tan(15.0 * std::numbers::pi / 180.0))), (viewport::GridSpacing{100, 1000}));
    EXPECT_EQ(adaptiveGridSpacing(1.0), (viewport::GridSpacing{10, 100}));    // 8 mm -> 10
    EXPECT_EQ(adaptiveGridSpacing(8.0), (viewport::GridSpacing{1, 10}));      // exactly 1 mm
    EXPECT_EQ(adaptiveGridSpacing(100.0), (viewport::GridSpacing{1, 10}));    // never below 1 mm
    EXPECT_EQ(adaptiveGridSpacing(1e-5), (viewport::GridSpacing{10000, 100000})); // capped at 10 m
    EXPECT_EQ(adaptiveGridSpacing(0.0), (viewport::GridSpacing{10000, 100000}));
    EXPECT_EQ(adaptiveGridSpacing(NAN), (viewport::GridSpacing{10000, 100000}));
}

TEST(Grid, LinesCoverWholeMajorCells) {
    const viewport::GridSpacing s{100, 1000};
    auto lines = viewport::gridLines({{-1000, -1000, 0}, {1000, 1000, 0}}, s, {0, 0, 0});
    ASSERT_EQ(lines.size(), 42u); // 21 x lines (-1000..1000 step 100) + 21 y lines
    EXPECT_EQ(std::count_if(lines.begin(), lines.end(), [](const auto& l) { return l.major; }), 6); // +-1000, 0 twice
    expectVec(lines.front().a, {-1000, -1000, 0});
    expectVec(lines.front().b, {-1000, 1000, 0});
    // x extent -950..1230 rounds out to -1000..2000: 31 x lines; y -10..10 -> -1000..1000: 21.
    lines = viewport::gridLines({{-950, -10, 0}, {1230, 10, 0}}, s, {0, 0, 0});
    EXPECT_EQ(lines.size(), 52u);
    EXPECT_TRUE(viewport::gridLines({}, s, {0, 0, 0}).empty());
}

TEST(Grid, FineSpacingIsNarrowedAroundTheFocus) {
    // 1 mm minor over 200 m would need 200 001 lines; window = +-floor(400 * 1 / 2 / 10) * 10
    // = +-200 mm around the focus rounded to 10 mm: x 1230 +- 200, y -60 +- 200 (round(-5.5) = -6).
    const auto lines = viewport::gridLines({{-1e5, -1e5, 0}, {1e5, 1e5, 0}}, {1, 10}, {1234, -55, 0}, 400);
    ASSERT_EQ(lines.size(), 802u);
    expectVec(lines.front().a, {1030, -260, 0});
    expectVec(lines[400].a, {1430, -260, 0});
    expectVec(lines[401].a, {1030, -260, 0});
    expectVec(lines.back().b, {1430, 140, 0});
}

TEST(ViewCube, HitRegionsInTheFrontView) {
    const auto front = geometry::frontView();
    EXPECT_EQ(viewport::viewCubeHit(front, 0, 0), (ViewCubeRegion{0, -1, 0}));
    EXPECT_EQ(viewport::viewCubeHit(front, 0.9, 0), (ViewCubeRegion{1, -1, 0}));    // right edge
    EXPECT_EQ(viewport::viewCubeHit(front, 0.9, 0.9), (ViewCubeRegion{1, -1, 1}));  // top-right corner
    EXPECT_EQ(viewport::viewCubeHit(front, -0.2, -0.8), (ViewCubeRegion{0, -1, -1})); // bottom edge
    EXPECT_FALSE(viewport::viewCubeHit(front, 1.5, 0));
}

TEST(ViewCube, IsometricCentreIsTheFrontRightTopCorner) {
    Camera c; // isometric
    EXPECT_EQ(viewport::viewCubeHit(c.basis(), 0, 0), (ViewCubeRegion{1, -1, 1}));
    // Slightly up the picture from the corner, on the top face near its front-right corner:
    EXPECT_EQ(viewport::viewCubeHit(c.basis(), 0, 0.25), (ViewCubeRegion{1, -1, 1}));
    // Far up: the top face centre region / its back edges.
    const auto top = viewport::viewCubeHit(c.basis(), 0, 1.1);
    ASSERT_TRUE(top);
    EXPECT_EQ(top->z, 1);
}

TEST(ViewCube, YawPitchForDirections) {
    auto yp = [](Vec3 d, double current = 0) { return *viewport::yawPitchFor(d, current); };
    EXPECT_NEAR(yp({0, -1, 0}).first, 0, 1e-12);
    EXPECT_NEAR(yp({1, 0, 0}).first, 90, 1e-12);
    EXPECT_NEAR(yp({-1, 0, 0}).first, -90, 1e-12);
    EXPECT_NEAR(std::abs(yp({0, 1, 0}).first), 180, 1e-12);
    EXPECT_NEAR(yp({1, -1, 1}).first, 45, 1e-12);
    EXPECT_NEAR(yp({1, -1, 1}).second, 35.26438968, 1e-8); // asin(1 / sqrt 3)
    // Straight down from above keeps the current yaw rounded to 90 degrees.
    EXPECT_NEAR(yp({0, 0, 1}, 100).first, 90, 1e-12);
    EXPECT_NEAR(yp({0, 0, 1}, 100).second, 90, 1e-12);
    EXPECT_NEAR(yp({0, 0, -1}, -30).first, 0, 1e-12);
    EXPECT_FALSE(viewport::yawPitchFor({0, 0, 0}, 0));
    // Round trip for all 26 cube regions: the camera then looks along -direction.
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y)
            for (int z = -1; z <= 1; ++z) {
                if (!x && !y && !z) continue;
                const Vec3 d{double(x), double(y), double(z)};
                const auto [yaw, pitch] = yp(d);
                Camera c;
                c.setOrientation(yaw, pitch);
                expectVec(c.basis().towardViewer, geometry::normalized(d), 1e-9);
            }
}

TEST(ViewCube, RegionQuadsOnVisibleFaces) {
    const auto front = geometry::frontView();
    auto q = viewport::viewCubeRegionQuads(front, {0, -1, 0});
    ASSERT_EQ(q.size(), 1u);
    double minU = 9, maxU = -9;
    for (const auto& p : q[0]) minU = std::min(minU, p.x), maxU = std::max(maxU, p.x);
    EXPECT_NEAR(minU, -0.65, 1e-12);
    EXPECT_NEAR(maxU, 0.65, 1e-12);
    // Corner (1,-1,1) seen from the front: only its cell on the front face is visible,
    // u in [0.65, 1] (x), v in [0.65, 1] (z).
    q = viewport::viewCubeRegionQuads(front, {1, -1, 1});
    ASSERT_EQ(q.size(), 1u);
    for (const auto& p : q[0]) {
        EXPECT_GE(p.x, 0.65 - 1e-12);
        EXPECT_GE(p.y, 0.65 - 1e-12);
    }
    // The back face is not visible from the front.
    EXPECT_TRUE(viewport::viewCubeRegionQuads(front, {0, 1, 0}).empty());
}
