// SPDX-License-Identifier: AGPL-3.0-only
// Machining placed and seen in the projection views. Face coordinates are computed by hand in the
// comments from the panel boxes below.
#include "fos/app/panel_tools.hpp"
#include "fos/app/projection_machining.hpp"
#include "fos/project/bend.hpp"
#include "fos/project/explode.hpp"
#include "fos/project/joint_commands.hpp"
#include "test_support.hpp"

namespace fos::app::test {
namespace {

using domain::Face;
using furniture::PanelOrientation;
using geometry::Rect2;
using geometry::Vec2;
using geometry::Vec3;
using PV = ProjectionView;

std::string addPanel(Session& s, double length, double width, PanelOrientation o, Vec3 origin) {
    AddPanelRequest r;
    r.length = length;
    r.width = width;
    r.orientation = o;
    r.materialId = project::defaults::kParticleboard18;
    const auto id = applyAddPanel(s, r);
    EXPECT_TRUE(id.ok()) << (id.ok() ? "" : id.error().message);
    EXPECT_TRUE(s.execute(project::commands::setPlacement(id.value(), geometry::Transform::translation(origin))).ok());
    return id.value();
}

/// flat:  horizontal 600 x 300,  box x[100,700] y[50,350]  z[300,318]; A up, B down.
/// front: vertical front 600x400, box x[1000,1600] y[20,38] z[30,430];  A to the front, B back.
/// side:  vertical side 700x400, box x[2000,2018] y[0,400]  z[0,700];   A to -X, B to +X.
struct Panels {
    Session s;
    std::string flat, front, side;
    Panels() {
        s.newProject();
        flat = addPanel(s, 600, 300, PanelOrientation::Horizontal, {100, 50, 300});
        front = addPanel(s, 600, 400, PanelOrientation::VerticalFront, {1000, 20, 30});
        side = addPanel(s, 700, 400, PanelOrientation::VerticalSide, {2000, 0, 0});
    }
    const project::Resolved& r() const { return *s.resolved(); }
    const std::vector<project::PanelOperation>& ops(const std::string& id) const {
        return s.project().findItem(id)->panel()->operations;
    }
    std::vector<ProjectedMachining> features(const std::string& id, PV view) const {
        for (const auto& p : projectedMachining(s.project(), r(), view))
            if (p.itemId == id) return p.features;
        return {};
    }
    ProjectedMachining one(const std::string& id, PV view) const {
        const auto f = features(id, view);
        EXPECT_EQ(f.size(), 1u);
        return f.empty() ? ProjectedMachining{} : f.front();
    }
};

void run(Session& s, const core::Result<project::Command>& c) {
    ASSERT_TRUE(c.ok()) << c.error().message;
    const auto e = s.execute(c.value());
    ASSERT_TRUE(e.ok()) << e.error().message;
}
void run(Session& s, const core::Result<MachiningPlan>& p) {
    ASSERT_TRUE(p.ok()) << p.error().message;
    const auto e = s.execute(p.value().command);
    ASSERT_TRUE(e.ok()) << e.error().message;
}

template <class T>
T opAs(const Panels& p, const std::string& id, std::size_t i = 0) {
    EXPECT_GT(p.ops(id).size(), i);
    return std::get<T>(p.ops(id).at(i).shape);
}

void expectHole(const domain::Hole& h, Face face, double u, double v) {
    EXPECT_EQ(h.face, face);
    EXPECT_NEAR(h.u, u, 1e-6);
    EXPECT_NEAR(h.v, v, 1e-6);
}

template <class R>
void expectRefused(const R& r, const std::string& fragment) {
    ASSERT_FALSE(r.ok()) << "expected a refusal containing " << fragment;
    EXPECT_NE(r.error().message.find(fragment), std::string::npos) << r.error().message;
}

struct FaceCase {
    int panel; // 0 flat, 1 front, 2 side
    PV view;
    Vec2 point;
    Face face;
    double u, v;
};

TEST(ProjectionMachining, HoleGoesIntoTheFacingFaceAtHandComputedCoordinates) {
    const std::vector<FaceCase> cases{
        // Top: u = X, v = Y. A: u = X - 100, v = Y - 50.
        {0, PV::Top, {150, 90}, Face::A, 50, 40},
        // Bottom: v = -Y, face B with the same (x, y).
        {0, PV::Bottom, {150, -90}, Face::B, 50, 40},
        // Front of the flat panel: edge L1 (y = 0): u = x, v = z.
        {0, PV::Front, {150, 309}, Face::L1, 50, 9},
        // Back: u = -X: edge L2.
        {0, PV::Back, {-150, 305}, Face::L2, 50, 5},
        // Left: u = -Y: edge W1 (x = 0): u = y = 90 - 50, v = z.
        {0, PV::Left, {-90, 309}, Face::W1, 40, 9},
        {0, PV::Right, {90, 309}, Face::W2, 40, 9},
        // Vertical front seen from the front: A, u = X - 1000, v = Z - 30.
        {1, PV::Front, {1060, 100}, Face::A, 60, 70},
        // From the back: u = -X: X = 1060 -> B (60, 70).
        {1, PV::Back, {-1060, 100}, Face::B, 60, 70},
        // Side panel: length along Z, width along Y. Left view u = -Y: A (u = Z, v = Y).
        {2, PV::Left, {-100, 200}, Face::A, 200, 100},
        {2, PV::Right, {100, 200}, Face::B, 200, 100},
    };
    for (const auto& c : cases) {
        Panels p;
        const std::string id = c.panel == 0 ? p.flat : c.panel == 1 ? p.front : p.side;
        SCOPED_TRACE(std::string(toString(c.view)) + " " + domain::toString(c.face));
        run(p.s, addHoleCommand(p.s.project(), p.r(), c.view, id, c.point, {5, 10, false}));
        const auto h = opAs<domain::Hole>(p, id);
        expectHole(h, c.face, c.u, c.v);
        // Round trip: the same view point, seen face-on and visible.
        const auto f = p.one(id, c.view);
        EXPECT_NEAR(f.centre.x, c.point.x, 1e-6);
        EXPECT_NEAR(f.centre.y, c.point.y, 1e-6);
        EXPECT_FALSE(f.side);
        EXPECT_FALSE(f.hidden);
        EXPECT_TRUE(f.editable());
        EXPECT_EQ(f.userOperationId, "u1");
        EXPECT_DOUBLE_EQ(f.diameter, 5);
        EXPECT_DOUBLE_EQ(f.depth, 10);
    }
}

TEST(ProjectionMachining, RoundTripInAllViewsOnEveryPanel) {
    for (const PV view : kProjectionViews)
        for (int panel = 0; panel < 3; ++panel) {
            Panels p;
            const std::string id = panel == 0 ? p.flat : panel == 1 ? p.front : p.side;
            SCOPED_TRACE(std::string(toString(view)) + " panel " + std::to_string(panel));
            Rect2 r;
            for (const auto& part : projectParts(p.s, view).parts)
                if (part.itemId == id) r = part.rect;
            // Off centre along the long side of the rectangle, central across the short one.
            const Vec2 point = r.center() + (r.width() >= r.height() ? Vec2{31, 0} : Vec2{0, 31});
            run(p.s, addHoleCommand(p.s.project(), p.r(), view, id, point, {5, 10, false}));
            const auto f = p.one(id, view);
            EXPECT_NEAR(f.centre.x, point.x, 1e-6);
            EXPECT_NEAR(f.centre.y, point.y, 1e-6);
            EXPECT_FALSE(f.side);
            EXPECT_FALSE(f.hidden);
        }
}

TEST(ProjectionMachining, OppositeViewIsHiddenAndSideViewIsARectangle) {
    Panels p;
    run(p.s, addHoleCommand(p.s.project(), p.r(), PV::Top, p.flat, {150, 90}, {8, 12, false}));
    // From below: the same hole on the far face; Bottom v = -Y.
    const auto below = p.one(p.flat, PV::Bottom);
    EXPECT_TRUE(below.hidden);
    EXPECT_NEAR(below.centre.y, -90, 1e-6);
    // From the front: a blind hole from the top face, x 150 +- 4, z 318 - 12 .. 318.
    const auto f = p.one(p.flat, PV::Front);
    EXPECT_TRUE(f.side);
    EXPECT_NEAR(f.rect.min.x, 146, 1e-6);
    EXPECT_NEAR(f.rect.max.x, 154, 1e-6);
    EXPECT_NEAR(f.rect.min.y, 306, 1e-6);
    EXPECT_NEAR(f.rect.max.y, 318, 1e-6);
    // A through hole is visible from below as well.
    run(p.s, setMachiningCommand(p.s.project(), p.r(), f, {.through = true}));
    EXPECT_FALSE(p.one(p.flat, PV::Bottom).hidden);
    EXPECT_DOUBLE_EQ(p.one(p.flat, PV::Bottom).depth, 18);
}

TEST(ProjectionMachining, CentreInThicknessForEdgeDrilling) {
    Panels p;
    run(p.s, addHoleCommand(p.s.project(), p.r(), PV::Front, p.flat, {150, 304}, {8, 30, false, true}));
    expectHole(opAs<domain::Hole>(p, p.flat), Face::L1, 50, 9);
}

TEST(ProjectionMachining, HoleRowForwardsAndBackwards) {
    Panels p;
    // Side panel from the left: u = -Y, v = Z. A row of the 32 system going up from (-37, 100):
    // face A (u = Z, v = Y), axis u, first hole (100, 37).
    run(p.s, addHoleRowCommand(p.s.project(), p.r(), PV::Left, p.side, {-37, 100}, {-37, 101}, 32, 5, {5, 13, false}));
    auto row = opAs<project::HoleRow>(p, p.side);
    EXPECT_EQ(row.axis, project::FaceAxis::U);
    EXPECT_NEAR(row.u, 100, 1e-6);
    EXPECT_NEAR(row.v, 37, 1e-6);
    auto f = p.features(p.side, PV::Left);
    ASSERT_EQ(f.size(), 5u);
    EXPECT_EQ(f[4].rowIndex, 4);
    EXPECT_NEAR(f[4].centre.x, -37, 1e-6);
    EXPECT_NEAR(f[4].centre.y, 100 + 4 * 32, 1e-6);
    // Drawn downwards from Z = 500: the stored row starts at the lowest hole, 500 - 2 * 32 = 436.
    run(p.s, addHoleRowCommand(p.s.project(), p.r(), PV::Left, p.side, {-200, 500}, {-200, 400}, 32, 3, {5, 13, false}));
    row = opAs<project::HoleRow>(p, p.side, 1);
    EXPECT_NEAR(row.u, 436, 1e-6);
    EXPECT_NEAR(row.v, 200, 1e-6);
    // 32 holes of pitch 32 do not fit on 700 mm; nothing changes.
    expectRefused(addHoleRowCommand(p.s.project(), p.r(), PV::Left, p.side, {-37, 100}, {-37, 200}, 32, 32, {}),
                  "does not fit");
    expectRefused(addHoleRowCommand(p.s.project(), p.r(), PV::Left, p.side, {-37, 100}, {-60, 130}, 32, 3, {}),
                  "parallel to a panel edge");
    EXPECT_EQ(p.ops(p.side).size(), 2u);
}

TEST(ProjectionMachining, GrooveAndPocket) {
    Panels p;
    // Front panel from the back (u = -X): line at Z = 420 (v = 390 of 400, 10 from the far edge)
    // from X = 1100 to 1500.
    run(p.s, addGrooveCommand(p.s.project(), p.r(), PV::Back, p.front, {-1100, 420}, {-1500, 420}, {4, 8, false}));
    const auto g = opAs<project::PanelGroove>(p, p.front);
    EXPECT_EQ(g.face, Face::B);
    EXPECT_EQ(g.axis, project::FaceAxis::U);
    EXPECT_TRUE(g.fromFarEdge);
    EXPECT_NEAR(g.offset, 10, 1e-6);
    EXPECT_NEAR(g.start, 100, 1e-6);
    EXPECT_NEAR(g.end, 500, 1e-6);
    auto f = p.one(p.front, PV::Back);
    EXPECT_NEAR(f.rect.min.x, -1500, 1e-6);
    EXPECT_NEAR(f.rect.max.x, -1100, 1e-6);
    EXPECT_NEAR(f.rect.min.y, 418, 1e-6);
    EXPECT_NEAR(f.rect.max.y, 422, 1e-6);
    ASSERT_EQ(f.polygon.size(), 4u);
    EXPECT_TRUE(p.one(p.front, PV::Front).hidden);
    // Full length, drawn on the flat panel from the top: v = 20 (Y = 70).
    run(p.s, addGrooveCommand(p.s.project(), p.r(), PV::Top, p.flat, {200, 70}, {250, 70}, {4, 8, true}));
    f = p.one(p.flat, PV::Top);
    EXPECT_NEAR(f.rect.min.x, 100, 1e-6);
    EXPECT_NEAR(f.rect.max.x, 700, 1e-6);
    // Pocket from two view corners, Bottom view (v = -Y): X 200..300, Y 100..150 -> (100, 50) 100 x 50.
    run(p.s, addPocketCommand(p.s.project(), p.r(), PV::Bottom, p.flat, Rect2::fromCorners({200, -150}, {300, -100}),
                              {5, false, 4}));
    const auto k = opAs<project::RectPocket>(p, p.flat, 1);
    EXPECT_EQ(k.face, Face::B);
    EXPECT_NEAR(k.u, 100, 1e-6);
    EXPECT_NEAR(k.v, 50, 1e-6);
    EXPECT_NEAR(k.sizeU, 100, 1e-6);
    EXPECT_NEAR(k.sizeV, 50, 1e-6);
    const auto bottom = p.features(p.flat, PV::Bottom);
    ASSERT_EQ(bottom.size(), 2u);
    EXPECT_NEAR(bottom[1].centre.x, 250, 1e-6);
    EXPECT_NEAR(bottom[1].centre.y, -125, 1e-6);
}

TEST(ProjectionMachining, OneUndoStepPerEdit) {
    Panels p;
    const auto before = p.s.project().findItem(p.flat)->panel()->operations;
    run(p.s, addHoleRowCommand(p.s.project(), p.r(), PV::Top, p.flat, {150, 90}, {250, 90}, 32, 4, {}));
    const auto added = p.ops(p.flat);
    ASSERT_TRUE(p.s.undo().ok());
    EXPECT_EQ(p.ops(p.flat), before);
    ASSERT_TRUE(p.s.redo().ok());
    EXPECT_EQ(p.ops(p.flat), added);
}

TEST(ProjectionMachining, PickMoveSetRemove) {
    Panels p;
    run(p.s, addPocketCommand(p.s.project(), p.r(), PV::Top, p.flat, Rect2::fromCorners({150, 100}, {350, 200}), {}));
    run(p.s, addHoleCommand(p.s.project(), p.r(), PV::Top, p.flat, {200, 150}, {}));
    const auto all = projectedMachining(p.s.project(), p.r(), PV::Top);
    auto hit = machiningAt(all, {203, 150}, 1); // within 2.5 + 1 of the hole, inside the pocket too
    ASSERT_TRUE(hit.has_value());
    EXPECT_EQ(hit->kind, MachiningKind::Hole);
    EXPECT_EQ(machiningAt(all, {300, 150}, 1)->kind, MachiningKind::Pocket);
    EXPECT_FALSE(machiningAt(all, {500, 300}, 1).has_value());

    run(p.s, moveMachiningCommand(p.s.project(), p.r(), PV::Top, *hit, {10, -20}));
    expectHole(opAs<domain::Hole>(p, p.flat, 1), Face::A, 110, 80);
    // From the front only the X part of a move is possible: the hole moves along the panel.
    auto side = p.features(p.flat, PV::Front).at(1);
    run(p.s, moveMachiningCommand(p.s.project(), p.r(), PV::Front, side, {5, 0}));
    expectHole(opAs<domain::Hole>(p, p.flat, 1), Face::A, 115, 80);
    expectRefused(moveMachiningCommand(p.s.project(), p.r(), PV::Front, side, {0, 5}), "leave face A");
    expectRefused(moveMachiningCommand(p.s.project(), p.r(), PV::Front, side, {600, 0}), "does not fit");
    expectRefused(moveMachiningCommand(p.s.project(), p.r(), PV::Front, side, {0, 0}), "nothing to change");

    auto f = p.features(p.flat, PV::Top).at(1);
    run(p.s, setMachiningCommand(p.s.project(), p.r(), f, {.diameter = 35.0, .depth = 12.5}));
    EXPECT_DOUBLE_EQ(opAs<domain::Hole>(p, p.flat, 1).diameter, 35);
    expectRefused(setMachiningCommand(p.s.project(), p.r(), f, {.depth = 19.0}), "only 18 mm");
    expectRefused(setMachiningCommand(p.s.project(), p.r(), f, {.width = 4.0}), "has no width");

    run(p.s, removeMachiningCommand(p.s.project(), p.r(), f));
    EXPECT_EQ(p.ops(p.flat).size(), 1u);
    expectRefused(removeMachiningCommand(p.s.project(), p.r(), f), "no longer exists");
}

TEST(ProjectionMachining, OffsetsAndTypedDistance) {
    Panels p;
    run(p.s, addHoleCommand(p.s.project(), p.r(), PV::Top, p.flat, {150, 90}, {}));
    auto f = p.one(p.flat, PV::Top);
    auto o = machiningOffsets(p.s.project(), p.r(), PV::Top, f);
    ASSERT_TRUE(o.ok()) << o.error().message;
    EXPECT_NEAR(*o.value().at(ViewSide::Left), 50, 1e-6);    // 150 - 100
    EXPECT_NEAR(*o.value().at(ViewSide::Right), 550, 1e-6);  // 700 - 150
    EXPECT_NEAR(*o.value().at(ViewSide::Bottom), 40, 1e-6);  // 90 - 50
    EXPECT_NEAR(*o.value().at(ViewSide::Top), 260, 1e-6);    // 350 - 90
    run(p.s, setMachiningDistanceCommand(p.s.project(), p.r(), PV::Top, f, ViewSide::Right, 37));
    expectHole(opAs<domain::Hole>(p, p.flat), Face::A, 563, 40);
    f = p.one(p.flat, PV::Top);
    run(p.s, setMachiningDistanceCommand(p.s.project(), p.r(), PV::Top, f, ViewSide::Top, 37));
    expectHole(opAs<domain::Hole>(p, p.flat), Face::A, 563, 263);
    // Seen from the side only the distances along the panel remain.
    o = machiningOffsets(p.s.project(), p.r(), PV::Front, p.one(p.flat, PV::Front));
    ASSERT_TRUE(o.ok());
    EXPECT_NEAR(*o.value().at(ViewSide::Left), 563, 1e-6);
    EXPECT_FALSE(o.value().at(ViewSide::Bottom).has_value());
    expectRefused(setMachiningDistanceCommand(p.s.project(), p.r(), PV::Front, p.one(p.flat, PV::Front),
                                              ViewSide::Top, 5),
                  "no distance");
    // A groove is dimensioned only across.
    run(p.s, addGrooveCommand(p.s.project(), p.r(), PV::Front, p.front, {1100, 50}, {1500, 50}, {}));
    o = machiningOffsets(p.s.project(), p.r(), PV::Front, p.one(p.front, PV::Front));
    ASSERT_TRUE(o.ok());
    EXPECT_NEAR(*o.value().at(ViewSide::Bottom), 20, 1e-6);
    EXPECT_FALSE(o.value().at(ViewSide::Left).has_value());
}

TEST(ProjectionMachining, Refusals) {
    Panels p;
    const auto& pr = p.s.project();
    expectRefused(addHoleCommand(pr, p.r(), PV::Top, p.flat, {101, 90}, {}), "does not fit");   // u = 1 < r
    expectRefused(addHoleCommand(pr, p.r(), PV::Top, p.flat, {800, 90}, {}), "does not fit");
    expectRefused(addHoleCommand(pr, p.r(), PV::Top, p.flat, {150, 90}, {5, 18.5, false}), "only 18 mm");
    expectRefused(addHoleCommand(pr, p.r(), PV::Front, p.flat, {150, 309}, {20, 10, false}), "does not fit");
    expectRefused(addHoleCommand(pr, p.r(), PV::Top, p.flat, {150, 90}, {0, 10, false}), "diameter");
    expectRefused(addGrooveCommand(pr, p.r(), PV::Top, p.flat, {200, 70}, {300, 70}, {4, 18, false}), "only 18 mm");
    expectRefused(addGrooveCommand(pr, p.r(), PV::Top, p.flat, {200, 70}, {200, 70}, {4, 8, true}), "coincide");
    expectRefused(addPocketCommand(pr, p.r(), PV::Front, p.flat, Rect2::fromCorners({150, 302}, {250, 310}), {}),
                  "edge-on");
    expectRefused(addHoleCommand(pr, p.r(), PV::Top, "nothing", {0, 0}, {}), "no furniture item");
    EXPECT_TRUE(p.ops(p.flat).empty());

    // A bent panel: its flat-blank frame does not match what is seen.
    domain::PartBend bend;
    bend.radius = 100;
    bend.straightBefore = 100;
    ASSERT_TRUE(p.s.execute(project::commands::setPanelBend(p.front, bend)).ok());
    expectRefused(addHoleCommand(p.s.project(), p.r(), PV::Front, p.front, {1050, 100}, {}), "bent panel");

    // Tilted 30 degrees about X.
    ASSERT_TRUE(p.s.execute(project::commands::setPlacement(p.flat, geometry::Transform::rotationX(30))).ok());
    expectRefused(addHoleCommand(p.s.project(), p.r(), PV::Top, p.flat, {50, 50}, {}), "not placed square");
}

TEST(ProjectionMachining, QuarterTurnedPanel) {
    Panels p;
    // Turned 90 degrees about Z at (500, 0, 0): local x -> +Y, local y -> -X. Top view point
    // (460, 100) = origin + 100 along local x + 40 along local y.
    geometry::Transform t = geometry::Transform::fromAxes({0, 1, 0}, {-1, 0, 0}, {500, 0, 0});
    ASSERT_TRUE(p.s.execute(project::commands::setPlacement(p.flat, t)).ok());
    run(p.s, addHoleCommand(p.s.project(), p.r(), PV::Top, p.flat, {460, 100}, {}));
    expectHole(opAs<domain::Hole>(p, p.flat), Face::A, 100, 40);
    EXPECT_NEAR(p.one(p.flat, PV::Top).centre.x, 460, 1e-6);
    EXPECT_NEAR(p.one(p.flat, PV::Top).centre.y, 100, 1e-6);
}

TEST(ProjectionMachining, CabinetAndJointMachiningIsNotEditable) {
    Session s;
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet).ok());
    const std::string cab = s.project().items.front().id();
    const auto parts = projectedMachining(s.project(), *s.resolved(), PV::Left);
    ASSERT_FALSE(parts.empty());
    ASSERT_FALSE(parts.front().features.empty());
    const auto f = parts.front().features.front();
    EXPECT_TRUE(parts.front().cabinetPart);
    EXPECT_FALSE(f.editable());
    expectRefused(removeMachiningCommand(s.project(), *s.resolved(), f), "convert the cabinet to panels");
    expectRefused(addHoleCommand(s.project(), *s.resolved(), PV::Left, cab, {0, 0}, {}), "convert it to panels");

