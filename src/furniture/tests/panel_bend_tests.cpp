// SPDX-License-Identifier: AGPL-3.0-only
// Bent free panels (ADR-0009): the bend is copied to the part, the box of the bent body starts at
// the panel's (x, y, z), invalid bends are refused.
#include "fos/furniture/panel.hpp"
#include "test_support.hpp"

#include <cmath>

namespace fos::furniture::test {
using ::testing::HasSubstr;

namespace {
constexpr double kHalfPi = 3.14159265358979323846 / 2;

/// Quarter bend, inner radius 300, lead-in 100, lead-out 50 on 18 mm board: developed length
/// 100 + pi/2 * (300 + 9) + 50 (neutral layer).
domain::PartBend quarter() {
    domain::PartBend b;
    b.radius = 300;
    b.angle = 90;
    b.straightBefore = 100;
    return b;
}

PanelDefinition bentPanel(PanelOrientation orientation, domain::PartBend bend) {
    PanelDefinition p = makePanel(domain::PartId("p/panel"), "Radius door", domain::MaterialId("mat.pb18"));
    p.orientation = orientation;
    EXPECT_TRUE(p.parameters.setValue(panel_param::kLength, 100 + kHalfPi * 309 + 50).ok());
    EXPECT_TRUE(p.parameters.setValue(panel_param::kWidth, 700).ok());
    EXPECT_TRUE(p.parameters.setValue(panel_param::kX, 10).ok());
    EXPECT_TRUE(p.parameters.setValue(panel_param::kY, 20).ok());
    EXPECT_TRUE(p.parameters.setValue(panel_param::kZ, 30).ok());
    p.bend = bend;
    return p;
}

void expectVec(geometry::Vec3 a, geometry::Vec3 b) {
    EXPECT_NEAR(a.x, b.x, 1e-9);
    EXPECT_NEAR(a.y, b.y, 1e-9);
    EXPECT_NEAR(a.z, b.z, 1e-9);
}
} // namespace

TEST(BentPanel, PartCarriesTheBendAndTheFlatBlank) {
    auto r = generatePanel(bentPanel(PanelOrientation::Horizontal, quarter()), libs());
    ASSERT_TRUE(r.ok()) << r.error().message;
    const domain::Part& p = r.value().part;
    ASSERT_TRUE(p.bend.has_value());
    EXPECT_EQ(*p.bend, quarter());
    EXPECT_NEAR(p.length, 100 + kHalfPi * 309 + 50, 1e-9); // flat (developed) length
    EXPECT_DOUBLE_EQ(p.width, 700);
    EXPECT_TRUE(domain::isBent(p));
    // Horizontal: the bent body spans x 0..418, z 0..368 in the part frame and starts at (10, 20, 30).
    expectVec(p.bounds().min, {10, 20, 30});
    expectVec(p.bounds().max, {428, 720, 398});
}

TEST(BentPanel, VerticalFrontBendsInPlan) {
    // VerticalFront maps part x -> X, y -> Z, z -> -Y: the bend (part X-Z plane) lies in plan.
    auto r = generatePanel(bentPanel(PanelOrientation::VerticalFront, quarter()), libs());
    ASSERT_TRUE(r.ok()) << r.error().message;
    const domain::Part& p = r.value().part;
    expectVec(p.bounds().min, {10, 20, 30});
    expectVec(p.bounds().max, {10 + 418, 20 + 368, 30 + 700});
    EXPECT_TRUE(p.placement.isRigid());
    // The start of face B (z = 0 at s = 0) is at the panel's front-left: x = 10, y = 20 + 368.
    expectVec(p.placement.applyPoint(domain::bendPoint(p, {0, 0, 0})), {10, 388, 30});
}

TEST(BentPanel, TowardBShiftsThePartFrameUp) {
    domain::PartBend b = quarter();
    b.direction = domain::BendDirection::TowardB;
    auto r = generatePanel(bentPanel(PanelOrientation::Horizontal, b), libs());
    ASSERT_TRUE(r.ok()) << r.error().message;
    const domain::Part& p = r.value().part;
    // Local z spans -350..18: the part frame origin is 350 above the box bottom.
    expectVec(p.placement.origin, {10, 20, 30 + 350});
    expectVec(p.bounds().min, {10, 20, 30});
    expectVec(p.bounds().max, {428, 720, 30 + 368});
}

TEST(BentPanel, FlatPanelPlacementIsUnchanged) {
    PanelDefinition flat = bentPanel(PanelOrientation::VerticalSide, quarter());
    flat.bend.reset();
    auto r = generatePanel(flat, libs());
    ASSERT_TRUE(r.ok());
    expectVec(r.value().part.placement.origin, {10 + 18, 20, 30});
    EXPECT_FALSE(r.value().part.bend.has_value());
}

TEST(BentPanel, InvalidBendsAreRefused) {
    domain::PartBend b = quarter();
    b.angle = 200;
    auto r = generatePanel(bentPanel(PanelOrientation::Horizontal, b), libs());
    ASSERT_FALSE(r.ok());
    EXPECT_THAT(r.error().message, HasSubstr("Panel 'p/panel'"));
    EXPECT_THAT(r.error().message, HasSubstr("bend angle"));

    b = quarter();
    b.straightBefore = 2000; // longer than the panel
    r = generatePanel(bentPanel(PanelOrientation::Horizontal, b), libs());
    ASSERT_FALSE(r.ok());
    EXPECT_THAT(r.error().message, HasSubstr("shorter than"));

    PanelDefinition withContour = bentPanel(PanelOrientation::Horizontal, quarter());
    ContourSpec c;
    c.kind = ContourKind::RoundedCorners;
    withContour.contour = c;
    r = generatePanel(withContour, libs());
    ASSERT_FALSE(r.ok());
    EXPECT_THAT(r.error().message, HasSubstr("cannot also have a contour"));
}

} // namespace fos::furniture::test
