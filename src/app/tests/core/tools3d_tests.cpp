// SPDX-License-Identifier: AGPL-3.0-only
// Interactive 3D tools: snapping math, typed entry, Draw panel, Panel between, push/pull,
// move with axis lock, copy-move, rotate about a pivot, box selection.
#include "fos/app/templates.hpp"
#include "fos/app/tools3d_edit.hpp"
#include "fos/app/tools3d_entry.hpp"
#include "fos/app/tools3d_snap.hpp"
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

/// Draws a panel on an axis plane through the session (one undo step); returns its id.
std::string draw(Session& s, DrawPlane plane, Vec3 a, Vec3 b) {
    const auto panel = planRectanglePanel(s.project(), plane, a, b, kMat);
    EXPECT_TRUE(panel.ok()) << panel.error().message;
    if (!panel) return {};
    const auto id = applyRectanglePanel(s, panel.value());
    EXPECT_TRUE(id.ok()) << id.error().message;
    return id.valueOr("");
}

PickedFace face(const Session& s, const std::string& itemId, Vec3 point) {
    const auto f = faceAt(*s.resolved(), itemId + "/panel", point);
    EXPECT_TRUE(f.has_value());
    return f.value_or(PickedFace{});
}

// --- typed entry --------------------------------------------------------------------------

TEST(Tools3dEntry, ParsesLengthsSizesAndAngles) {
    EXPECT_DOUBLE_EQ(parseTypedLength(QStringLiteral("450")).value(), 450.0);
    EXPECT_DOUBLE_EQ(parseTypedLength(QStringLiteral(" -12,5 mm")).value(), -12.5);
    EXPECT_DOUBLE_EQ(parseTypedLength(QString::fromUtf8("450 мм")).value(), 450.0);
    EXPECT_DOUBLE_EQ(parseTypedSize(QString::fromUtf8("600х400 мм")).value().second, 400.0);
    EXPECT_DOUBLE_EQ(parseTypedLength(QStringLiteral(".5")).value(), 0.5);
    EXPECT_FALSE(parseTypedLength(QStringLiteral("abc")).ok());
    EXPECT_FALSE(parseTypedLength(QStringLiteral("")).ok());
    EXPECT_FALSE(parseTypedLength(QStringLiteral("4-5")).ok());

    const auto size = parseTypedSize(QStringLiteral("600x400"));
    ASSERT_TRUE(size.ok());
    EXPECT_DOUBLE_EQ(size.value().first, 600.0);
    EXPECT_DOUBLE_EQ(size.value().second, 400.0);
    const auto cyr = parseTypedSize(QString::fromUtf8("600 х 400,5")); // Cyrillic х
    ASSERT_TRUE(cyr.ok());
    EXPECT_DOUBLE_EQ(cyr.value().second, 400.5);
    EXPECT_TRUE(parseTypedSize(QStringLiteral("600*400")).ok());
    EXPECT_FALSE(parseTypedSize(QStringLiteral("600x")).ok());
    EXPECT_FALSE(parseTypedSize(QStringLiteral("600")).ok());
    EXPECT_FALSE(parseTypedSize(QStringLiteral("0x400")).ok());
    EXPECT_FALSE(parseTypedSize(QStringLiteral("-600x400")).ok());

    EXPECT_DOUBLE_EQ(parseTypedAngle(QString::fromUtf8("45°")).value(), 45.0);
    EXPECT_DOUBLE_EQ(parseTypedAngle(QStringLiteral("-90")).value(), -90.0);
    EXPECT_FALSE(parseTypedAngle(QStringLiteral("ninety")).ok());
}