    // A shelf butted against a side and connected by a joint: the fasteners belong to the joint.
    Panels p;
    const std::string shelf = addPanel(p.s, 500, 400, PanelOrientation::Horizontal, {2018, 0, 300});
    ASSERT_TRUE(p.s.execute(project::commands::autoConnect({p.side, shelf}, {})).ok());
    ASSERT_EQ(p.s.project().joints.size(), 1u);
    const auto made = p.features(shelf, PV::Left);
    ASSERT_FALSE(made.empty());
    EXPECT_EQ(made.front().source, p.s.project().joints.front().id);
    EXPECT_FALSE(made.front().editable());
    expectRefused(moveMachiningCommand(p.s.project(), p.r(), PV::Left, made.front(), {1, 0}), "joint");
}

TEST(ProjectionMachining, HoleRowPitchAndCount) {
    Panels p;
    // Top view of the flat panel: u = X - 100, v = Y - 50. First hole at (50, 40), 5 x 32.
    run(p.s, addHoleRowCommand(p.s.project(), p.r(), PV::Top, p.flat, {150, 90}, {200, 90}, 32, 5, {}));
    MachiningValues v;
    v.pitch = 64.0;
    v.count = 3;
    run(p.s, setMachiningCommand(p.s.project(), p.r(), p.features(p.flat, PV::Top).front(), v));
    const auto f = p.features(p.flat, PV::Top);
    ASSERT_EQ(f.size(), 3u);
    EXPECT_NEAR(f[2].centre.x, 150 + 2 * 64, 1e-6);
    // 600 mm panel: from 50 the 10th hole at pitch 64 would be at 626.
    v.count = 10;
    expectRefused(setMachiningCommand(p.s.project(), p.r(), f.front(), v), "does not fit");
    // One hole has no pitch.
    run(p.s, addHoleCommand(p.s.project(), p.r(), PV::Front, p.front, {1100, 130}, {}));
    MachiningValues pitch;
    pitch.pitch = 32.0;
    expectRefused(setMachiningCommand(p.s.project(), p.r(), p.one(p.front, PV::Front), pitch), "has no pitch");
}

