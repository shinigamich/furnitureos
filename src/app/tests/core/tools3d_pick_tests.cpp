// SPDX-License-Identifier: AGPL-3.0-only
// Draw panel plane through the picked point (Tab / Space), edge-face pick tolerance and in-plane
// edge snapping.
#include "fos/app/templates.hpp"
#include "fos/app/tools3d_pick.hpp"
#include "fos/app/tools3d_snap.hpp"
#include "test_support.hpp"

namespace fos::app::test {
namespace {

using geometry::Aabb;
using geometry::Vec2;
using geometry::Vec3;

const std::string kMat = project::defaults::kParticleboard18; // 18 mm particleboard

void expectVec(Vec3 a, Vec3 b) {
    EXPECT_NEAR(a.x, b.x, 1e-9);
    EXPECT_NEAR(a.y, b.y, 1e-9);
    EXPECT_NEAR(a.z, b.z, 1e-9);
}

/// Box of the panel drawn on `plane` from `a` to `b` (not added to the project).
Aabb drawnBox(const project::Project& p, const DrawPlane& plane, Vec3 a, Vec3 b) {
    const auto panel = planRectanglePanel(p, plane, a, b, kMat);
    EXPECT_TRUE(panel.ok()) << panel.error().message;
    if (!panel) return {};
    return {panel.value().plan.minCorner, panel.value().plan.minCorner + panel.value().plan.size};
}

void expectBox(const Aabb& b, Vec3 min, Vec3 max) {
    expectVec(b.min, min);
    expectVec(b.max, max);
}

/// A face of a part box with the given normal (as faceAt() reports it).
PickedFace faceOf(const Aabb& box, Axis axis, bool positive, const std::string& part = "p") {
    PickedFace f;
    f.partId = part;
    f.itemId = part;
    f.partBox = box;
    for (const auto& candidate : partFaces(f))
        if (candidate.axis == axis && candidate.positive == positive) return candidate;
    return f;
}

TEST(Tools3dPick, TabCyclesFloorFrontSide) {
    EXPECT_EQ(nextDrawAxis(Axis::Z), Axis::Y);
    EXPECT_EQ(nextDrawAxis(Axis::Y), Axis::X);
    EXPECT_EQ(nextDrawAxis(Axis::X), Axis::Z);
}

TEST(Tools3dPick, PlaneThroughThePickedPoint) {
    Session s;
    s.newProject();
    // Right side drawn straight on the floor: the floor point (582, 0, 0), Tab twice = side plane
    // X = 582 through it (not through the origin), thickness +X: box x 582..600.
    const DrawPlane side = drawPlaneThrough({582, 0, 0}, Axis::X, nullptr, false);
    EXPECT_EQ(side.axis, Axis::X);
    EXPECT_DOUBLE_EQ(side.offset, 582);
    EXPECT_TRUE(side.growPositive);
    expectBox(drawnBox(s.project(), side, {582, 0, 0}, {582, 560, 720}), {582, 0, 0}, {600, 560, 720});

    // Against the inner face of a left side (box 0..18 x 0..560 x 0..720, face +X at x = 18):
    // the face plane, growing away from the side: a divider x 18..36.
    const Aabb left{{0, 0, 0}, {18, 560, 720}};
    const PickedFace inner = faceOf(left, Axis::X, true);
    const DrawPlane against = drawPlaneThrough({18, 300, 300}, Axis::X, &inner, false);
    EXPECT_DOUBLE_EQ(against.offset, 18);
    EXPECT_TRUE(against.growPositive);
    expectBox(drawnBox(s.project(), against, {18, 0, 0}, {18, 560, 720}), {18, 0, 0}, {36, 560, 720});
    // The outer face -X: grows to -X (x -18..0).
    const PickedFace outer = faceOf(left, Axis::X, false);
    EXPECT_FALSE(drawPlaneThrough({0, 300, 300}, Axis::X, &outer, false).growPositive);

    // Tab on that face (normal X) to the floor plane through its corner (18, 0, 0): the plane
    // Z = 0, thickness up: the bottom 18..582 x 0..560 x 0..18.
    const DrawPlane floor = drawPlaneThrough({18, 0, 0}, Axis::Z, &inner, false);
    EXPECT_EQ(floor.axis, Axis::Z);
    EXPECT_DOUBLE_EQ(floor.offset, 0);
    expectBox(drawnBox(s.project(), floor, {18, 0, 0}, {582, 560, 0}), {18, 0, 0}, {582, 560, 18});
    // The top from the upper corner (18, 0, 720), Space flips the thickness down: z 702..720.
    const DrawPlane top = drawPlaneThrough({18, 0, 720}, Axis::Z, &inner, true);
    EXPECT_DOUBLE_EQ(top.offset, 720);
    EXPECT_FALSE(top.growPositive);
    expectBox(drawnBox(s.project(), top, {18, 0, 720}, {582, 560, 720}), {18, 0, 702}, {582, 560, 720});
    // Flip on a face plane grows into the part.
    EXPECT_FALSE(drawPlaneThrough({18, 300, 300}, Axis::X, &inner, true).growPositive);
}

TEST(Tools3dPick, EdgeFacesOfAPanel) {
    // Horizontal panel 600 x 560 x 18: the four side faces are edges, top / bottom are not.
    const Aabb panel{{0, 0, 0}, {600, 560, 18}};
    int edges = 0;
    for (const auto& f : partFaces(faceOf(panel, Axis::Z, true))) {
        EXPECT_EQ(isEdgeFace(f), f.axis != Axis::Z) << static_cast<int>(f.axis);
        edges += isEdgeFace(f) ? 1 : 0;
    }
    EXPECT_EQ(edges, 4);
    // A cube has no edge faces.
    EXPECT_FALSE(isEdgeFace(faceOf({{0, 0, 0}, {100, 100, 100}}, Axis::X, true)));
}

// Front view at 0.25 px/mm: screen (x, y) = (0.25 X, -0.25 Z), view ray +Y from y = -1000.
std::optional<Vec2> front(Vec3 p) { return Vec2{0.25 * p.x, -0.25 * p.z}; }
geometry::Ray3 frontRay(Vec2 px) { return {{px.x / 0.25, -1000, -px.y / 0.25}, {0, 1, 0}}; }

TEST(Tools3dPick, ScreenDistanceToAProjectedFace) {
    // Front edge face of the panel: 600 x 18 mm -> screen x 0..150, y -4.5..0.
    const PickedFace edge = faceOf({{0, 0, 0}, {600, 560, 18}}, Axis::Y, false);
    EXPECT_DOUBLE_EQ(screenDistanceToFace(edge, {75, -2}, front).value(), 0.0);
    EXPECT_NEAR(screenDistanceToFace(edge, {75, -7.5}, front).value(), 3.0, 1e-9); // 7.5 - 4.5
    EXPECT_NEAR(screenDistanceToFace(edge, {154, 0}, front).value(), 4.0, 1e-9);   // right of x 150
    EXPECT_FALSE(screenDistanceToFace(edge, {0, 0}, [](Vec3) { return std::optional<Vec2>{}; }).has_value());
}

TEST(Tools3dPick, EdgeFaceWithinSixPixelsWins) {
    const Aabb panel{{0, 0, 0}, {600, 560, 18}};
    const PickedFace any = faceOf(panel, Axis::Z, true);
    // 3 px above the 4.5 px high edge (z = 30 mm): the ray misses the panel, the edge is taken;
    // the point is the ray on the plane y = 0 (x 300, z 30) clamped into the face: z 18.
    const Vec2 above{75, -7.5};
    auto pick = pickWithEdgeTolerance(std::nullopt, 0, {any}, frontRay(above), above, front, 6);
    ASSERT_TRUE(pick.has_value());
    EXPECT_EQ(pick->face.axis, Axis::Y);
    EXPECT_FALSE(pick->face.positive);
    expectVec(pick->point, {300, 0, 18});
    // 10 px above (z = 58): out of tolerance, nothing.
    EXPECT_FALSE(pickWithEdgeTolerance(std::nullopt, 0, {any}, frontRay({75, -14.5}), {75, -14.5}, front, 6));
    // Seen from behind (ray -Y from y = +1000): the back edge (+Y) faces the viewer instead.
    const geometry::Ray3 back{{300, 1000, 30}, {0, -1, 0}};
    pick = pickWithEdgeTolerance(std::nullopt, 0, {any}, back, above, front, 6);
    ASSERT_TRUE(pick.has_value());
    EXPECT_TRUE(pick->face.positive);
    EXPECT_DOUBLE_EQ(pick->point.y, 560);
}

TEST(Tools3dPick, EdgeBehindTheSurfaceUnderTheCursorIsNotTaken) {
    const Aabb panel{{0, 0, 0}, {600, 560, 18}};
    const Aabb door{{0, -18, 0}, {600, 0, 716}};
    // The cursor is on the door (direct hit, its front face y = -18, ray parameter 982); the panel
    // edge at y = 0 (parameter 1000) lies behind it.
    const Vec2 at{75, -7.5};
    const FacePick onDoor{faceOf(door, Axis::Y, false, "door"), {300, -18, 30}};
    const auto pick = pickWithEdgeTolerance(onDoor, 982, {onDoor.face, faceOf(panel, Axis::Z, true)}, frontRay(at),
                                            at, front, 6);
    ASSERT_TRUE(pick.has_value());
    EXPECT_EQ(pick->face.partId, "door");
    EXPECT_EQ(pick->face.axis, Axis::Y);
    // A direct hit on an edge face is kept as is.
    const FacePick onEdge{faceOf(panel, Axis::Y, false), {300, 0, 9}};
    EXPECT_EQ(pickWithEdgeTolerance(onEdge, 1000, {onEdge.face}, frontRay(at), at, front, 6)->point.z, 9);
}

TEST(Tools3dPick, SnapLinesUpWithEdgesOfPartsAwayFromThePlane) {
    // Drawing on the side plane X = 582 next to a left side at x 0..18: z 716 lines up with its
    // top z = 720 (4 mm < 10 mm tolerance) although the side is 564 mm away from the plane.
    const std::vector<SnapBox> left{{"s", "s", {{0, 0, 0}, {18, 560, 720}}}};
    const auto s = snapPlanePoint({582, 300, 716}, 0, left, {10, 0});
    EXPECT_EQ(s.type, SnapType::Edge);
    expectVec(s.point, {582, 300, 720});
    // Its corner (0, 560, 720) projected onto the plane: (582, 560, 720), in-plane distance 5.
    const auto c = snapPlanePoint({582, 557, 716}, 0, left, {10, 0});
    EXPECT_EQ(c.type, SnapType::Corner);
    expectVec(c.point, {582, 560, 720});
}

TEST(Tools3dPick, DrawPanelHereStartsAtTheClickedPoint) {
    Session s;
    s.newProject();
    // A left side 0..18 x 0..560 x 0..720 (drawn on the side plane X = 0).
    const auto panel = planRectanglePanel(s.project(), {Axis::X, 0, true}, {0, 0, 0}, {0, 560, 720}, kMat);
    ASSERT_TRUE(panel.ok());
    const auto id = applyRectanglePanel(s, panel.value());
    ASSERT_TRUE(id.ok()) << id.error().message;
    const std::string part = id.value() + "/panel";
    // Right click on its inner face from the right (ray -X through (18, 303, 304)): the face plane
    // X = 18 growing +X, the point rounded to the 10 mm grid in-plane: (18, 300, 300).
    const auto start = drawStartFromRay(*s.resolved(), {{1000, 303, 304}, {-1, 0, 0}}, part, 10);
    ASSERT_TRUE(start.has_value());
    EXPECT_EQ(start->first.axis, Axis::X);
    EXPECT_DOUBLE_EQ(start->first.offset, 18);
    EXPECT_TRUE(start->first.growPositive);
    expectVec(start->second, {18, 300, 300});
    // Empty space: the floor where the ray (0, 1, -1) from (123, -1000, 1000) meets it: (123, 0, 0)
    // -> (120, 0, 0) on the grid, plane Z = 0 growing up.
    const auto floor = drawStartFromRay(*s.resolved(), {{123, -1000, 1000}, {0, 1, -1}}, {}, 10);
    ASSERT_TRUE(floor.has_value());
    EXPECT_EQ(floor->first.axis, Axis::Z);
    expectVec(floor->second, {120, 0, 0});
    // Looking up (no floor), an unknown part, a ray that misses the part: nothing.
    EXPECT_FALSE(drawStartFromRay(*s.resolved(), {{0, 0, 100}, {0, 0, 1}}, {}, 10));
    EXPECT_FALSE(drawStartFromRay(*s.resolved(), {{1000, 303, 304}, {-1, 0, 0}}, "nope/panel", 10));
    EXPECT_FALSE(drawStartFromRay(*s.resolved(), {{1000, 900, 304}, {-1, 0, 0}}, part, 10));
}

} // namespace
} // namespace fos::app::test