TEST(Tools3dEntry, TypedEntryAcceptsOnlyNumberCharacters) {
    TypedEntry e;
    EXPECT_FALSE(e.feed(QLatin1Char('x'), true)); // nothing typed yet: X stays the axis key
    EXPECT_TRUE(e.feed(QLatin1Char('-'), false));
    EXPECT_TRUE(e.feed(QLatin1Char('4'), false));
    EXPECT_FALSE(e.feed(QLatin1Char('-'), false)); // sign only at the start
    EXPECT_TRUE(e.feed(QLatin1Char('5'), false));
    EXPECT_FALSE(e.feed(QLatin1Char('x'), false)); // sizes not allowed in this tool
    EXPECT_FALSE(e.feed(QLatin1Char('q'), true));
    EXPECT_EQ(e.text(), QStringLiteral("-45"));
    EXPECT_TRUE(e.backspace());
    EXPECT_EQ(e.text(), QStringLiteral("-4"));

    TypedEntry s;
    for (QChar c : QStringLiteral("600")) EXPECT_TRUE(s.feed(c, true));
    EXPECT_TRUE(s.feed(QLatin1Char('x'), true));
    EXPECT_FALSE(s.feed(QLatin1Char('x'), true)); // one separator only
    for (QChar c : QStringLiteral("400")) EXPECT_TRUE(s.feed(c, true));
    EXPECT_EQ(s.text(), QStringLiteral("600x400"));
    s.clear();
    EXPECT_TRUE(s.empty());
    EXPECT_FALSE(s.backspace());
}

// --- snapping -----------------------------------------------------------------------------

TEST(Tools3dSnap, MoveSnapsToCornerOfNearbyPart) {
    const Aabb moving{{0, 0, 0}, {100, 100, 18}};
    const std::vector<SnapBox> targets{{"side", "s", {{200, 0, 0}, {218, 300, 700}}}};
    // Moved by (95, 3, 0): x [95, 195], y [3, 103], z [0, 18]; 5 mm from the side.
    // X: max 195 -> side min 200 (+5); Y: min 3 -> 0 (-3); Z: min 0 -> 0 (0). Three axes = corner.
    const auto s = snapMoveDelta(moving, {95, 3, 0}, targets, {10, 10});
    expectVec(s.delta, {100, 0, 0});
    EXPECT_EQ(s.type, SnapType::Corner);
    EXPECT_EQ(s.partId, "side");
    ASSERT_TRUE(s.guides[0].has_value());
    EXPECT_DOUBLE_EQ(*s.guides[0], 200.0);
}

TEST(Tools3dSnap, MoveAxisLockGridAndMidpoint) {
    const Aabb moving{{0, 0, 0}, {100, 100, 18}};
    const std::vector<SnapBox> side{{"side", "s", {{200, 0, 0}, {218, 300, 700}}}};
    // Locked to X: Y component dropped, X snaps (+5) -> one axis = Face.
    const auto lock = snapMoveDelta(moving, {95, 40, 0}, side, {10, 10}, {true, false, false});
    expectVec(lock.delta, {100, 0, 0});
    EXPECT_EQ(lock.type, SnapType::Face);

    // No target in range: min corner (33, 47) rounds to the 10 mm grid (30, 50); Z locked.
    const std::vector<SnapBox> far{{"far", "f", {{5000, 5000, 0}, {5100, 5100, 18}}}};
    const auto grid = snapMoveDelta(moving, {33, 47, 5}, far, {10, 10}, {true, true, false});
    expectVec(grid.delta, {30, 50, 0});
    EXPECT_EQ(grid.type, SnapType::Grid);

    // Centre on centre: moved x [148, 248] (centre 198) under a 400 mm top (centre 200),
    // 2 mm below it: corrections min 148->200 = 52, max 248->200 = -48, centre 198->200 = +2.
    const std::vector<SnapBox> top{{"top", "t", {{0, 0, 20}, {400, 100, 38}}}};
    const auto mid = snapMoveDelta(moving, {148, 0, 0}, top, {10, 10}, {true, false, false});
    expectVec(mid.delta, {150, 0, 0});
    EXPECT_EQ(mid.type, SnapType::Midpoint);

    // Nothing at all: free value.
    const auto none = snapMoveDelta(moving, {33, 0, 0}, far, {10, 0}, {true, false, false});
    expectVec(none.delta, {33, 0, 0});
    EXPECT_EQ(none.type, SnapType::None);
}