TEST(ProjectionMachining, ConvertAndEditIsOneStep) {
    Session s;
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet).ok());
    const std::string cab = s.project().items.front().id();
    const auto before = projectedMachining(s.project(), *s.resolved(), PV::Left);
    ASSERT_FALSE(before.empty());
    // The left side is the nearest part in the left view.
    const PartMachining side = before.back();
    ASSERT_FALSE(side.features.empty());
    const ProjectedMachining f = side.features.front();
    std::size_t total = side.features.size();
    const auto remove = convertAndEditCommand(
        s.project(), cab, side.partId,
        [f](const project::Project& prj, const project::Resolved& r, const std::string&) -> core::Result<project::Command> {
            const auto m = sameMachining(projectedMachining(prj, r, PV::Left), f);
            if (!m) return core::makeError(core::ErrorCode::NotFound, "lost", "");
            EXPECT_TRUE(m->editable());
            return removeMachiningCommand(prj, r, *m);
        });
    ASSERT_TRUE(remove.ok()) << remove.error().message;
    EXPECT_EQ(remove.value().label.key, kConvertAndEditLabel);
    EXPECT_FALSE(sameMachining(before, ProjectedMachining{}).has_value());
    run(s, remove);
    EXPECT_FALSE(project::canExplode(s.project(), cab));
    for (const auto& part : projectedMachining(s.project(), *s.resolved(), PV::Left))
        if (part.partId == side.partId) {
            EXPECT_EQ(part.features.size(), total - 1);
        }
    ASSERT_TRUE(s.undo().ok()); // both the conversion and the change
    EXPECT_TRUE(project::canExplode(s.project(), cab));
    ASSERT_TRUE(s.redo().ok());
    EXPECT_FALSE(project::canExplode(s.project(), cab));
    ASSERT_TRUE(s.undo().ok());

    // A refused edit refuses the whole command; a free panel is not converted.
    const auto refused = convertAndEditCommand(
        s.project(), cab, side.partId,
        [](const project::Project& prj, const project::Resolved& r, const std::string& id) -> core::Result<project::Command> {
            const auto plan = addHoleCommand(prj, r, PV::Left, id, {9999, 9999}, {});
            if (!plan) return plan.error();
            return plan.value().command;
        });
    expectRefused(refused, "does not fit");
    Panels p;
    expectRefused(convertAndEditCommand(p.s.project(), p.flat, "x", {}), "cannot be converted");
}

