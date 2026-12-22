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

PlanFootprint itemBox(const std::string& id, double x0, double y0, double x1, double y1) {
    PlanFootprint f;
    f.itemId = id;
    f.name = id;
    f.bounds = {{x0, y0}, {x1, y1}};
    f.outlines.push_back(geometry::makeRectPolygon(f.bounds));
    return f;
}

RoomOpening window(const std::string& id, int wall, double offset) {
    return {RoomOpening::Kind::Window, id, wall, offset, 1200, 1200, 900};
}

TEST(RoomEdit, MovingAWallMovesOnlyThatSideOfTheRoom) {
    // East wall 200 mm outwards: wider, the corner at (0, 0) stays.
    auto moved = movedRoomWall(box(), 1, 200);
    ASSERT_TRUE(moved.ok()) << moved.error().message;
    EXPECT_EQ(moved.value().width, 4200);
    EXPECT_EQ(moved.value().depth, 3000);
    EXPECT_EQ(moved.value().origin.x, 0);
    EXPECT_TRUE(moved.value().outline.empty());
    // West wall 300 mm outwards: the origin goes to -300, the east face stays at 4000.
    auto r = box();
    r.openings = {window("south", 0, 1000), window("north", 2, 500), window("west", 3, 200)};
    moved = movedRoomWall(r, 3, 300);
    ASSERT_TRUE(moved.ok()) << moved.error().message;
    EXPECT_EQ(moved.value().origin.x, -300);
    EXPECT_EQ(moved.value().width, 4300);
    // The south wall starts at the moved corner: 1800 mm to the fixed east corner stays, so 1300 from the start.
    EXPECT_NEAR(moved.value().openings[0].offset, 1300, 1e-9);
    // The north wall starts at the fixed east corner; the west wall moved as a whole.
    EXPECT_NEAR(moved.value().openings[1].offset, 500, 1e-9);
    EXPECT_NEAR(moved.value().openings[2].offset, 200, 1e-9);
}

TEST(RoomEdit, MovingAWallIsRefusedWhenAWallGetsTooShortOrAnOpeningNoLongerFits) {
    // 4000 - 3900 = 100 mm is the minimum, 50 mm is not allowed.
    EXPECT_TRUE(movedRoomWall(box(), 1, -3900).ok());
    auto bad = movedRoomWall(box(), 1, -3950);
    ASSERT_FALSE(bad.ok());
    EXPECT_NE(bad.error().message.find("wall 1 would be 50"), std::string::npos) << bad.error().message;
    // Window from 2500 to 3700 on the south wall: a 3700 mm wall holds it, 3600 mm does not.
    auto r = box();
    r.openings = {window("window-1", 0, 2500)};
    EXPECT_TRUE(movedRoomWall(r, 1, -300).ok());
    bad = movedRoomWall(r, 1, -400);
    ASSERT_FALSE(bad.ok());
    EXPECT_NE(bad.error().message.find("window-1"), std::string::npos) << bad.error().message;
    EXPECT_NE(bad.error().message.find("wall 1"), std::string::npos) << bad.error().message;
    EXPECT_FALSE(movedRoomWall(box(), 4, 10).ok());
    // Two walls in one line cannot be moved one without the other.
    auto line = box();
    project::setRoomOutline(line, {{0, 0}, {2000, 0}, {4000, 0}, {4000, 3000}, {0, 3000}});
    bad = movedRoomWall(line, 0, 100);
    ASSERT_FALSE(bad.ok());
    EXPECT_NE(bad.error().message.find("same line"), std::string::npos) << bad.error().message;
}

TEST(RoomEdit, MovingWallsOfPolygonRoomsKeepsNeighbourDirections) {
    RoomSettings l = box();
    project::setRoomOutline(l, {{0, 0}, {4000, 0}, {4000, 1500}, {2000, 1500}, {2000, 3000}, {0, 3000}});
    // The inner wall y = 1500 (wall 3 in the numbering from 1) 200 mm outwards, i.e. towards +y.
    auto moved = movedRoomWall(l, 2, 200);
    ASSERT_TRUE(moved.ok()) << moved.error().message;
    EXPECT_NEAR(moved.value().outline[2].y, 1700, 1e-9);
    EXPECT_NEAR(moved.value().outline[3].y, 1700, 1e-9);
    EXPECT_NEAR(moved.value().outline[3].x, 2000, 1e-9);
    EXPECT_NEAR(project::roomWallLength(moved.value(), 1), 1700, 1e-9);
    EXPECT_NEAR(project::roomWallLength(moved.value(), 3), 1300, 1e-9);
    // Slanted neighbour from (4000, 0) to (3000, 2000): at y = 1000 it is at x = 3500.
    RoomSettings t = box();
    project::setRoomOutline(t, {{0, 0}, {4000, 0}, {3000, 2000}, {0, 2000}});
    moved = movedRoomWall(t, 2, -1000);
    ASSERT_TRUE(moved.ok()) << moved.error().message;
    EXPECT_NEAR(moved.value().outline[2].x, 3500, 1e-9);
    EXPECT_NEAR(moved.value().outline[2].y, 1000, 1e-9);
    EXPECT_NEAR(moved.value().depth, 1000, 1e-9);
    EXPECT_NEAR(moved.value().width, 4000, 1e-9);
}