TEST(Tools3dSnap, PlanePointCornerMidpointEdgeGrid) {
    const std::vector<SnapBox> t{{"p", "p", {{0, 0, 0}, {600, 400, 18}}}};
    const SnapSettings st{10, 10};
    // Corner (600, 400): in-plane distance sqrt(4^2 + 3^2) = 5.
    auto s = snapPlanePoint({596, 403, 18}, 2, t, st);
    EXPECT_EQ(s.type, SnapType::Corner);
    expectVec(s.point, {600, 400, 18});
    // Edge midpoint (300, 400): distance sqrt(2^2 + 3^2) = 3.6; nearest corner is 300 mm away.
    s = snapPlanePoint({302, 397, 18}, 2, t, st);
    EXPECT_EQ(s.type, SnapType::Midpoint);
    expectVec(s.point, {300, 400, 18});
    // On the 18 mm front edge face (plane Y = 0, in-plane X / Z): aiming at (6, 6) the midpoint
    // (9, 0) of the short edge is nearer (sqrt(9 + 36) = 6.7) than the corner (0, 0)
    // (sqrt(72) = 8.5), but a corner in tolerance always wins.
    const std::vector<SnapBox> side{{"s", "s", {{0, 0, 0}, {18, 560, 720}}}};
    s = snapPlanePoint({6, 0, 6}, 1, side, st);
    EXPECT_EQ(s.type, SnapType::Corner);
    expectVec(s.point, {0, 0, 0});
    // Edge: y 404 aligns with the box max y 400 (4 mm); x 150 is free -> grid 150.
    s = snapPlanePoint({153, 404, 18}, 2, t, st);
    EXPECT_EQ(s.type, SnapType::Edge);
    expectVec(s.point, {150, 400, 18});
    // Far away: grid only, the plane coordinate is kept.
    s = snapPlanePoint({1234, 987, 18.5}, 2, t, st);
    EXPECT_EQ(s.type, SnapType::Grid);
    expectVec(s.point, {1230, 990, 18.5});
}

TEST(Tools3dSnap, PartBoxesSkipTheMovedItems) {
    Session s;
    s.newProject();
    const auto a = draw(s, {Axis::Z, 0, true}, {0, 0, 0}, {600, 400, 0});
    const auto b = draw(s, {Axis::Z, 100, true}, {0, 0, 100}, {600, 400, 100});
    const auto all = partSnapBoxes(*s.resolved());
    ASSERT_EQ(all.size(), 2u);
    EXPECT_EQ(all[0].itemId, a);
    expectBox(all[1].box, {0, 0, 100}, {600, 400, 118});
    const auto others = partSnapBoxes(*s.resolved(), {a});
    ASSERT_EQ(others.size(), 1u);
    EXPECT_EQ(others[0].itemId, b);
}

// --- draw panel -----------------------------------------------------------------------------

TEST(Tools3dPanels, RectangleOnFloorIsOneUndoStep) {
    Session s;
    s.newProject();
    // 600 x 400 on z = 0, thickness 18 upwards.
    const auto id = draw(s, {Axis::Z, 0, true}, {700, 450, 0}, {100, 50, 0});
    EXPECT_EQ(id, "panel1");
    expectBox(boxOf(s, id), {100, 50, 0}, {700, 450, 18});
    EXPECT_EQ(s.document().undoCount(), 1u);
    EXPECT_EQ(s.document().undoLabel()->key, "Draw panel {0}");
    EXPECT_EQ(s.selection().itemId, id);
    const auto* item = s.project().findItem(id);
    ASSERT_NE(item, nullptr);
    EXPECT_EQ(item->panel()->panel.orientation, furniture::PanelOrientation::Horizontal);
}

