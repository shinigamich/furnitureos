// SPDX-License-Identifier: AGPL-3.0-only
// Gap dimensions of a free panel, typed gap moves, cavities and oriented (H / V / F) panels.
#include "fos/app/tools3d_gaps.hpp"
#include "test_support.hpp"

namespace fos::app::test {
namespace {

using geometry::Aabb;
using geometry::Vec3;

const std::string kMat = project::defaults::kParticleboard18; // 18 mm particleboard

void expectVec(Vec3 a, Vec3 b) {
    EXPECT_NEAR(a.x, b.x, 1e-9);
    EXPECT_NEAR(a.y, b.y, 1e-9);
    EXPECT_NEAR(a.z, b.z, 1e-9);
}

void expectBox(const Aabb& b, Vec3 min, Vec3 max) {
    expectVec(b.min, min);
    expectVec(b.max, max);
}

Aabb boxOf(const Session& s, const std::string& id) {
    const auto b = itemBounds(*s.resolved(), id);
    EXPECT_TRUE(b.has_value()) << id;
    return b.value_or(Aabb{});
}

std::string draw(Session& s, DrawPlane plane, Vec3 a, Vec3 b) {
    const auto panel = planRectanglePanel(s.project(), plane, a, b, kMat);
    EXPECT_TRUE(panel.ok()) << panel.error().message;
    if (!panel) return {};
    const auto id = applyRectanglePanel(s, panel.value());
    EXPECT_TRUE(id.ok()) << id.error().message;
    return id.valueOr("");
}

/// A carcass of free 18 mm panels, 600 wide, 400 deep, 700 high, no back (open front and back):
/// sides x [0, 18] / [582, 600]; bottom z [0, 18] and top z [682, 700] between the sides.
struct Carcass {
    Session s;
    std::string left, right, bottom, top;
    Carcass() {
        s.newProject();
        left = draw(s, {Axis::X, 0, true}, {0, 0, 0}, {0, 400, 700});
        right = draw(s, {Axis::X, 582, true}, {582, 0, 0}, {582, 400, 700});
        bottom = draw(s, {Axis::Z, 0, true}, {18, 0, 0}, {582, 400, 0});
        top = draw(s, {Axis::Z, 682, true}, {18, 0, 682}, {582, 400, 682});
    }
};

// --- gap dimensions ---------------------------------------------------------------------------

TEST(Tools3dGaps, ShelfShowsGapsToBottomAndTopOnly) {
    Carcass c;
    // Shelf z [300, 318] touching both sides (gaps 0: no X dimensions).
    const auto shelf = draw(c.s, {Axis::Z, 300, true}, {18, 0, 300}, {582, 400, 300});
    const auto gaps = gapDimensions(*c.s.resolved(), shelf);
    ASSERT_EQ(gaps.size(), 2u);
    // -Z: 300 - 18 = 282 to the bottom; line at the centre of the overlap (x 300, y 200).
    EXPECT_EQ(gaps[0].axis, Axis::Z);
    EXPECT_FALSE(gaps[0].positive);
    EXPECT_DOUBLE_EQ(gaps[0].gap, 282.0);
    EXPECT_EQ(gaps[0].neighbourItemId, c.bottom);
    expectVec(gaps[0].from, {300, 200, 300});
    expectVec(gaps[0].to, {300, 200, 18});
    // +Z: 682 - 318 = 364 to the top.
    EXPECT_TRUE(gaps[1].positive);
    EXPECT_DOUBLE_EQ(gaps[1].gap, 364.0);
    EXPECT_EQ(gaps[1].neighbourItemId, c.top);
    EXPECT_EQ(gapCaption(gaps[1]), QStringLiteral("Gap +Z"));
}

TEST(Tools3dGaps, NarrowPanelGetsSideGapsToTheNearestPart) {
    Carcass c;
    draw(c.s, {Axis::Z, 300, true}, {18, 0, 300}, {582, 400, 300});              // shelf z [300, 318]
    const auto p = draw(c.s, {Axis::Z, 400, true}, {100, 50, 400}, {300, 350, 400}); // x [100, 300], z [400, 418]
    const auto gaps = gapDimensions(*c.s.resolved(), p);
    ASSERT_EQ(gaps.size(), 4u);
    // -X 100 - 18 = 82; +X 582 - 300 = 282; -Z to the SHELF (nearest) 400 - 318 = 82; +Z 682 - 418 = 264.
    EXPECT_EQ(gaps[0].axis, Axis::X);
    EXPECT_DOUBLE_EQ(gaps[0].gap, 82.0);
    EXPECT_DOUBLE_EQ(gaps[1].gap, 282.0);
    EXPECT_EQ(gaps[2].axis, Axis::Z);
    EXPECT_DOUBLE_EQ(gaps[2].gap, 82.0);
    EXPECT_DOUBLE_EQ(gaps[3].gap, 264.0);
    // The -X line runs at the centre of the overlap with the side: y (50 + 350) / 2, z (400 + 418) / 2.
    expectVec(gaps[0].from, {100, 200, 409});
    expectVec(gaps[0].to, {18, 200, 409});
    EXPECT_TRUE(gapDimensions(*c.s.resolved(), "nope").empty());
}

TEST(Tools3dGaps, TypedGapMovesThePanelInOneUndoStep) {
    Carcass c;
    const auto shelf = draw(c.s, {Axis::Z, 300, true}, {18, 0, 300}, {582, 400, 300});
    const auto undoBefore = c.s.document().undoCount();
    auto gaps = gapDimensions(*c.s.resolved(), shelf);
    ASSERT_EQ(gaps.size(), 2u);
    // "320" from the bottom: the shelf moves up by 320 - 282 = 38 -> z [338, 356].
    auto cmd = gapMoveCommand(c.s.project(), *c.s.resolved(), gaps[0], 320);
    ASSERT_TRUE(cmd.ok()) << cmd.error().message;
    ASSERT_TRUE(c.s.execute(cmd.value()).ok());
    EXPECT_EQ(c.s.document().undoCount(), undoBefore + 1);
    expectBox(boxOf(c.s, shelf), {18, 0, 338}, {582, 400, 356});
    gaps = gapDimensions(*c.s.resolved(), shelf);
    ASSERT_EQ(gaps.size(), 2u);
    EXPECT_DOUBLE_EQ(gaps[0].gap, 320.0);
    EXPECT_DOUBLE_EQ(gaps[1].gap, 326.0); // 682 - 356

    // "100" to the top: moves up by 326 - 100 = 226 -> z [564, 582].
    cmd = gapMoveCommand(c.s.project(), *c.s.resolved(), gaps[1], 100);
    ASSERT_TRUE(cmd.ok());
    ASSERT_TRUE(c.s.execute(cmd.value()).ok());
    expectBox(boxOf(c.s, shelf), {18, 0, 564}, {582, 400, 582});
    ASSERT_TRUE(c.s.undo().ok());
    expectBox(boxOf(c.s, shelf), {18, 0, 338}, {582, 400, 356});

    // Largest gap from the bottom: 320 + 326 = 646 (touching the top) is fine, 647 is refused.
    EXPECT_TRUE(gapMoveCommand(c.s.project(), *c.s.resolved(), gaps[0], 646).ok());
    const auto far = gapMoveCommand(c.s.project(), *c.s.resolved(), gaps[0], 647);
    ASSERT_FALSE(far.ok());
    EXPECT_EQ(far.error().code, core::ErrorCode::InvalidArgument);
    EXPECT_NE(far.error().message.find("646.0"), std::string::npos) << far.error().message;
    EXPECT_FALSE(gapMoveCommand(c.s.project(), *c.s.resolved(), gaps[0], -1).ok());
    EXPECT_FALSE(gapMoveCommand(c.s.project(), *c.s.resolved(), gaps[0], std::nan("")).ok());
    // A gap of 0 makes the shelf rest on the bottom: z [18, 36].
    cmd = gapMoveCommand(c.s.project(), *c.s.resolved(), gaps[0], 0);
    ASSERT_TRUE(cmd.ok());
    ASSERT_TRUE(c.s.execute(cmd.value()).ok());
    expectBox(boxOf(c.s, shelf), {18, 0, 18}, {582, 400, 36});
}

// --- cavities and oriented panels ---------------------------------------------------------------

TEST(Tools3dGaps, BasePointCyclesAndNames) {
    EXPECT_EQ(nextPanelBase(PanelBase::Min), PanelBase::Centre);
    EXPECT_EQ(nextPanelBase(PanelBase::Centre), PanelBase::Max);
    EXPECT_EQ(nextPanelBase(PanelBase::Max), PanelBase::Min);
    EXPECT_EQ(panelBaseText(PanelBase::Min, Axis::Z), QStringLiteral("bottom"));
    EXPECT_EQ(panelBaseText(PanelBase::Max, Axis::X), QStringLiteral("right"));
    EXPECT_EQ(panelBaseText(PanelBase::Max, Axis::Y), QStringLiteral("back"));
    EXPECT_EQ(panelBaseText(PanelBase::Centre, Axis::Y), QStringLiteral("centre"));
    EXPECT_EQ(panelThicknessAxis(furniture::PanelOrientation::Horizontal), Axis::Z);
    EXPECT_EQ(panelThicknessAxis(furniture::PanelOrientation::VerticalSide), Axis::X);
    EXPECT_EQ(panelThicknessAxis(furniture::PanelOrientation::VerticalFront), Axis::Y);
}

TEST(Tools3dGaps, CavityIsBoundedByTheNearestPanels) {
    Carcass c;
    draw(c.s, {Axis::Z, 300, true}, {18, 0, 300}, {582, 400, 300}); // shelf z [300, 318]
    const auto boxes = partSnapBoxes(*c.s.resolved());
    // Above the shelf: X between the sides, Z shelf top 318 .. top 682; Y has no panel in front
    // or behind -> the sides' / shelf's depth 0 .. 400 (open-side heuristic).
    const auto cav = cavityAt(boxes, {300, 200, 500});
    ASSERT_TRUE(cav.ok()) << cav.error().message;
    expectBox(cav.value(), {18, 0, 318}, {582, 400, 682});
    // Below the shelf.
    const auto below = cavityAt(boxes, {300, 200, 100});
    ASSERT_TRUE(below.ok());
    expectBox(below.value(), {18, 0, 18}, {582, 400, 300});
    // A point just off the inner face of the left side (x 18 + 0.5) lies in the cavity.
    PickedFace f;
    f.axis = Axis::X;
    f.positive = true;
    f.offset = 18;
    expectVec(pointInFrontOf(f, {18, 200, 500}), {18.5, 200, 500});
    EXPECT_TRUE(cavityAt(boxes, pointInFrontOf(f, {18, 200, 500})).ok());
    // Inside a part; above the carcass (open towards +Z).
    EXPECT_FALSE(cavityAt(boxes, {9, 200, 350}).ok());
    const auto open = cavityAt(boxes, {300, 200, 900});
    ASSERT_FALSE(open.ok());
    EXPECT_NE(open.error().message.find("+Z"), std::string::npos) << open.error().message;
}

TEST(Tools3dGaps, CavityAlongTheViewRay) {
    Carcass c;
    draw(c.s, {Axis::Z, 300, true}, {18, 0, 300}, {582, 400, 300}); // shelf z [300, 318]
    const auto boxes = partSnapBoxes(*c.s.resolved());
    // Looking straight into the open front at z 500 (ray along +Y from y -1000): the union box
    // is entered at y 0; the first 5 mm sample (y 5) lies above the shelf -> that cavity.
    const auto front = cavityAlongRay(boxes, {{300, -1000, 500}, {0, 1, 0}});
    ASSERT_TRUE(front.has_value());
    expectBox(front->cavity, {18, 0, 318}, {582, 400, 682});
    expectVec(front->point, {300, 5, 500});
    // From above through the top panel (z 682 .. 700) at x 300: the first free sample below the
    // top is in the upper cavity (samples above the top are open towards +Z and skipped).
    const auto down = cavityAlongRay(boxes, {{300, 200, 2000}, {0, 0, -2}});
    ASSERT_TRUE(down.has_value());
    expectBox(down->cavity, {18, 0, 318}, {582, 400, 682});
    EXPECT_LT(down->point.z, 682.0);
    // Passing beside the carcass: nothing.
    EXPECT_FALSE(cavityAlongRay(boxes, {{900, -1000, 500}, {0, 1, 0}}).has_value());
    EXPECT_FALSE(cavityAlongRay({}, {{300, -1000, 500}, {0, 1, 0}}).has_value());
}

TEST(Tools3dGaps, OrientedPanelsFillTheCavityAtTheBaseOffset) {
    Carcass c;
    const Aabb cavity{{18, 0, 318}, {582, 400, 682}};
    using O = furniture::PanelOrientation;
    // Horizontal, 100 from the bottom: z [418, 436]; clear width 564 x depth 400.
    auto h = planOrientedPanel(c.s.project(), cavity, O::Horizontal, PanelBase::Min, 100, kMat);
    ASSERT_TRUE(h.ok()) << h.error().message;
    EXPECT_DOUBLE_EQ(h.value().request.length, 564.0);
    EXPECT_DOUBLE_EQ(h.value().request.width, 400.0);
    expectVec(h.value().plan.minCorner, {18, 0, 418});
    // Centre, offset 0: (318 + 682) / 2 - 9 = 491.
    h = planOrientedPanel(c.s.project(), cavity, O::Horizontal, PanelBase::Centre, 0, kMat);
    ASSERT_TRUE(h.ok());
    expectVec(h.value().plan.minCorner, {18, 0, 491});
    // Top, offset 0: 682 - 18 = 664.
    h = planOrientedPanel(c.s.project(), cavity, O::Horizontal, PanelBase::Max, 0, kMat);
    ASSERT_TRUE(h.ok());
    expectVec(h.value().plan.minCorner, {18, 0, 664});
    // 360 from the bottom: 318 + 360 + 18 = 696 > 682 -> refused.
    EXPECT_FALSE(planOrientedPanel(c.s.project(), cavity, O::Horizontal, PanelBase::Min, 360, kMat).ok());
    // Vertical divider centred: x (18 + 582) / 2 - 9 = 291; length = height 364, width = depth 400.
    const auto v = planOrientedPanel(c.s.project(), cavity, O::VerticalSide, PanelBase::Centre, 0, kMat);
    ASSERT_TRUE(v.ok());
    EXPECT_DOUBLE_EQ(v.value().request.length, 364.0);
    EXPECT_DOUBLE_EQ(v.value().request.width, 400.0);
    expectVec(v.value().plan.minCorner, {291, 0, 318});
    // Frontal panel at the back: y 400 - 18 = 382; length = 564 (X), width = 364 (Z).
    const auto f = planOrientedPanel(c.s.project(), cavity, O::VerticalFront, PanelBase::Max, 0, kMat);
    ASSERT_TRUE(f.ok());
    EXPECT_DOUBLE_EQ(f.value().request.length, 564.0);
    EXPECT_DOUBLE_EQ(f.value().request.width, 364.0);
    expectVec(f.value().plan.minCorner, {18, 382, 318});
    EXPECT_EQ(planOrientedPanel(c.s.project(), cavity, O::Horizontal, PanelBase::Min, 0, "mat.nope").error().code,
              core::ErrorCode::NotFound);

    // Committing is one undo step labelled "Add panel {0}"; the panel lands where planned.
    const auto before = c.s.document().undoCount();
    const auto id = applyOrientedPanel(c.s, v.value());
    ASSERT_TRUE(id.ok()) << id.error().message;
    EXPECT_EQ(c.s.document().undoCount(), before + 1);
    EXPECT_EQ(c.s.document().undoLabel()->key, "Add panel {0}");
    expectBox(boxOf(c.s, id.value()), {291, 0, 318}, {309, 400, 682});
    EXPECT_EQ(c.s.selection().itemId, id.value());
}

TEST(Tools3dGaps, OffsetFromCursorRoundsAndClamps) {
    const Aabb cavity{{18, 0, 318}, {582, 400, 682}};
    // Min: 437.4 - 318 = 119.4 -> grid 10 -> 120.
    EXPECT_DOUBLE_EQ(offsetFromCursor(cavity, Axis::Z, PanelBase::Min, 437.4, 18, 10), 120.0);
    // Max: 682 - 700 = -18 -> clamped to 0.
    EXPECT_DOUBLE_EQ(offsetFromCursor(cavity, Axis::Z, PanelBase::Max, 700, 18, 0), 0.0);
    // Centre: 1000 - 500 = 500 -> clamped to (364 - 18) / 2 = 173.
    EXPECT_DOUBLE_EQ(offsetFromCursor(cavity, Axis::Z, PanelBase::Centre, 1000, 18, 0), 173.0);
    // Min beyond the top: at most 364 - 18 = 346.
    EXPECT_DOUBLE_EQ(offsetFromCursor(cavity, Axis::Z, PanelBase::Min, 2000, 18, 1), 346.0);
    // Along X (vertical divider), left base: 100 - 18 = 82.
    EXPECT_DOUBLE_EQ(offsetFromCursor(cavity, Axis::X, PanelBase::Min, 100, 18, 0), 82.0);
}

TEST(Tools3dGaps, TypedThicknessPicksAMaterial) {
    Session s;
    s.newProject();
    EXPECT_EQ(materialForThickness(s.project(), kMat, 18).value(), kMat);
    // Default libraries: particleboard 18, MDF 18, HDF 3 -> 3 mm is the HDF.
    const auto hdf = materialForThickness(s.project(), kMat, 3);
    ASSERT_TRUE(hdf.ok()) << hdf.error().message;
    EXPECT_DOUBLE_EQ(s.project().libraries.findMaterial(domain::MaterialId(hdf.value()))->thickness, 3.0);
    const auto none = materialForThickness(s.project(), kMat, 25);
    ASSERT_FALSE(none.ok());
    EXPECT_EQ(none.error().code, core::ErrorCode::NotFound);
    EXPECT_FALSE(materialForThickness(s.project(), kMat, 0).ok());
}

} // namespace
} // namespace fos::app::test
