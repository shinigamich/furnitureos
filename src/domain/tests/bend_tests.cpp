// SPDX-License-Identifier: AGPL-3.0-only
// Bent panels (ADR-0009): radii, developed lengths, section frames and bounds.
#include "fos/domain/bend.hpp"
#include "fos/domain/part.hpp"

#include <gtest/gtest.h>

#include <cmath>

using namespace fos;
using namespace fos::domain;
using geometry::Vec3;

namespace {
constexpr double kHalfPi = core::kPi / 2;

PartBend quarter(BendDirection dir = BendDirection::TowardA) {
    PartBend b;
    b.radius = 300; // inner
    b.angle = 90;
    b.direction = dir;
    b.straightBefore = 100;
    return b;
}

/// 100 lead-in + quarter arc on the neutral layer (R 309) + 50 lead-out, 600 wide, 18 thick.
Part bentPart(BendDirection dir = BendDirection::TowardA) {
    Part p;
    p.id = PartId("p");
    p.thickness = 18;
    p.width = 600;
    p.bend = quarter(dir);
    p.length = 100 + kHalfPi * 309 + 50;
    return p;
}

void expectVec(Vec3 a, Vec3 b, double eps = 1e-9) {
    EXPECT_NEAR(a.x, b.x, eps);
    EXPECT_NEAR(a.y, b.y, eps);
    EXPECT_NEAR(a.z, b.z, eps);
}
} // namespace

TEST(Bend, RadiiOfTheThreeSurfaces) {
    PartBend b = quarter();
    EXPECT_DOUBLE_EQ(bendInnerRadius(b, 18), 300);
    EXPECT_DOUBLE_EQ(bendSurfaceRadius(b, 18, BendSurface::Neutral), 309);
    EXPECT_DOUBLE_EQ(bendSurfaceRadius(b, 18, BendSurface::Outer), 318);
    b.radiusOn = BendSurface::Outer;
    b.radius = 318;
    EXPECT_DOUBLE_EQ(bendInnerRadius(b, 18), 300);
    b.radiusOn = BendSurface::Neutral;
    b.radius = 309;
    EXPECT_DOUBLE_EQ(bendInnerRadius(b, 18), 300);
}

TEST(Bend, DevelopedArcLengthOnEachLayer) {
    PartBend b = quarter();
    // Neutral layer: angle_rad * (R_inner + T / 2) = pi/2 * 309.
    EXPECT_NEAR(bendArcLength(b, 18), kHalfPi * 309, 1e-9);
    b.developedOn = BendSurface::Inner; // kerfed boards keep e.g. one face's length
    EXPECT_NEAR(bendArcLength(b, 18), kHalfPi * 300, 1e-9);
    b.developedOn = BendSurface::Outer;
    EXPECT_NEAR(bendArcLength(b, 18), kHalfPi * 318, 1e-9);
    EXPECT_NEAR(bendSurfaceArcLength(b, 18, BendSurface::Inner), kHalfPi * 300, 1e-9);
    // 60 degrees on R 500 inner, 16 thick, neutral: pi/3 * 508.
    PartBend c;
    c.radius = 500;
    c.angle = 60;
    EXPECT_NEAR(bendArcLength(c, 16), core::kPi / 3 * 508, 1e-9);
}

TEST(Bend, StraightAfterAndDevelopedLength) {
    const Part p = bentPart();
    EXPECT_NEAR(bendStraightAfter(*p.bend, p.length, 18), 50, 1e-9);
    EXPECT_NEAR(bendDevelopedLength(*p.bend, 18, 50), p.length, 1e-9);
    EXPECT_NEAR(bendDevelopedLength(*p.bend, 18, 0), 100 + kHalfPi * 309, 1e-9);
}