TEST(Tools3dPanels, RectangleOnFacesGrowsAwayFromThePart) {
    Session s;
    s.newProject();
    const auto base = draw(s, {Axis::Z, 0, true}, {100, 50, 0}, {700, 450, 0});
    // Top face z = 18.
    const auto top = face(s, base, {400, 250, 18});
    EXPECT_EQ(top.axis, Axis::Z);
    EXPECT_TRUE(top.positive);
    EXPECT_DOUBLE_EQ(top.offset, 18.0);
    // Right end face x = 700: a side 400 deep (Y) x 700 high (Z) -> VerticalSide, x [700, 718].
    const auto right = face(s, base, {700, 200, 9});
    EXPECT_EQ(right.axis, Axis::X);
    const auto side = draw(s, drawPlaneOnFace(right), {700, 50, 18}, {700, 450, 718});
    expectBox(boxOf(s, side), {700, 50, 18}, {718, 450, 718});
    EXPECT_EQ(s.project().findItem(side)->panel()->panel.orientation, furniture::PanelOrientation::VerticalSide);
    // Left end face x = 100 (outward -X): grows to x [82, 100].
    const auto left = face(s, base, {100, 200, 9});
    EXPECT_FALSE(left.positive);
    const auto other = draw(s, drawPlaneOnFace(left), {100, 50, 18}, {100, 450, 718});
    expectBox(boxOf(s, other), {82, 50, 18}, {100, 450, 718});
    // Front face y = 50 (outward -Y): VerticalFront, length along X, width along Z, y [32, 50].
    const auto front = face(s, base, {400, 50, 9});
    const auto door = draw(s, drawPlaneOnFace(front), {100, 50, 0}, {700, 50, 300});
    expectBox(boxOf(s, door), {100, 32, 0}, {700, 50, 300});
    EXPECT_EQ(s.document().undoCount(), 4u);
}

TEST(Tools3dPanels, RectangleErrorsAndTypedCorner) {
    Session s;
    s.newProject();
    const DrawPlane floor{Axis::Z, 0, true};
    EXPECT_FALSE(planRectanglePanel(s.project(), floor, {0, 0, 0}, {0.5, 300, 0}, kMat).ok());
    const auto bad = planRectanglePanel(s.project(), floor, {0, 0, 0}, {300, 300, 0}, "mat.nope");
    ASSERT_FALSE(bad.ok());
    EXPECT_EQ(bad.error().code, core::ErrorCode::NotFound);
    // Typed 600x400 while dragging towards -X / +Y from (100, 50).
    expectVec(typedRectangleCorner(floor, {100, 50, 0}, {50, 80, 0}, 600, 400), {-500, 450, 0});
    // Plane X: u = Y, v = Z.
    expectVec(typedRectangleCorner({Axis::X, 700, true}, {700, 0, 0}, {700, 10, -5}, 560, 720), {700, 560, -720});
    // Ray onto a plane.
    const auto p = intersectAxisPlane({{0, -1000, 500}, {0, 1, -1}}, Axis::Z, 0);
    ASSERT_TRUE(p.has_value());
    expectVec(*p, {0, -500, 0});
    EXPECT_FALSE(intersectAxisPlane({{0, 0, 500}, {1, 0, 0}}, Axis::Z, 0).has_value());
    EXPECT_FALSE(intersectAxisPlane({{0, 0, 500}, {0, 0, 1}}, Axis::Z, 0).has_value()); // behind
}

