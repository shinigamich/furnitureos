// SPDX-License-Identifier: AGPL-3.0-only
// "Panel into an opening": the opening around a click and the panels filling it. Scene (mm):
// a carcass 600 wide, 400 deep, 700 high from 18 mm boards: sides x [0,18] / [582,600], bottom
// z [0,18], top z [682,700], both between the sides (x [18,582]).
#include "fos/app/panel_tools.hpp"
#include "fos/app/projection_fill.hpp"
#include "fos/project/group.hpp"
#include "fos/project/group_commands.hpp"
#include "test_support.hpp"

namespace fos::app::test {
namespace {

using furniture::PanelOrientation;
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

struct Carcass {
    Session s;
    std::string left, right, bottom, top;
    explicit Carcass(double topDepth = 400, bool withTop = true) {
        s.newProject();
        left = addPanel(s, 700, 400, PanelOrientation::VerticalSide, {0, 0, 0});
        right = addPanel(s, 700, 400, PanelOrientation::VerticalSide, {582, 0, 0});
        bottom = addPanel(s, 564, topDepth, PanelOrientation::Horizontal, {18, 0, 0});
        if (withTop) top = addPanel(s, 564, topDepth, PanelOrientation::Horizontal, {18, 0, 682});
    }
    core::Result<FillPlan> fill(const FillOptions& o, PV view = PV::Front, Vec2 p = {300, 350}) {
        return fillOpeningCommand(s.project(), *s.resolved(), view, p, o);
    }
    geometry::Aabb box(const std::string& id) const { return *itemBounds(*s.resolved(), id); }
};

void expectBox(const geometry::Aabb& b, Vec3 min, Vec3 max) {
    EXPECT_NEAR(b.min.x, min.x, 1e-6);
    EXPECT_NEAR(b.min.y, min.y, 1e-6);
    EXPECT_NEAR(b.min.z, min.z, 1e-6);
    EXPECT_NEAR(b.max.x, max.x, 1e-6);
    EXPECT_NEAR(b.max.y, max.y, 1e-6);
    EXPECT_NEAR(b.max.z, max.z, 1e-6);
}

TEST(ProjectionFill, OpeningAndDimensions) {
    Carcass c;
    const auto proj = projectParts(c.s, PV::Front);
    const auto o = openingAt(proj, {300, 350});
    ASSERT_TRUE(o.ok()) << o.error().message;
    EXPECT_NEAR(o.value().rect.min.x, 18, 1e-6);
    EXPECT_NEAR(o.value().rect.max.x, 582, 1e-6);
    EXPECT_NEAR(o.value().rect.min.y, 18, 1e-6);
    EXPECT_NEAR(o.value().rect.max.y, 682, 1e-6);
    EXPECT_EQ(o.value().itemIds[0], c.left);
    EXPECT_EQ(o.value().itemIds[3], c.top);
    const auto d = openingDimensions(proj, {300, 350});
    ASSERT_TRUE(d.ok());
    EXPECT_NEAR(d.value().width, 564, 1e-6);
    EXPECT_NEAR(d.value().height, 664, 1e-6);
    EXPECT_NEAR(d.value().depth, 400, 1e-6);
}

TEST(ProjectionFill, ShelfBetweenSidesGetsClearWidthAndSidesDepth) {
    Carcass c;
    auto p = c.fill({});
    ASSERT_TRUE(p.ok()) << p.error().message;
    ASSERT_TRUE(c.s.execute(p.value().command).ok());
    ASSERT_EQ(p.value().newItemIds.size(), 1u);
    // Centred in the 664 mm height: z = 18 + (664 - 18) / 2 = 341.
    expectBox(c.box(p.value().newItemIds[0]), {18, 0, 341}, {582, 400, 359});
}

TEST(ProjectionFill, ShelfDepthIsTheCommonDepthOfTheBoundingParts) {
    Carcass c(300);  // top and bottom only 300 deep
    auto p = c.fill({});
    ASSERT_TRUE(p.ok()) << p.error().message;
    ASSERT_TRUE(c.s.execute(p.value().command).ok());
    expectBox(c.box(p.value().newItemIds[0]), {18, 0, 341}, {582, 300, 359});
}

TEST(ProjectionFill, PartitionBetweenTopAndBottom) {
    Carcass c;
    FillOptions o;
    o.orientation = FillOrientation::Vertical;
    auto p = c.fill(o);
    ASSERT_TRUE(p.ok()) << p.error().message;
    ASSERT_TRUE(c.s.execute(p.value().command).ok());
    // x = 18 + (564 - 18) / 2 = 291.
    expectBox(c.box(p.value().newItemIds[0]), {291, 0, 18}, {309, 400, 682});
}

TEST(ProjectionFill, ThreeShelvesAreEvenlySpaced) {
    Carcass c;
    FillOptions o;
    o.count = 3;
    auto p = c.fill(o);
    ASSERT_TRUE(p.ok()) << p.error().message;
    ASSERT_TRUE(c.s.execute(p.value().command).ok());
    ASSERT_EQ(p.value().newItemIds.size(), 3u);
    EXPECT_NEAR(p.value().gap, (664.0 - 54.0) / 4, 1e-9);  // 152.5
    const double z[3] = {170.5, 341, 511.5};
    for (int i = 0; i < 3; ++i) expectBox(c.box(p.value().newItemIds[i]), {18, 0, z[i]}, {582, 400, z[i] + 18});
}

TEST(ProjectionFill, SetbacksAndClearanceShortenThePanel) {
    Carcass c;
    FillOptions o;
    o.frontSetback = 20;
    o.backSetback = 10;
    o.sideClearance = 1;
    auto p = c.fill(o);
    ASSERT_TRUE(p.ok()) << p.error().message;
    ASSERT_TRUE(c.s.execute(p.value().command).ok());
    expectBox(c.box(p.value().newItemIds[0]), {19, 20, 341}, {581, 390, 359});
}

TEST(ProjectionFill, FrontalPanelIsFaceOnToTheFrontView) {
    Carcass c;
    FillOptions o;
    o.orientation = FillOrientation::Frontal;
    auto p = c.fill(o);
    ASSERT_TRUE(p.ok()) << p.error().message;
    ASSERT_TRUE(c.s.execute(p.value().command).ok());
    // Thickness along Y centred in the 400 deep opening: y = (400 - 18) / 2 = 191.
    expectBox(c.box(p.value().newItemIds[0]), {18, 191, 18}, {582, 209, 682});
}

TEST(ProjectionFill, OpenOpeningIsRefused) {
    Carcass c(400, false);
    const auto steps = c.s.document().undoCount();
    const auto p = c.fill({});
    ASSERT_FALSE(p.ok());
    EXPECT_NE(p.error().message.find("open at the top"), std::string::npos) << p.error().message;
    EXPECT_EQ(c.s.document().undoCount(), steps);
    EXPECT_FALSE(openingDimensions(projectParts(c.s, PV::Front), {300, 350}).ok());
}

TEST(ProjectionFill, TooThinOpeningIsRefused) {
    Session s;
    s.newProject();
    addPanel(s, 700, 400, PanelOrientation::VerticalSide, {0, 0, 0});
    addPanel(s, 700, 400, PanelOrientation::VerticalSide, {28, 0, 0});  // clear width 10
    addPanel(s, 10, 400, PanelOrientation::Horizontal, {18, 0, 0});
    addPanel(s, 10, 400, PanelOrientation::Horizontal, {18, 0, 682});
    FillOptions o;
    o.orientation = FillOrientation::Vertical;
    const auto p = fillOpeningCommand(s.project(), *s.resolved(), PV::Front, {23, 350}, o);
    ASSERT_FALSE(p.ok());
    EXPECT_NE(p.error().message.find("thinner"), std::string::npos) << p.error().message;
    o.orientation = FillOrientation::Horizontal;  // a shelf fits
    EXPECT_TRUE(fillOpeningCommand(s.project(), *s.resolved(), PV::Front, {23, 350}, o).ok());
}

TEST(ProjectionFill, InvalidOptionsAreRefused) {
    Carcass c;
    FillOptions o;
    o.count = 0;
    EXPECT_FALSE(c.fill(o).ok());
    o = {};
    o.frontSetback = std::numeric_limits<double>::quiet_NaN();
    EXPECT_FALSE(c.fill(o).ok());
    o = {};
    EXPECT_FALSE(c.fill(o, PV::Front, {std::numeric_limits<double>::infinity(), 0}).ok());
    o.count = 40;  // 40 x 18 > 664
    EXPECT_FALSE(c.fill(o).ok());
    o = {};
    o.materialId = "no.such.material";
    EXPECT_EQ(c.fill(o).error().code, core::ErrorCode::NotFound);
}

TEST(ProjectionFill, GroupMembershipIsKept) {
    Carcass c;
    ASSERT_TRUE(c.s.execute(project::commands::createGroup({c.left, c.right, c.bottom, c.top}, "carcass", "Carcass"))
                    .ok());
    FillOptions o;
    o.count = 2;
    auto p = c.fill(o);
    ASSERT_TRUE(p.ok()) << p.error().message;
    EXPECT_EQ(p.value().groupId, "carcass");
    ASSERT_TRUE(c.s.execute(p.value().command).ok());
    for (const auto& id : p.value().newItemIds) EXPECT_EQ(project::parentGroupOf(c.s.project(), id), "carcass");
}

TEST(ProjectionFill, OneUndoStep) {
    Carcass c;
    FillOptions o;
    o.count = 3;
    auto p = c.fill(o);
    ASSERT_TRUE(p.ok());
    const auto items = c.s.project().items.size();
    const auto steps = c.s.document().undoCount();
    ASSERT_TRUE(c.s.execute(p.value().command).ok());
    EXPECT_EQ(c.s.document().undoCount(), steps + 1);
    EXPECT_EQ(c.s.project().items.size(), items + 3);
    ASSERT_TRUE(c.s.undo().ok());
    EXPECT_EQ(c.s.project().items.size(), items);
}

} // namespace
} // namespace fos::app::test