/// The feature of operation `op` (its first hole for a row).
ProjectedMachining feature(const Panels& p, const std::string& id, PV view, const std::string& op) {
    for (const auto& f : p.features(id, view))
        if (f.userOperationId == op) return f;
    ADD_FAILURE() << "no operation " << op;
    return {};
}

TEST(ProjectionMachining, CopyFeature) {
    Panels p;
    run(p.s, addHoleCommand(p.s.project(), p.r(), PV::Top, p.flat, {150, 90}, {5, 13, false})); // A (50, 40)
    const auto hole = p.one(p.flat, PV::Top);
    const auto copy = copyMachiningCommand(p.s.project(), p.r(), PV::Top, hole, {32, 10});
    ASSERT_TRUE(copy.ok()) << copy.error().message;
    EXPECT_EQ(copy.value().userOperationId, "u2");
    run(p.s, copy);
    ASSERT_EQ(p.ops(p.flat).size(), 2u);
    expectHole(opAs<domain::Hole>(p, p.flat, 0), Face::A, 50, 40);
    expectHole(opAs<domain::Hole>(p, p.flat, 1), Face::A, 82, 50);
    ASSERT_TRUE(p.s.undo().ok());
    EXPECT_EQ(p.ops(p.flat).size(), 1u);
    expectRefused(copyMachiningCommand(p.s.project(), p.r(), PV::Top, hole, {0, 0}), "coincide");
    expectRefused(copyMachiningCommand(p.s.project(), p.r(), PV::Top, hole, {4, 0}), "run into"); // Ø5, 4 mm apart
    expectRefused(copyMachiningCommand(p.s.project(), p.r(), PV::Top, hole, {-49, 0}), "does not fit");
    // A row is copied as a whole.
    run(p.s, addHoleRowCommand(p.s.project(), p.r(), PV::Top, p.flat, {150, 150}, {200, 150}, 32, 3, {}));
    run(p.s, copyMachiningCommand(p.s.project(), p.r(), PV::Top, feature(p, p.flat, PV::Top, "u2"), {0, 64}));
    const auto row = opAs<project::HoleRow>(p, p.flat, 2);
    EXPECT_NEAR(row.u, 50, 1e-6);
    EXPECT_NEAR(row.v, 164, 1e-6);
    EXPECT_EQ(row.count, 3);
}