TEST(Tools3dPanels, PanelBetweenTwoFacesFillsTheGap) {
    Session s;
    s.newProject();
    // Two 18 mm sides 400 deep, 700 high, at x [0, 18] and [582, 600].
    const auto left = draw(s, {Axis::X, 0, true}, {0, 0, 0}, {0, 400, 700});
    const auto right = draw(s, {Axis::X, 582, true}, {582, 0, 0}, {582, 400, 700});
    const auto inL = face(s, left, {18, 200, 350});
    const auto inR = face(s, right, {582, 200, 350});
    // Click at z 350: the shelf is centred on it -> thicknessOffset 350 - 9 = 341.
    const auto req = panelBetweenRequest(s.project(), *s.resolved(), inL, inR, {300, 200, 350}, kMat);
    ASSERT_TRUE(req.ok()) << req.error().message;
    EXPECT_EQ(req.value().orientation, furniture::PanelOrientation::Horizontal);
    EXPECT_DOUBLE_EQ(req.value().thicknessOffset, 341.0);
    const auto id = applyAddPanel(s, req.value());
    ASSERT_TRUE(id.ok()) << id.error().message;
    // Clear width 582 - 18 = 564 along X, full depth 400.
    expectBox(boxOf(s, id.value()), {18, 0, 341}, {582, 400, 359});

    // Click near the top: clamped so the shelf stays inside (offset 700 - 18 = 682).
    const auto top = panelBetweenRequest(s.project(), *s.resolved(), inL, inR, {300, 200, 699}, kMat);
    ASSERT_TRUE(top.ok());
    EXPECT_DOUBLE_EQ(top.value().thicknessOffset, 682.0);
    // A click 14 mm above the floor (offset 14 - 9 = 5 <= 18 thickness): flush with the bottom;
    // at z 670 (offset 661, below 682 - 18 = 664): rounded to the 10 mm step -> 660; with step 0
    // it stays 661.
    EXPECT_DOUBLE_EQ(panelBetweenRequest(s.project(), *s.resolved(), inL, inR, {300, 200, 14}, kMat).value().thicknessOffset, 0.0);
    EXPECT_DOUBLE_EQ(panelBetweenRequest(s.project(), *s.resolved(), inL, inR, {300, 200, 670}, kMat, {}, 10).value().thicknessOffset, 660.0);
    EXPECT_DOUBLE_EQ(panelBetweenRequest(s.project(), *s.resolved(), inL, inR, {300, 200, 670}, kMat).value().thicknessOffset, 661.0);
    // 690 -> offset 681 >= 664: flush with the top (682).
    EXPECT_DOUBLE_EQ(panelBetweenRequest(s.project(), *s.resolved(), inL, inR, {300, 200, 690}, kMat, {}, 10).value().thicknessOffset, 682.0);

    // From most views only one inner face is visible: any face of each item along the same
    // axis fills the gap between the two items (clicked at z 0 -> offset clamped to 0).
    const auto outL = face(s, left, {0, 200, 350});
    const auto outR = face(s, right, {600, 200, 350});
    const auto outer = panelBetweenRequest(s.project(), *s.resolved(), inL, outR, {300, 200, 0}, kMat);
    ASSERT_TRUE(outer.ok()) << outer.error().message;
    EXPECT_DOUBLE_EQ(outer.value().thicknessOffset, 0.0);
    EXPECT_TRUE(panelBetweenRequest(s.project(), *s.resolved(), outL, outR, {300, 200, 350}, kMat).ok());
    // Same item; not parallel; items overlapping along the axis (a shelf [18, 582] against the
    // left side [0, 18] along X touches it: no gap).
    EXPECT_FALSE(panelBetweenRequest(s.project(), *s.resolved(), inL, outL, {}, kMat).ok());
    const auto shelfFace = face(s, id.value(), {582, 200, 350});
    const auto touching = panelBetweenRequest(s.project(), *s.resolved(), outL, shelfFace, {}, kMat);
    ASSERT_FALSE(touching.ok());
    EXPECT_NE(touching.error().message.find("no gap"), std::string::npos) << touching.error().message;
    const auto topL = face(s, left, {9, 200, 700});
    EXPECT_FALSE(panelBetweenRequest(s.project(), *s.resolved(), topL, inR, {}, kMat).ok());
}

// --- push / pull ----------------------------------------------------------------------------