TEST(Bend, CheckBendRejectsBadValues) {
    const Part p = bentPart();
    EXPECT_TRUE(checkBend(*p.bend, p.length, 18).ok());
    PartBend b = *p.bend;
    b.radius = 0;
    EXPECT_FALSE(checkBend(b, p.length, 18).ok());
    b = *p.bend;
    b.radiusOn = BendSurface::Outer;
    b.radius = 18; // outer radius = thickness leaves no inner radius
    const auto r = checkBend(b, 1000, 18);
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.error().message.find("no inner radius"), std::string::npos);
    b = *p.bend;
    b.angle = 0;
    EXPECT_FALSE(checkBend(b, p.length, 18).ok());
    b.angle = 180.5;
    EXPECT_FALSE(checkBend(b, 5000, 18).ok());
    b.angle = 180;
    EXPECT_TRUE(checkBend(b, 5000, 18).ok());
    b = *p.bend;
    b.straightBefore = -1;
    EXPECT_FALSE(checkBend(b, p.length, 18).ok());
    b = *p.bend;
    b.radius = std::nan("");
    EXPECT_FALSE(checkBend(b, p.length, 18).ok());
    // Length shorter than lead-in + arc.
    const auto shortLength = checkBend(*p.bend, 100 + kHalfPi * 309 - 1, 18);
    ASSERT_FALSE(shortLength.ok());
    EXPECT_NE(shortLength.error().message.find("shorter than"), std::string::npos);
    EXPECT_TRUE(checkBend(*p.bend, 100 + kHalfPi * 309, 18).ok()); // no lead-out is fine
    EXPECT_FALSE(checkBend(*p.bend, p.length, 0).ok());
}

TEST(Bend, IsBentOnlyForValidBends) {
    Part p = bentPart();
    EXPECT_TRUE(isBent(p));
    p.length = 50;
    EXPECT_FALSE(isBent(p));
    Part flat;
    flat.length = 100;
    flat.width = 50;
    flat.thickness = 18;
    EXPECT_FALSE(isBent(flat));
}

TEST(Bend, SectionFramesTowardA) {
    const Part p = bentPart();
    const PartBend& b = *p.bend;
    // Lead-in: plain translation.
    const auto f0 = bendSectionFrame(b, p.length, 18, 40);
    expectVec(f0.origin, {40, 0, 0});
    expectVec(f0.xAxis, {1, 0, 0});
    // Arc end (phi = 90 deg): face B layer radius rho = R_i + T = 318 about the centre (100, 318):
    // origin (100 + 318, 0, 318), tangent +Z, face-A normal -X.
    const double arcEnd = 100 + kHalfPi * 309;
    const auto f1 = bendSectionFrame(b, p.length, 18, arcEnd);
    expectVec(f1.origin, {418, 0, 318});
    expectVec(f1.xAxis, {0, 0, 1});
    expectVec(f1.zAxis, {-1, 0, 0});
    EXPECT_TRUE(f1.isRigid());
    // End of the 50 mm lead-out.
    expectVec(bendSectionFrame(b, p.length, 18, p.length).origin, {418, 0, 368});
    // Clamped beyond the ends.
    expectVec(bendSectionFrame(b, p.length, 18, -5).origin, {0, 0, 0});
    // Mid arc (phi = 45 deg): every layer lies on its circle about (100, 318).
    const double mid = 100 + kHalfPi * 309 / 2;
    const Vec3 inner = bendPoint(p, {mid, 300, 18}); // face A is the inner face
    const Vec3 outer = bendPoint(p, {mid, 300, 0});
    EXPECT_NEAR(std::hypot(inner.x - 100, inner.z - 318), 300, 1e-9);
    EXPECT_NEAR(std::hypot(outer.x - 100, outer.z - 318), 318, 1e-9);
    EXPECT_NEAR(inner.y, 300, 1e-12);
    // The neutral layer keeps the developed length: its point at phi = 45 deg.
    const Vec3 neutral = bendPoint(p, {mid, 0, 9});
    expectVec(neutral, {100 + 309 * std::sin(core::kPi / 4), 0, 318 - 309 * std::cos(core::kPi / 4)});
}

TEST(Bend, SectionFramesTowardBMirrorTowardA) {
    const Part p = bentPart(BendDirection::TowardB);
    const PartBend& b = *p.bend;
    // Centre below the panel at (100, -300); face B (z = 0) is the inner face.
    const double arcEnd = 100 + kHalfPi * 309;
    const auto f1 = bendSectionFrame(b, p.length, 18, arcEnd);
    expectVec(f1.origin, {400, 0, -300});
    expectVec(f1.xAxis, {0, 0, -1});
    expectVec(f1.zAxis, {1, 0, 0});
    EXPECT_TRUE(f1.isRigid());
    expectVec(bendPoint(p, {p.length, 0, 18}), {418, 0, -350});
    // Mirror image of TowardA through z = T/2 for every flat point.
    const Part a = bentPart(BendDirection::TowardA);
    for (const double s : {10.0, 150.0, 300.0, arcEnd + 20}) {
        const Vec3 pa = bendPoint(a, {s, 5, 18 - 4});
        const Vec3 pb = bendPoint(p, {s, 5, 4});
        expectVec(pb, {pa.x, pa.y, 18 - pa.z});
    }
}