TEST(RoomEdit, TypedWallLengthKeepsTheLeftAndFrontCorner) {
    // South and north walls are resized by the east wall, east and west walls by the north wall.
    EXPECT_EQ(roomWallResizeNeighbour(box(), 0), 1);
    EXPECT_EQ(roomWallResizeNeighbour(box(), 1), 2);
    EXPECT_EQ(roomWallResizeNeighbour(box(), 2), 1);
    EXPECT_EQ(roomWallResizeNeighbour(box(), 3), 2);
    for (int wall : {0, 2}) {
        const auto r = resizedRoomWall(box(), wall, 3500);
        ASSERT_TRUE(r.ok()) << r.error().message;
        EXPECT_NEAR(r.value().width, 3500, 1e-9);
        EXPECT_EQ(r.value().origin.x, 0);
    }
    for (int wall : {1, 3}) {
        const auto r = resizedRoomWall(box(), wall, 3600);
        ASSERT_TRUE(r.ok()) << r.error().message;
        EXPECT_NEAR(r.value().depth, 3600, 1e-9);
        EXPECT_EQ(r.value().origin.y, 0);
    }
    EXPECT_FALSE(resizedRoomWall(box(), 0, 50).ok());
}

TEST(RoomEdit, DraggedWallSnapsToTheSideOfAnItemThatFacesIt) {
    const std::vector<PlanFootprint> items{itemBox("a", 500, 2000, 1100, 2560)};
    // North wall at y = 3000: the back of the item (y = 2560) is 440 mm inwards.
    auto snap = snapRoomWall(box(), 2, -430, items, 20);
    EXPECT_EQ(snap.itemId, "a");
    EXPECT_NEAR(snap.distance, -440, 1e-9);
    snap = snapRoomWall(box(), 2, -400, items, 20);
    EXPECT_TRUE(snap.itemId.empty());
    EXPECT_EQ(snap.distance, -400);
    // South wall: the front (y = 2000); east wall: the right side (x = 1100, 2900 mm inwards).
    EXPECT_NEAR(snapRoomWall(box(), 0, -1990, items, 20).distance, -2000, 1e-9);
    EXPECT_NEAR(snapRoomWall(box(), 1, -2885, items, 20).distance, -2900, 1e-9);
}

TEST(RoomEdit, ItemsOverlappingWallsUseBoundingBoxes) {
    const std::vector<PlanFootprint> items{itemBox("in", 3500, 500, 4100, 1100), itemBox("flush", 3400, 1500, 4000, 2100),
                                           itemBox("beyond", 4200, 500, 4800, 1100)};
    const auto overlaps = itemsOverlappingWalls(box(), items);
    ASSERT_EQ(overlaps.size(), 1u);
    EXPECT_EQ(overlaps[0].itemId, "in");
    EXPECT_EQ(overlaps[0].wall, 1);
    auto thin = box();
    thin.wallThickness = 0; // the wall is the inner line only
    EXPECT_EQ(itemsOverlappingWalls(thin, items).size(), 1u);
}

TEST(RoomEdit, WallEditsAreOneUndoStepAndRefusalsChangeNothing) {
    WithRoom t;
    ASSERT_TRUE(applyMoveWall(t.s, 1, 250).ok());
    EXPECT_EQ(t.room().width, 4250);
    ASSERT_TRUE(applySetWallLength(t.s, 1, 2800).ok());
    EXPECT_EQ(t.room().depth, 2800);
    const auto before = t.room();
    EXPECT_FALSE(applyMoveWall(t.s, 1, -5000).ok());
    EXPECT_EQ(t.room(), before);
    ASSERT_TRUE(t.s.undo().ok());
    EXPECT_EQ(t.room().depth, 3000);
    EXPECT_EQ(t.room().width, 4250);
    ASSERT_TRUE(t.s.undo().ok());
    EXPECT_EQ(t.room().width, 4000);
}

TEST(RoomEdit, OpeningDistancesAndWidthAreExact) {
    auto r = box();
    r.openings = {window("window-1", 0, 1000)};
    WithRoom t(r);
    // 500 mm from the end corner: 4000 - 1200 - 500 = 2300 from the start.
    ASSERT_TRUE(applySetOpeningDistance(t.s, "window-1", true, 500).ok());
    EXPECT_NEAR(t.room().openings[0].offset, 2300, 1e-9);
    ASSERT_TRUE(applySetOpeningDistance(t.s, "window-1", false, 100).ok());
    EXPECT_NEAR(t.room().openings[0].offset, 100, 1e-9);
    EXPECT_FALSE(applySetOpeningDistance(t.s, "window-1", false, 3000).ok()); // would end at 4200
    EXPECT_FALSE(applySetOpeningDistance(t.s, "window-1", true, -10).ok());
    ASSERT_TRUE(applySetOpeningWidth(t.s, "window-1", 1800).ok());
    EXPECT_EQ(t.room().openings[0].width, 1800);
    EXPECT_EQ(t.room().openings[0].offset, 100);
    EXPECT_FALSE(applySetOpeningWidth(t.s, "window-1", 3950).ok()); // would end at 4050
    EXPECT_EQ(t.room().openings[0].width, 1800);
    EXPECT_FALSE(applySetOpeningWidth(t.s, "none", 100).ok());
}

} // namespace
} // namespace fos::app::test