TEST(Tools3dPushPull, PullsEndFacesAndRefusesThickness) {
    Session s;
    s.newProject();
    const auto id = draw(s, {Axis::Z, 0, true}, {100, 50, 0}, {700, 450, 0}); // length 600 (X), width 400 (Y)
    // +X face pulled out by 50: length 650, the -X face stays at 100.
    auto t = pushPullTarget(s.project(), face(s, id, {700, 200, 9}));
    ASSERT_TRUE(t.ok()) << t.error().message;
    EXPECT_EQ(t.value().parameter, "length");
    EXPECT_DOUBLE_EQ(t.value().value, 600.0);
    auto c = pushPullCommand(s.project(), t.value(), 50);
    ASSERT_TRUE(c.ok());
    ASSERT_TRUE(s.execute(c.value()).ok());
    expectBox(boxOf(s, id), {100, 50, 0}, {750, 450, 18});
    // -Y face (y = 50) pulled out by 30: width 430, the +Y face stays at 450.
    t = pushPullTarget(s.project(), face(s, id, {400, 50, 9}));
    ASSERT_TRUE(t.ok());
    EXPECT_TRUE(t.value().negative);
    c = pushPullCommand(s.project(), t.value(), 30);
    ASSERT_TRUE(c.ok());
    ASSERT_TRUE(s.execute(c.value()).ok());
    expectBox(boxOf(s, id), {100, 20, 0}, {750, 450, 18});
    EXPECT_EQ(s.document().undoCount(), 3u);
    // Board face: thickness from the material.
    EXPECT_FALSE(pushPullTarget(s.project(), face(s, id, {400, 200, 18})).ok());
    // Pushing in by more than the length.
    t = pushPullTarget(s.project(), face(s, id, {750, 200, 9}));
    ASSERT_TRUE(t.ok());
    EXPECT_FALSE(pushPullCommand(s.project(), t.value(), -650).ok());
}

TEST(Tools3dPushPull, BottomFaceOfAVerticalPanelKeepsTheTop) {
    Session s;
    s.newProject();
    // Side: x [0, 18], y [0, 400], z [100, 800] -> length 700 along Z.
    const auto id = draw(s, {Axis::X, 0, true}, {0, 0, 100}, {0, 400, 800});
    const auto t = pushPullTarget(s.project(), face(s, id, {9, 200, 100}));
    ASSERT_TRUE(t.ok()) << t.error().message;
    EXPECT_EQ(t.value().axis, ResizeAxis::Z);
    EXPECT_TRUE(t.value().negative);
    const auto c = pushPullCommand(s.project(), t.value(), 20); // down by 20 -> length 720
    ASSERT_TRUE(c.ok()) << c.error().message;
    ASSERT_TRUE(s.execute(c.value()).ok());
    expectBox(boxOf(s, id), {0, 0, 80}, {18, 400, 800});
    EXPECT_EQ(s.document().undoCount(), 2u);
    ASSERT_TRUE(s.undo().ok());
    expectBox(boxOf(s, id), {0, 0, 100}, {18, 400, 800});
}

TEST(Tools3dPushPull, CabinetsUseTheResizeHandles) {
    Session s;
    s.newProject();
    const auto cab = s.addFromTemplate(TemplateKind::BaseCabinet);
    ASSERT_TRUE(cab.ok());
    PickedFace f;
    f.itemId = cab.value();
    f.axis = Axis::X;
    const auto t = pushPullTarget(s.project(), f);
    ASSERT_FALSE(t.ok());
    EXPECT_NE(t.error().message.find("resize handles"), std::string::npos);
}

// --- move / copy / rotate -----------------------------------------------------------------

TEST(Tools3dMove, AxisLockAndTypedDistance) {
    expectVec(constrainToAxis({10, 20, 30}, Axis::Y), {0, 20, 0});
    expectVec(constrainToAxis({10, 20, 30}, std::nullopt), {10, 20, 30});
    expectVec(typedMoveDelta({-3, 40, 0}, Axis::X, 450).value(), {-450, 0, 0}); // drag sign
    expectVec(typedMoveDelta({0, 0, 0}, Axis::Z, 450).value(), {0, 0, 450});    // no drag: +
    expectVec(typedMoveDelta({3, 4, 0}, std::nullopt, 10).value(), {6, 8, 0});  // |(3,4)| = 5
    EXPECT_FALSE(typedMoveDelta({0, 0, 0}, std::nullopt, 10).ok());
}