TEST(ProjectionMachining, MirrorAboutTheMiddleOfThePanel) {
    // 600 x 300, top view: u = X - 100, v = Y - 50.
    Panels p;
    run(p.s, addHoleCommand(p.s.project(), p.r(), PV::Top, p.flat, {150, 90}, {5, 13, false}));
    run(p.s, mirrorMachiningCommand(p.s.project(), p.r(), PV::Top, p.one(p.flat, PV::Top), ViewMirror::LeftRight));
    expectHole(opAs<domain::Hole>(p, p.flat, 1), Face::A, 550, 40);
    run(p.s, mirrorMachiningCommand(p.s.project(), p.r(), PV::Top, feature(p, p.flat, PV::Top, "u1"), ViewMirror::TopBottom));
    expectHole(opAs<domain::Hole>(p, p.flat, 2), Face::A, 50, 260);
    // Again: the panel has that hole already.
    expectRefused(mirrorMachiningCommand(p.s.project(), p.r(), PV::Top, feature(p, p.flat, PV::Top, "u1"),
                                         ViewMirror::LeftRight),
                  "coincide");
}

TEST(ProjectionMachining, MirrorOnTheAxisIsRefused) {
    Panels p;
    run(p.s, addHoleCommand(p.s.project(), p.r(), PV::Top, p.flat, {400, 90}, {5, 13, false})); // u = 300 of 600
    const auto rev = p.s.revision();
    expectRefused(mirrorMachiningCommand(p.s.project(), p.r(), PV::Top, p.one(p.flat, PV::Top), ViewMirror::LeftRight),
                  "middle line");
    EXPECT_EQ(p.s.revision(), rev);
    EXPECT_TRUE(mirrorMachiningCommand(p.s.project(), p.r(), PV::Top, p.one(p.flat, PV::Top), ViewMirror::TopBottom).ok());
    // 2 mm beside it: 298 and 302, Ø5 holes overlap.
    run(p.s, moveMachiningCommand(p.s.project(), p.r(), PV::Top, p.one(p.flat, PV::Top), {-2, 0}));
    expectRefused(mirrorMachiningCommand(p.s.project(), p.r(), PV::Top, p.one(p.flat, PV::Top), ViewMirror::LeftRight),
                  "run into");
}

