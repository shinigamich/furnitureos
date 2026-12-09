// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/plan_view.hpp"
#include "fos/app/room_edit.hpp"
#include "test_support.hpp"

namespace fos::app::test {
namespace {

using project::RoomOpening;
using project::RoomSettings;

RoomSettings box() {
    RoomSettings r;
    r.width = 4000;
    r.depth = 3000;
    r.height = 2500;
    r.wallThickness = 100;
    return r;
}

struct WithRoom {
    Session s;
    explicit WithRoom(RoomSettings r = box()) {
        s.newProject();
        EXPECT_TRUE(applyRoomSettings(s, r).ok());
    }
    const RoomSettings& room() { return *planRoom(s); }
};

TEST(RoomEdit, WallHitFindsNearestWallAndOffset) {
    const auto r = box();
    // South wall footprint: y -100..0. A point 40 mm into it at x = 1500 -> wall 0, offset 1500.
    auto hit = planWallAt(r, {1500, -60}, 5);
    ASSERT_TRUE(hit.has_value());
    EXPECT_EQ(hit->wall, 0);
    EXPECT_NEAR(hit->offset, 1500, 1e-9);
    EXPECT_NEAR(hit->distance, 0, 1e-9);
    // East wall (wall 1, x 4000..4100): offset along +y.
    hit = planWallAt(r, {4050, 700}, 5);
    ASSERT_TRUE(hit.has_value());
    EXPECT_EQ(hit->wall, 1);
    EXPECT_NEAR(hit->offset, 700, 1e-9);
    // 20 mm in front of the north inner face, outside tolerance 5 -> nothing; with tolerance 25 -> wall 2.
    EXPECT_FALSE(planWallAt(r, {1000, 2980}, 5).has_value());
    hit = planWallAt(r, {1000, 2980}, 25);
    ASSERT_TRUE(hit.has_value());
    EXPECT_EQ(hit->wall, 2);
    EXPECT_NEAR(hit->distance, 20, 1e-9);
    // Hidden walls are not hit.
    auto h = r;
    h.hiddenWalls = {0};
    EXPECT_FALSE(planWallAt(h, {1500, -60}, 5).has_value());
}

TEST(RoomEdit, DefaultOpeningIsCentredClampedAndGetsUniqueId) {
    auto r = box();
    auto w = defaultOpening(r, RoomOpening::Kind::Window, 0, 2000);
    EXPECT_EQ(w.id, "window-1");
    EXPECT_NEAR(w.offset, 1400, 1e-9);  // 2000 - 1200 / 2
    EXPECT_EQ(w.sill, 900);
    r.openings.push_back(w);
    EXPECT_EQ(defaultOpening(r, RoomOpening::Kind::Window, 0, 0).id, "window-2");
    // Near the wall end the opening is moved inside: wall 3 is 3000 long, door 900 wide.
    const auto d = defaultOpening(r, RoomOpening::Kind::Door, 3, 2990);
    EXPECT_EQ(d.id, "door-1");
    EXPECT_NEAR(d.offset, 2100, 1e-9);
    EXPECT_EQ(d.sill, 0);
}

TEST(RoomEdit, AddMoveReplaceRemoveAreOneUndoStepEach) {
    WithRoom t;
    ASSERT_TRUE(applyAddOpening(t.s, defaultOpening(t.room(), RoomOpening::Kind::Window, 0, 1000)).ok());
    ASSERT_EQ(t.room().openings.size(), 1u);
    EXPECT_EQ(t.room().openings[0].offset, 400);  // 1000 - 600
    ASSERT_TRUE(applyAddOpening(t.s, defaultOpening(t.room(), RoomOpening::Kind::Door, 0, 3000)).ok());
    EXPECT_EQ(t.room().openings.size(), 2u);

    // Overlap is refused and nothing changes.
    auto bad = defaultOpening(t.room(), RoomOpening::Kind::Window, 0, 1000);
    EXPECT_FALSE(applyAddOpening(t.s, bad).ok());
    EXPECT_EQ(t.room().openings.size(), 2u);

    // Dragging the window far right stops at the door (door starts at 3000 - 450 = 2550): 2550 - 1200 = 1350.
    ASSERT_TRUE(applyMoveOpening(t.s, "window-1", 3500).ok());
    EXPECT_NEAR(t.room().openings[0].offset, 1350, 1e-9);
    // ... and dragging left stops at the wall start.
    ASSERT_TRUE(applyMoveOpening(t.s, "window-1", -300).ok());
    EXPECT_NEAR(t.room().openings[0].offset, 0, 1e-9);
    EXPECT_FALSE(applyMoveOpening(t.s, "nope", 0).ok());

    auto edited = t.room().openings[0];
    edited.height = 800;
    ASSERT_TRUE(applyReplaceOpening(t.s, edited).ok());
    EXPECT_EQ(t.room().openings[0].height, 800);

    ASSERT_TRUE(applyRemoveOpening(t.s, "door-1").ok());
    EXPECT_EQ(t.room().openings.size(), 1u);
    ASSERT_TRUE(t.s.undo().ok());  // remove
    EXPECT_EQ(t.room().openings.size(), 2u);
    ASSERT_TRUE(t.s.undo().ok());  // replace
    EXPECT_EQ(t.room().openings[0].height, 1200);
}

TEST(RoomEdit, EditsNeedARoom) {
    Session s;
    s.newProject();
    EXPECT_EQ(applySetWallHidden(s, 0, true).error().code, core::ErrorCode::NotFound);
}

TEST(RoomEdit, HideWallsKeepsListSortedAndRejectsMissingWalls) {
    WithRoom t;
    ASSERT_TRUE(applySetWallHidden(t.s, 2, true).ok());
    ASSERT_TRUE(applySetWallHidden(t.s, 0, true).ok());
    EXPECT_EQ(t.room().hiddenWalls, (std::vector<int>{0, 2}));
    ASSERT_TRUE(applySetWallHidden(t.s, 2, false).ok());
    EXPECT_EQ(t.room().hiddenWalls, (std::vector<int>{0}));
    EXPECT_FALSE(applySetWallHidden(t.s, 4, true).ok());
}

TEST(RoomEdit, PolygonOutlineDropsOpeningsWhenWallsChange) {
    WithRoom t;
    ASSERT_TRUE(applyAddOpening(t.s, defaultOpening(t.room(), RoomOpening::Kind::Door, 1, 1000)).ok());
    ASSERT_TRUE(applySetRoomOutline(t.s, {{0, 0}, {4000, 0}, {4000, 1500}, {2000, 1500}, {2000, 3000}, {0, 3000}}).ok());
    EXPECT_EQ(t.room().wallCount(), 6u);
    EXPECT_TRUE(t.room().openings.empty());
    EXPECT_NEAR(t.room().width, 4000, 1e-9);
    // A bow-tie is refused and the room stays.
    EXPECT_FALSE(applySetRoomOutline(t.s, {{0, 0}, {4000, 3000}, {4000, 0}, {0, 3000}}).ok());
    EXPECT_EQ(t.room().wallCount(), 6u);
}

TEST(RoomEdit, PlanShapesSplitWallsAtOpenings) {
    auto r = box();
    r.openings.push_back({RoomOpening::Kind::Window, "w", 0, 1000, 1200, 1000, 900});
    r.openings.push_back({RoomOpening::Kind::Door, "d", 1, 500, 900, 2000, 0});
    const auto shapes = planRoomShapes(r);
    // Wall 0: before + after the window = 2 pieces; wall 1: before + after the door = 2; walls 2, 3: 1 each.
    EXPECT_EQ(shapes.pieces.size(), 6u);
    ASSERT_EQ(shapes.openings.size(), 2u);
    EXPECT_NEAR(shapes.openings[0].start.x, 1000, 1e-9);
    EXPECT_NEAR(shapes.openings[0].end.x, 2200, 1e-9);
    // Door on the east wall swings into the room: inward = -x.
    EXPECT_NEAR(shapes.openings[1].inward.x, -1, 1e-9);
    EXPECT_NEAR(shapes.openings[1].start.y, 500, 1e-9);
    EXPECT_EQ(planOpeningAt(r, {1500, -50}, 2), "w");
    EXPECT_EQ(planOpeningAt(r, {500, -50}, 2), "");
    r.wallThickness = 0;
    EXPECT_TRUE(planRoomShapes(r).pieces.empty());
}

TEST(RoomEdit, SnapsToPolygonWallsAndMeasuresGapsToTheNearestWall) {
    RoomSettings r = box();
    project::setRoomOutline(r, {{0, 0}, {4000, 0}, {4000, 1500}, {2000, 1500}, {2000, 3000}, {0, 3000}});
    ASSERT_TRUE(project::checkRoomSettings(r).ok());
    // Item in the upper arm of the L (x 0..2000, y 1500..3000): its box [100,700] x [2000,2500].
    PlanFootprint f;
    f.itemId = "a";
    f.bounds = {{100, 2000}, {700, 2500}};
    f.outlines.push_back(geometry::makeRectPolygon(f.bounds));
    // Moving +1290 in x puts its right edge at 1990: snaps to the reflex wall at x = 2000 (not the
    // bounding box wall at 4000), i.e. delta 1300.
    auto snap = snapPlanMove({f}, "a", {1290, 0}, 20, r);
    ASSERT_TRUE(snap.guideX.has_value());
    EXPECT_NEAR(*snap.guideX, 2000, 1e-9);
    EXPECT_NEAR(snap.delta.x, 1300, 1e-9);
    // Gaps along x at the item's centre line y = 2250: left wall x = 0 (100 mm), right wall x = 2000 (1300 mm).
    const auto gaps = planGapsX({f}, r);
    ASSERT_EQ(gaps.size(), 2u);
    EXPECT_NEAR(gaps[0].gap(), 100, 1e-9);
    EXPECT_NEAR(gaps[1].gap(), 1300, 1e-9);
}

} // namespace
} // namespace fos::app::test