TEST(Tools3dMove, MoveAndCopyAreOneUndoStepEach) {
    Session s;
    s.newProject();
    const auto id = draw(s, {Axis::Z, 0, true}, {0, 0, 0}, {600, 400, 0});
    const auto moved = applyMoveOrCopy(s, {id}, typedMoveDelta({0, 0, 1}, Axis::Z, 450).value(), false);
    ASSERT_TRUE(moved.ok()) << moved.error().message;
    expectBox(boxOf(s, id), {0, 0, 450}, {600, 400, 468});
    EXPECT_EQ(s.document().undoCount(), 2u);

    const auto copies = applyMoveOrCopy(s, {id}, {0, 500, 0}, true);
    ASSERT_TRUE(copies.ok()) << copies.error().message;
    ASSERT_EQ(copies.value().size(), 1u);
    const std::string copy = copies.value().front();
    EXPECT_NE(copy, id);
    expectBox(boxOf(s, id), {0, 0, 450}, {600, 400, 468});   // original stays
    expectBox(boxOf(s, copy), {0, 500, 450}, {600, 900, 468}); // copy shifted by 500 in Y
    EXPECT_EQ(s.document().undoCount(), 3u);
    EXPECT_EQ(s.document().undoLabel()->key, "Copy {0}");
    EXPECT_EQ(s.selection().itemId, copy);
    EXPECT_FALSE(applyMoveOrCopy(s, {id}, {0, 0, 0}, true).ok());
    ASSERT_TRUE(s.undo().ok());
    EXPECT_EQ(s.project().findItem(copy), nullptr);
}

TEST(Tools3dRotate, AboutCentreAndPickedPivot) {
    Session s;
    s.newProject();
    const auto id = draw(s, {Axis::Z, 0, true}, {0, 0, 0}, {600, 400, 0});
    // About the origin, +90 about Z: (x, y) -> (-y, x): x [-400, 0], y [0, 600].
    auto c = rotateItemsAboutCommand(s.project(), *s.resolved(), {id}, Axis::Z, 90, Vec3{0, 0, 0});
    ASSERT_TRUE(c.ok()) << c.error().message;
    ASSERT_TRUE(s.execute(c.value()).ok());
    expectBox(boxOf(s, id), {-400, 0, 0}, {0, 600, 18});
    // About its own centre (-200, 300): extents swap back to 600 x 400 around the same centre.
    c = rotateItemsAboutCommand(s.project(), *s.resolved(), {id}, Axis::Z, -90, std::nullopt);
    ASSERT_TRUE(c.ok());
    ASSERT_TRUE(s.execute(c.value()).ok());
    expectBox(boxOf(s, id), {-500, 100, 0}, {100, 500, 18});
    EXPECT_EQ(s.document().undoCount(), 3u);
    // Cabinets only about Z.
    const auto cab = s.addFromTemplate(TemplateKind::BaseCabinet);
    ASSERT_TRUE(cab.ok());
    EXPECT_FALSE(rotateItemsAboutCommand(s.project(), *s.resolved(), {cab.value()}, Axis::X, 90, Vec3{}).ok());
}

TEST(Tools3dSelect, WindowAndCrossingBoxes) {
    const std::vector<ScreenPartBox> parts{{"a", {10, 10}, {50, 50}},
                                           {"b", {60, 10}, {100, 50}},
                                           {"b", {60, 60}, {200, 200}}};
    // Window (left to right): b's second part sticks out -> only a.
    EXPECT_EQ(boxSelectItems(parts, {0, 0}, {120, 120}), (std::vector<std::string>{"a"}));
    // Crossing (right to left): touching is enough.
    EXPECT_EQ(boxSelectItems(parts, {120, 120}, {0, 0}), (std::vector<std::string>{"a", "b"}));
    EXPECT_TRUE(boxSelectItems(parts, {300, 300}, {400, 400}).empty());
}

} // namespace
} // namespace fos::app::test
