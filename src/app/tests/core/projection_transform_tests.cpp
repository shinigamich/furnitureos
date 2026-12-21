// SPDX-License-Identifier: AGPL-3.0-only
// Projections view transform tools: array, rotate, align, distribute, move by points. Expectations
// are hand-computed in comments.
#include "fos/app/panel_tools.hpp"
#include "fos/app/projection_transform.hpp"
#include "fos/app/templates.hpp"
#include "test_support.hpp"

#include "fos/furniture/panel.hpp"

#include <limits>

namespace fos::app::test {
namespace {

using furniture::PanelOrientation;
using geometry::Vec2;
using geometry::Vec3;
using PV = ProjectionView;

std::string addPanel(Session& s, double length, double width, Vec3 origin) {
    AddPanelRequest r;
    r.length = length;
    r.width = width;
    r.orientation = PanelOrientation::Horizontal;
    r.materialId = project::defaults::kParticleboard18;
    const auto id = applyAddPanel(s, r);
    EXPECT_TRUE(id.ok());
    EXPECT_TRUE(s.execute(project::commands::setPlacement(id.value(), geometry::Transform::translation(origin))).ok());
    return id.value();
}

geometry::Aabb box(const Session& s, const std::string& id) {
    const auto b = itemBounds(*s.resolved(), id);
    EXPECT_TRUE(b.has_value()) << id;
    return b.value_or(geometry::Aabb{});
}

void expectBox(const geometry::Aabb& b, Vec3 min, Vec3 max) {
    EXPECT_NEAR(b.min.x, min.x, 1e-6);
    EXPECT_NEAR(b.min.y, min.y, 1e-6);
    EXPECT_NEAR(b.min.z, min.z, 1e-6);
    EXPECT_NEAR(b.max.x, max.x, 1e-6);
    EXPECT_NEAR(b.max.y, max.y, 1e-6);
    EXPECT_NEAR(b.max.z, max.z, 1e-6);
}

/// Horizontal panel 800 x 400 x 18 with its box [100,900] x [50,450] x [300,318].
struct One {
    Session s;
    std::string id;
    One() {
        s.newProject();
        id = addPanel(s, 800, 400, {100, 50, 300});
    }
};

core::Result<void> run(Session& s, const core::Result<project::Command>& c) {
    if (!c) return c.error();
    return s.execute(c.value());
}

TEST(ProjectionTransform, ArrayInFrontMakesCopiesAtTheStep) {
    One f;
    const std::size_t before = f.s.project().items.size();
    auto plan = arrayInViewCommand(f.s.project(), PV::Front, {f.id}, 3, {400, 0});
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    ASSERT_EQ(plan.value().newIds.size(), 3u);
    ASSERT_TRUE(f.s.execute(plan.value().command).ok());
    EXPECT_EQ(f.s.project().items.size(), before + 3);
    expectBox(box(f.s, f.id), {100, 50, 300}, {900, 450, 318});
    for (int k = 1; k <= 3; ++k)
        expectBox(box(f.s, plan.value().newIds[static_cast<std::size_t>(k - 1)]), {100.0 + 400 * k, 50, 300},
                  {900.0 + 400 * k, 450, 318});
    ASSERT_TRUE(f.s.undo().ok());  // one undo step removes all copies
    EXPECT_EQ(f.s.project().items.size(), before);
}

TEST(ProjectionTransform, ArrayStepFollowsTheViewAxes) {
    One f;
    // Left view: u = -Y, so a step of (100, 50) is dy = -100, dz = +50.
    auto plan = arrayInViewCommand(f.s.project(), PV::Left, {f.id}, 1, {100, 50});
    ASSERT_TRUE(plan.ok());
    ASSERT_TRUE(f.s.execute(plan.value().command).ok());
    expectBox(box(f.s, plan.value().newIds[0]), {100, -50, 350}, {900, 350, 368});
    EXPECT_FALSE(arrayInViewCommand(f.s.project(), PV::Front, {f.id}, 0, {1, 0}).ok());
    EXPECT_FALSE(arrayInViewCommand(f.s.project(), PV::Front, {f.id}, 2, {0, 0}).ok());
    EXPECT_FALSE(arrayInViewCommand(f.s.project(), PV::Front, {f.id}, 2, {std::numeric_limits<double>::quiet_NaN(), 0}).ok());
}

TEST(ProjectionTransform, ArrayBetweenSpreadsCopiesOverTheDistance) {
    One f;
    // Top view: v = +Y; 300 mm over 3 copies = 100 mm each, the last copy at +300.
    auto plan = arrayBetweenCommand(f.s.project(), PV::Top, {f.id}, {0, 300}, 3);
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    ASSERT_TRUE(f.s.execute(plan.value().command).ok());
    ASSERT_EQ(plan.value().newIds.size(), 3u);
    for (int k = 1; k <= 3; ++k)
        expectBox(box(f.s, plan.value().newIds[static_cast<std::size_t>(k - 1)]), {100, 50.0 + 100 * k, 300},
                  {900, 450.0 + 100 * k, 318});
    EXPECT_FALSE(arrayBetweenCommand(f.s.project(), PV::Top, {f.id}, {0, 300}, 0).ok());
}

TEST(ProjectionTransform, RotateInFrontIsCounterClockwiseAsSeen) {
    One f;
    // Front: u = x, v = z. About the view point (0, 0) a quarter turn CCW maps (u, v) -> (-v, u):
    // u range [100,900] x v range [300,318] -> u [-318,-300], v [100,900]; y unchanged.
    ASSERT_TRUE(run(f.s, rotateInViewCommand(f.s.project(), *f.s.resolved(), PV::Front, {f.id}, {0, 0}, 1)).ok());
    expectBox(box(f.s, f.id), {-318, 50, 100}, {-300, 450, 900});
    ASSERT_TRUE(f.s.undo().ok());
    expectBox(box(f.s, f.id), {100, 50, 300}, {900, 450, 318});
    // Three quarter turns = one clockwise: (u, v) -> (v, -u): u [300,318], v [-900,-100].
    ASSERT_TRUE(run(f.s, rotateInViewCommand(f.s.project(), *f.s.resolved(), PV::Front, {f.id}, {0, 0}, -1)).ok());
    expectBox(box(f.s, f.id), {300, 50, -900}, {318, 450, -100});
}

TEST(ProjectionTransform, RotateInTopAboutACentre) {
    One f;
    // Top: u = x, v = y; centre (100, 50), CCW 90: (u, v) -> (c.u - (v - c.v), c.v + (u - c.u)).
    // Box x [100,900] y [50,450] -> x [100-400, 100-0] = [-300,100], y [50, 50+800] = [50,850].
    ASSERT_TRUE(run(f.s, rotateInViewCommand(f.s.project(), *f.s.resolved(), PV::Top, {f.id}, {100, 50}, 1)).ok());
    expectBox(box(f.s, f.id), {-300, 50, 300}, {100, 850, 318});
    ASSERT_TRUE(f.s.undo().ok());
    // Half turn in Bottom view about (100, 50)-view = project (100, -50): x -> 200 - x, y -> -100 - y.
    ASSERT_TRUE(run(f.s, rotateInViewCommand(f.s.project(), *f.s.resolved(), PV::Bottom, {f.id}, {100, 50}, 2)).ok());
    expectBox(box(f.s, f.id), {-700, -550, 300}, {100, -150, 318});
}

TEST(ProjectionTransform, RotateRefusals) {
    One f;
    const auto& res = *f.s.resolved();
    const auto deg45 = rotateInViewDegreesCommand(f.s.project(), res, PV::Front, {f.id}, {0, 0}, 45);
    ASSERT_FALSE(deg45.ok());
    EXPECT_NE(deg45.error().message.find("quarter"), std::string::npos);
    EXPECT_TRUE(rotateInViewDegreesCommand(f.s.project(), res, PV::Front, {f.id}, {0, 0}, -90).ok());
    EXPECT_FALSE(rotateInViewCommand(f.s.project(), res, PV::Front, {f.id}, {0, 0}, 4).ok());
    EXPECT_FALSE(rotateInViewCommand(f.s.project(), res, PV::Front, {"nope"}, {0, 0}, 1).ok());
    // A cabinet may turn in the Top view (about Z) but not in Front (about Y).
    Session c;
    ASSERT_TRUE(c.newFromTemplate(TemplateKind::BaseCabinet, TemplateSize{800, 820, 560}).ok());
    const std::string cab = c.project().items.front().id();
    EXPECT_TRUE(rotateInViewCommand(c.project(), *c.resolved(), PV::Top, {cab}, {0, 0}, 1).ok());
    const auto refused = rotateInViewCommand(c.project(), *c.resolved(), PV::Front, {cab}, {0, 0}, 1);
    ASSERT_FALSE(refused.ok());
    EXPECT_NE(refused.error().message.find("cabinet"), std::string::npos);
}

TEST(ProjectionTransform, AlignRightEdgesInFront) {
    One f;
    const std::string b = addPanel(f.s, 500, 300, {0, 200, 600});  // box x [0,500]
    ASSERT_TRUE(run(f.s, alignInViewCommand(f.s.project(), *f.s.resolved(), PV::Front, {f.id, b}, ViewAlign::Right)).ok());
    expectBox(box(f.s, f.id), {100, 50, 300}, {900, 450, 318});  // reference unchanged
    expectBox(box(f.s, b), {400, 200, 600}, {900, 500, 618});    // right edge u = 900
    ASSERT_TRUE(f.s.undo().ok());
    expectBox(box(f.s, b), {0, 200, 600}, {500, 500, 618});
}

TEST(ProjectionTransform, AlignRightInLeftViewUsesTheDepthAxis) {
    One f;
    const std::string b = addPanel(f.s, 500, 300, {0, 200, 600});  // y [200,500]
    // Left view u = -Y: the RIGHT edge (u max) is the smallest y. A's right edge is y = 50.
    ASSERT_TRUE(run(f.s, alignInViewCommand(f.s.project(), *f.s.resolved(), PV::Left, {f.id, b}, ViewAlign::Right)).ok());
    expectBox(box(f.s, b), {0, 50, 600}, {500, 350, 618});
    expectBox(box(f.s, f.id), {100, 50, 300}, {900, 450, 318});
}

TEST(ProjectionTransform, AlignTopCentreAndToAValue) {
    One f;
    const std::string b = addPanel(f.s, 500, 300, {0, 200, 600});  // z [600,618]
    // Top edges in Back view (v = z) to the first: b moves down by 300.
    ASSERT_TRUE(run(f.s, alignInViewCommand(f.s.project(), *f.s.resolved(), PV::Back, {f.id, b}, ViewAlign::Top)).ok());
    expectBox(box(f.s, b), {0, 200, 300}, {500, 500, 318});
    // Horizontal centres (u centre line) to u = 1000 in Front: both move, centre x = 1000.
    ASSERT_TRUE(run(f.s, alignInViewCommand(f.s.project(), *f.s.resolved(), PV::Front, {f.id, b}, ViewAlign::CentreH,
                                            AlignToValue{1000})).ok());
    expectBox(box(f.s, f.id), {600, 50, 300}, {1400, 450, 318});
    expectBox(box(f.s, b), {750, 200, 300}, {1250, 500, 318});
    // Vertical centres (v centre line) to v = 0 in Top view: y centres go to 0.
    ASSERT_TRUE(run(f.s, alignInViewCommand(f.s.project(), *f.s.resolved(), PV::Top, {b}, ViewAlign::CentreV,
                                            AlignToValue{0})).ok());
    expectBox(box(f.s, b), {750, -150, 300}, {1250, 150, 318});
    // Refusals: one item without a value reference, unknown id, non-finite value.
    EXPECT_FALSE(alignInViewCommand(f.s.project(), *f.s.resolved(), PV::Front, {b}, ViewAlign::Left).ok());
    EXPECT_FALSE(alignInViewCommand(f.s.project(), *f.s.resolved(), PV::Front, {"nope", b}, ViewAlign::Left).ok());
    EXPECT_FALSE(alignInViewCommand(f.s.project(), *f.s.resolved(), PV::Front, {b}, ViewAlign::Left,
                                    AlignToValue{std::numeric_limits<double>::infinity()}).ok());
}

TEST(ProjectionTransform, DistributeAlongUAndV) {
    Session s;
    s.newProject();
    const std::string a = addPanel(s, 100, 100, {0, 0, 0});
    const std::string b = addPanel(s, 100, 100, {150, 0, 200});
    const std::string c = addPanel(s, 100, 100, {1000, 0, 900});
    // Front along u: first [0,100], last [1000,1100], gap (1100 - 300) / 2 = 400 -> b at 500.
    ASSERT_TRUE(run(s, distributeInViewCommand(s.project(), *s.resolved(), PV::Front, {a, b, c}, true)).ok());
    expectBox(box(s, b), {500, 0, 200}, {600, 100, 218});
    expectBox(box(s, a), {0, 0, 0}, {100, 100, 18});
    ASSERT_TRUE(s.undo().ok());
    // Back view along v (z): z 0..18, 900..918, gap (918 - 54) / 2 = 432 -> b min z = 18 + 432 = 450.
    ASSERT_TRUE(run(s, distributeInViewCommand(s.project(), *s.resolved(), PV::Back, {a, b, c}, false)).ok());
    expectBox(box(s, b), {150, 0, 450}, {250, 100, 468});
    EXPECT_FALSE(distributeInViewCommand(s.project(), *s.resolved(), PV::Front, {a, b}, true).ok());
}

TEST(ProjectionTransform, MoveAndCopyByPoints) {
    One f;
    // Left view: base (0, 0) -> target (-100, 50): u = -y so dy = +100, dz = +50.
    auto plan = moveByPointsCommand(f.s.project(), PV::Left, {f.id}, {0, 0}, {-100, 50}, false);
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    ASSERT_TRUE(f.s.execute(plan.value().command).ok());
    expectBox(box(f.s, f.id), {100, 150, 350}, {900, 550, 368});
    ASSERT_TRUE(f.s.undo().ok());
    expectBox(box(f.s, f.id), {100, 50, 300}, {900, 450, 318});
    // Copy in Front from (100, 300) to (1100, 300): +1000 in x.
    plan = moveByPointsCommand(f.s.project(), PV::Front, {f.id}, {100, 300}, {1100, 300}, true);
    ASSERT_TRUE(plan.ok());
    ASSERT_EQ(plan.value().newIds.size(), 1u);
    const std::size_t before = f.s.project().items.size();
    ASSERT_TRUE(f.s.execute(plan.value().command).ok());
    EXPECT_EQ(f.s.project().items.size(), before + 1);
    expectBox(box(f.s, plan.value().newIds[0]), {1100, 50, 300}, {1900, 450, 318});
    expectBox(box(f.s, f.id), {100, 50, 300}, {900, 450, 318});
    ASSERT_TRUE(f.s.undo().ok());
    EXPECT_EQ(f.s.project().items.size(), before);
    EXPECT_FALSE(moveByPointsCommand(f.s.project(), PV::Front, {f.id}, {5, 5}, {5, 5}, false).ok());
    EXPECT_FALSE(moveByPointsCommand(f.s.project(), PV::Front, {f.id}, {0, 0},
                                     {std::numeric_limits<double>::infinity(), 0}, true).ok());
}

} // namespace
} // namespace fos::app::test