TEST(Bend, LocalBoundsAreTheBentBody) {
    const Part a = bentPart();
    const auto box = a.localBounds();
    expectVec(box.min, {0, 0, 0});
    expectVec(box.max, {418, 600, 368});
    const Part b = bentPart(BendDirection::TowardB);
    const auto bb = b.localBounds();
    expectVec(bb.min, {0, 0, -350});
    expectVec(bb.max, {418, 600, 18});
    // U bend, 180 degrees, R_i 100, T 20, developed on the outer face, no straights: the x extreme
    // is at phi = 90 deg (outer radius 120), the arc end is 240 above the start.
    Part u;
    u.thickness = 20;
    u.width = 400;
    PartBend ub;
    ub.radius = 100;
    ub.angle = 180;
    ub.developedOn = BendSurface::Outer;
    u.bend = ub;
    u.length = core::kPi * 120;
    const auto ubox = u.localBounds();
    expectVec(ubox.min, {0, 0, 0}, 1e-9);
    expectVec(ubox.max, {120, 400, 240}, 1e-9);
    // Invalid bends fall back to the flat box.
    Part bad = bentPart();
    bad.length = 10;
    expectVec(bad.localBounds().max, {10, 600, 18});
    // A flat part is unchanged.
    Part flat;
    flat.length = 700;
    flat.width = 300;
    flat.thickness = 16;
    expectVec(flat.localBounds().max, {700, 300, 16});
}

TEST(Bend, ArcSegmentsAndStations) {
    PartBend b;
    b.radius = 80; // inner; outer radius 100 with T = 20
    b.angle = 90;
    b.straightBefore = 100;
    // One chord of 45 deg deviates 100 * (1 - cos 22.5 deg) = 7.612 mm from the outer arc.
    EXPECT_EQ(bendArcSegments(b, 20, 7.62), 2);
    EXPECT_EQ(bendArcSegments(b, 20, 7.60), 3);
    EXPECT_EQ(bendArcSegments(b, 20, 1000), 1);
    EXPECT_EQ(bendArcSegments(b, 20, 1e-9), 512);
    const double arc = kHalfPi * 90; // neutral radius 90
    const auto st = bendStations(b, 100 + arc + 50, 20, 7.62);
    ASSERT_EQ(st.size(), 5u);
    EXPECT_DOUBLE_EQ(st[0], 0);
    EXPECT_DOUBLE_EQ(st[1], 100);
    EXPECT_NEAR(st[2], 100 + arc / 2, 1e-9);
    EXPECT_NEAR(st[3], 100 + arc, 1e-9);
    EXPECT_NEAR(st[4], 150 + arc, 1e-9);
    // No straights: start, one inner station, end.
    b.straightBefore = 0;
    const auto st2 = bendStations(b, arc, 20, 7.62);
    ASSERT_EQ(st2.size(), 3u);
    EXPECT_NEAR(st2[2], arc, 1e-12);
}

TEST(Bend, Describe) {
    const Part p = bentPart();
    EXPECT_EQ(describeBend(*p.bend, p.length, 18),
              "bent R 300 inner, 90 deg, face A inside, lead-in 100, lead-out 50, developed on neutral");
}

TEST(Bend, PartMeshIsTheBentBody) {
    const Part p = bentPart();
    const auto m = bentPartMesh(p, 0.1);
    ASSERT_FALSE(m.mesh.empty());
    EXPECT_TRUE(geometry::isWatertight(m.mesh));
    const auto box = geometry::bounds(m.mesh);
    // Chords lie inside the outer arc, the x extreme 418 sits on a station only for even counts:
    // within the 0.1 mm chord tolerance of the exact bounds.
    EXPECT_NEAR(box.max.x, 418, 0.1);
    EXPECT_NEAR(box.max.z, 368, 1e-9);
    EXPECT_NEAR(box.min.z, 0, 1e-9);
    // Volume: flat lead-in and lead-out boxes plus the annular sector between radii 300 and 318,
    // area pi/4 * (318^2 - 300^2), of width 600; chords make it slightly smaller.
    const double exact = (100 + 50) * 600 * 18 + kHalfPi / 2 * (318.0 * 318 - 300.0 * 300) * 600;
    EXPECT_LT(geometry::volume(m.mesh), exact + 1e-6);
    EXPECT_GT(geometry::volume(m.mesh), exact * 0.999);
    Part flat = p;
    flat.bend.reset();
    EXPECT_TRUE(bentPartMesh(flat, 0.1).mesh.empty());
}