TEST(ProjectionMachining, MirroredHoleRowHasExactlyMirroredHoles) {
    Panels p;
    // u = 50, 82, 114, 146, 178, v = 37.
    run(p.s, addHoleRowCommand(p.s.project(), p.r(), PV::Top, p.flat, {150, 87}, {200, 87}, 32, 5, {}));
    run(p.s, mirrorMachiningCommand(p.s.project(), p.r(), PV::Top, p.features(p.flat, PV::Top)[2], ViewMirror::LeftRight));
    const auto row = opAs<project::HoleRow>(p, p.flat, 1);
    EXPECT_NEAR(row.u, 600 - 178, 1e-6);
    EXPECT_NEAR(row.v, 37, 1e-6);
    EXPECT_EQ(row.count, 5);
    const auto f = p.features(p.flat, PV::Top);
    ASSERT_EQ(f.size(), 10u);
    const double mirrored[] = {550, 518, 486, 454, 422}; // images of the holes 1 to 5
    for (std::size_t k = 0; k < 5; ++k) EXPECT_NEAR(f[5 + 4 - k].centre.x - 100, mirrored[k], 1e-6);
    // Across its direction it keeps its places along it: v = 300 - 37.
    run(p.s, mirrorMachiningCommand(p.s.project(), p.r(), PV::Top, f[0], ViewMirror::TopBottom));
    EXPECT_NEAR(opAs<project::HoleRow>(p, p.flat, 2).u, 50, 1e-6);
    EXPECT_NEAR(opAs<project::HoleRow>(p, p.flat, 2).v, 263, 1e-6);
}

TEST(ProjectionMachining, MirrorGroovePocketAndEdgeHoles) {
    Panels p;
    run(p.s, addGrooveCommand(p.s.project(), p.r(), PV::Top, p.flat, {120, 80}, {320, 80}, {4, 8, false})); // u 20..220, v 30
    run(p.s, mirrorMachiningCommand(p.s.project(), p.r(), PV::Top, feature(p, p.flat, PV::Top, "u1"), ViewMirror::LeftRight));
    const auto g = feature(p, p.flat, PV::Top, "u2");
    EXPECT_NEAR(g.rect.min.x, 100 + 380, 1e-6);
    EXPECT_NEAR(g.rect.max.x, 100 + 580, 1e-6);
    EXPECT_NEAR(g.centre.y, 80, 1e-6);
    run(p.s, addPocketCommand(p.s.project(), p.r(), PV::Top, p.flat, {{200, 150}, {300, 190}}, {})); // u 100..200, v 100..140
    run(p.s, mirrorMachiningCommand(p.s.project(), p.r(), PV::Top, feature(p, p.flat, PV::Top, "u3"), ViewMirror::TopBottom));
    const auto k = opAs<project::RectPocket>(p, p.flat, 3);
    EXPECT_NEAR(k.u, 100, 1e-6);
    EXPECT_NEAR(k.v, 160, 1e-6);
    // A dowel hole of edge W1 (x = 0), 40 from the front: to W2, or to 260 on the same edge.
    run(p.s, addHoleCommand(p.s.project(), p.r(), PV::Left, p.flat, {-90, 309}, {8, 30, false}));
    run(p.s, mirrorMachiningCommand(p.s.project(), p.r(), PV::Top, feature(p, p.flat, PV::Top, "u5"), ViewMirror::LeftRight));
    expectHole(opAs<domain::Hole>(p, p.flat, 5), Face::W2, 40, 9);
    run(p.s, mirrorMachiningCommand(p.s.project(), p.r(), PV::Left, feature(p, p.flat, PV::Left, "u5"), ViewMirror::LeftRight));
    expectHole(opAs<domain::Hole>(p, p.flat, 6), Face::W1, 260, 9);
    expectRefused(mirrorMachiningCommand(p.s.project(), p.r(), PV::Left, feature(p, p.flat, PV::Left, "u5"),
                                         ViewMirror::TopBottom),
                  "across its thickness");
}

/// The sides of a cabinet 800 wide: left x[0,18], right x[782,800], both 700 high (part length,
/// along Z) and 400 deep (part width, along Y, the front at y = 0). Face A looks to -X, B to +X: the
/// inner faces are B of the left and A of the right side.
struct Sides {
    Panels p;
    std::string left, right;
    explicit Sides(double rightHeight = 700, double rightDepth = 400) {
        left = addPanel(p.s, 700, 400, PanelOrientation::VerticalSide, {0, 0, 0});
        right = addPanel(p.s, rightHeight, rightDepth, PanelOrientation::VerticalSide, {782, 0, 0});
        // Right view: u = Y, v = Z looks at B. A hinge hole 37 from the front at Z = 100, and shelf pins
        // at Z = 200, 232, 264.
        run(p.s, addHoleCommand(p.s.project(), p.r(), PV::Right, left, {37, 100}, {5, 13, false}));
        run(p.s, addHoleRowCommand(p.s.project(), p.r(), PV::Right, left, {37, 200}, {37, 300}, 32, 3, {5, 13, false}));
    }
    std::string part(const std::string& id) const { return p.r().model.findAssembly(domain::AssemblyId(id))->parts.front().id.str(); }
    auto plan(PV view, bool mirrored) const {
        return planMachiningCopy(p.s.project(), p.r(), view, part(left), part(right), mirrored);
    }
    auto copy(PV view, bool mirrored) const {
        return copyMachiningToCommand(p.s.project(), p.r(), view, part(left), right, mirrored);
    }
};

TEST(ProjectionMachining, MirroredPairOfSidesIsDrilledOnTheInnerFaces) {
    // The same result from every view that shows the sides.
    for (const PV view : {PV::Front, PV::Left, PV::Right, PV::Top, PV::Back}) {
        SCOPED_TRACE(toString(view));
        Sides s;
        const auto plan = s.plan(view, true);
        ASSERT_TRUE(plan.ok()) << plan.error().message;
        EXPECT_EQ(plan.value().mirrorAxis, Axis::X);
        EXPECT_EQ(plan.value().features.size(), 4u);
        run(s.p.s, s.copy(view, true));
        ASSERT_EQ(s.p.ops(s.right).size(), 2u);
        expectHole(opAs<domain::Hole>(s.p, s.right, 0), Face::A, 100, 37);
        const auto row = opAs<project::HoleRow>(s.p, s.right, 1);
        EXPECT_EQ(row.face, Face::A);
        EXPECT_EQ(row.axis, project::FaceAxis::U);
        EXPECT_NEAR(row.u, 200, 1e-6);
        EXPECT_NEAR(row.v, 37, 1e-6);
        // Seen from the front the holes go into the board from its left, inner side: x 782 .. 795.
        const auto f = feature(s.p, s.right, PV::Front, "u1");
        EXPECT_NEAR(f.rect.min.x, 782, 1e-6);
        EXPECT_NEAR(f.rect.max.x, 795, 1e-6);
        EXPECT_EQ(s.p.ops(s.left).size(), 2u);
        ASSERT_TRUE(s.p.s.undo().ok()); // one step
        EXPECT_TRUE(s.p.ops(s.right).empty());
    }
}

TEST(ProjectionMachining, NotMirroredKeepsTheFaceTurnedTheSameWay) {
    Sides s;
    run(s.p.s, s.copy(PV::Front, false));
    expectHole(opAs<domain::Hole>(s.p, s.right, 0), Face::B, 100, 37); // B looks to +X: the outer face
}

TEST(ProjectionMachining, CopyCountsFromTheLowerLeftCornerNearestToTheViewer) {
    // The right side is 720 high and 450 deep.
    {
        Sides s(720, 450);
        run(s.p.s, s.copy(PV::Front, true)); // depth from the front edge, which is nearer to the viewer
        expectHole(opAs<domain::Hole>(s.p, s.right), Face::A, 100, 37);
    }
    {
        Sides s(720, 450);
        run(s.p.s, s.copy(PV::Left, true)); // u = -Y: the left corner is the back, 400 - 37 = 363 away
        expectHole(opAs<domain::Hole>(s.p, s.right), Face::A, 100, 450 - 363);
    }
}

TEST(ProjectionMachining, MirroredCopyOntoATurnedPanel) {
    Sides s;
    // The right side turned by 180 degrees about Z, in the same place: X = 800 - x, Y = 400 - y.
    // Now B is its inner face and the part's y counts from the back.
    ASSERT_TRUE(s.p.s.execute(project::commands::setPlacement(
                                  s.right, geometry::Transform::fromAxes({-1, 0, 0}, {0, -1, 0}, {800, 400, 0}))).ok());
    run(s.p.s, s.copy(PV::Front, true));
    expectHole(opAs<domain::Hole>(s.p, s.right, 0), Face::B, 100, 363);
    EXPECT_NEAR(opAs<project::HoleRow>(s.p, s.right, 1).v, 363, 1e-6);
}

TEST(ProjectionMachining, CopyOntoAPanelWithLengthAndWidthExchanged) {
    Panels p;
    run(p.s, addHoleRowCommand(p.s.project(), p.r(), PV::Top, p.flat, {150, 90}, {200, 90}, 32, 5, {})); // u 50..178, v 40
    run(p.s, addPocketCommand(p.s.project(), p.r(), PV::Top, p.flat, {{300, 150}, {400, 190}}, {}));     // u 200..300, v 100..140
    // 300 x 600 turned by 90 degrees: X = 1400 - y, Y = 50 + x; the box is x[800,1400] y[50,350].
    const std::string turned = addPanel(p.s, 300, 600, PanelOrientation::Horizontal, {0, 0, 0});
    ASSERT_TRUE(p.s.execute(project::commands::setPlacement(
                                turned, geometry::Transform::fromAxes({0, 1, 0}, {-1, 0, 0}, {1400, 50, 300}))).ok());
    const std::string from = p.r().model.findAssembly(domain::AssemblyId(p.flat))->parts.front().id.str();
    run(p.s, copyMachiningToCommand(p.s.project(), p.r(), PV::Top, from, turned, false));
    // 50 .. 178 from the left: y = 600 - 50 .. 600 - 178; 40 from below: x = 40.
    const auto row = opAs<project::HoleRow>(p, turned, 0);
    EXPECT_EQ(row.axis, project::FaceAxis::V);
    EXPECT_NEAR(row.u, 40, 1e-6);
    EXPECT_NEAR(row.v, 422, 1e-6);
    const auto k = opAs<project::RectPocket>(p, turned, 1);
    EXPECT_NEAR(k.u, 100, 1e-6);
    EXPECT_NEAR(k.v, 300, 1e-6); // 600 - 300
    EXPECT_NEAR(k.sizeU, 40, 1e-6);
    EXPECT_NEAR(k.sizeV, 100, 1e-6);
}

TEST(ProjectionMachining, PairOfDoorsAndEdgeMachiningAndGrooves) {
    Panels p;
    // Two fronts 600 x 400 side by side: x[1000,1600] and x[1603,2203]. A hinge cup in the back of the
    // left one, 22.5 from its left (hinge) edge and 100 up: B (22.5, 100).
    const std::string door = addPanel(p.s, 600, 400, PanelOrientation::VerticalFront, {1603, 20, 30});
    run(p.s, addHoleCommand(p.s.project(), p.r(), PV::Back, p.front, {-1022.5, 130}, {35, 13, false}));
    // A groove over the whole length, 20 from the top, and a dowel in the left edge W1, 60 up.
    run(p.s, addGrooveCommand(p.s.project(), p.r(), PV::Back, p.front, {-1500, 410}, {-1100, 410}, {4, 8, true}));
    run(p.s, addHoleCommand(p.s.project(), p.r(), PV::Left, p.front, {-29, 90}, {8, 30, false}));
    const std::string from = p.r().model.findAssembly(domain::AssemblyId(p.front))->parts.front().id.str();
    run(p.s, copyMachiningToCommand(p.s.project(), p.r(), PV::Front, from, door, true));
    ASSERT_EQ(p.ops(door).size(), 3u);
    expectHole(opAs<domain::Hole>(p, door, 0), Face::B, 577.5, 100); // hinges on the right
    const auto g = opAs<project::PanelGroove>(p, door, 1);
    EXPECT_EQ(g.face, Face::B);
    EXPECT_TRUE(g.fullLength);
    EXPECT_TRUE(g.fromFarEdge);
    EXPECT_NEAR(g.offset, 20, 1e-6);
    expectHole(opAs<domain::Hole>(p, door, 2), Face::W2, 60, 9); // the outer edge of the right door
}

TEST(ProjectionMachining, CopyMachiningToRefusalsAndRepeats) {
    Sides s;
    run(s.p.s, s.copy(PV::Front, true));
    // Everything is there now.
    EXPECT_EQ(s.plan(PV::Front, true).value().alreadyThere, 2);
    expectRefused(s.copy(PV::Front, true), "already has all");
    // One more hole on the left: only that one is added.
    run(s.p.s, addHoleCommand(s.p.s.project(), s.p.r(), PV::Right, s.left, {300, 600}, {8, 13, false}));
    run(s.p.s, s.copy(PV::Front, true));
    ASSERT_EQ(s.p.ops(s.right).size(), 3u);
    expectHole(opAs<domain::Hole>(s.p, s.right, 2), Face::A, 600, 300);
    EXPECT_EQ(s.p.ops(s.right)[2].id, "u3");

    // A target only 250 deep: the hole 300 from the front is the first that does not fit.
    Sides narrow(700, 250);
    run(narrow.p.s, addHoleCommand(narrow.p.s.project(), narrow.p.r(), PV::Right, narrow.left, {300, 600}, {8, 13, false}));
    const auto rev = narrow.p.s.revision();
    expectRefused(narrow.copy(PV::Front, true), "The hole Ø8 at (600, 300) does not fit on face A");
    EXPECT_EQ(narrow.p.s.revision(), rev);

    // A shelf shows an edge where the side shows its board face.
    expectRefused(copyMachiningToCommand(s.p.s.project(), s.p.r(), PV::Front, s.part(s.left), s.p.flat, false), "an edge");
    expectRefused(copyMachiningToCommand(s.p.s.project(), s.p.r(), PV::Front, s.part(s.left), s.left, true), "another panel");
    expectRefused(copyMachiningToCommand(s.p.s.project(), s.p.r(), PV::Front, s.part(s.p.flat), s.right, true),
                  "no machining of its own");
    // Another hole in the way: Ø10 at the place of the Ø5 one.
    Sides taken;
    run(taken.p.s, addHoleCommand(taken.p.s.project(), taken.p.r(), PV::Left, taken.right, {-37, 100}, {10, 13, false}));
    expectRefused(taken.copy(PV::Front, true), "run into");
}

TEST(ProjectionMachining, CopyMachiningBetweenSidesOfACabinet) {
    Session s;
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet, TemplateSize{800, 820, 560}).ok());
    const std::string cab = s.project().items.front().id();
    std::string left, right;
    for (const auto& part : s.resolved()->model.assemblies.front().parts) {
        if (part.role != domain::PartRole::Side) continue;
        (left.empty() ? left : right) = part.id.str();
    }
    ASSERT_FALSE(right.empty());
    // One hole more on the inner face of the left side: 200 from the front, 400 up.
    run(s, convertAndEditCommand(s.project(), cab, left, [](const project::Project& prj, const project::Resolved& r, const std::string& id)
                                     -> core::Result<project::Command> {
        auto plan = addHoleCommand(prj, r, PV::Right, id, {200, 400}, {6, 11, false});
        if (!plan) return plan.error();
        return plan.value().command;
    }));
    const auto plan = planMachiningCopy(s.project(), *s.resolved(), PV::Front, left, right, true);
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    ASSERT_EQ(plan.value().operations.size(), 1u); // the construction holes are a mirrored pair already
    EXPECT_GT(plan.value().alreadyThere, 0);
    ASSERT_EQ(plan.value().features.size(), 1u);
    // Seen from the front: 400 up, 11 deep into the right side from x = 782.
    EXPECT_NEAR(plan.value().features[0].rect.min.x, 782, 1e-6);
    EXPECT_NEAR(plan.value().features[0].rect.max.x, 793, 1e-6);
    EXPECT_NEAR(plan.value().features[0].centre.y, 400, 1e-6);
}

} // namespace
} // namespace fos::app::test
