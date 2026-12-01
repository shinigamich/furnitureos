// SPDX-License-Identifier: AGPL-3.0-only
// View-model of the panel properties / machining editors (fos/app/panel_ops_rows.hpp).
#include "fos/app/panel_ops_rows.hpp"
#include "fos/app/session.hpp"
#include "test_support.hpp"

#include "fos/furniture/panel.hpp"

namespace fos::app::test {
namespace {

using domain::Face;
using project::PanelOperation;

project::Item panelItem(const std::string& id, double length) {
    project::PanelItem p;
    p.id = domain::AssemblyId(id);
    p.placement = geometry::Transform::identity();
    p.panel = furniture::makePanel(domain::PartId(id + "/panel"), "Panel " + id,
                                   domain::MaterialId(project::defaults::kParticleboard18));
    EXPECT_TRUE(p.panel.parameters.setValue(furniture::panel_param::kLength, length).ok());
    project::Item item;
    item.definition = std::move(p);
    return item;
}

} // namespace

TEST(PanelOpsRows, SummariesAndRows) {
    project::HoleRow row; // (37, 37), pitch 32
    row.count = 3;
    project::PanelGroove g; // B, full length along u, 20 from the near edge, 4 x 8
    project::RectPocket k;
    k.through = true;
    const std::vector<PanelOperation> ops = {{"u1", domain::Hole{Face::A, 37, 37, 5, 13, false}, "pin"},
                                             {"u2", row, ""}, {"u3", g, ""}, {"u4", k, ""}};
    const auto rows = panelOpRows(ops);
    ASSERT_EQ(rows.size(), 4u);
    EXPECT_EQ(rows[0].summary, QStringLiteral("Ø5 × 13 at (37, 37)"));
    EXPECT_EQ(rows[0].note, QStringLiteral("pin"));
    EXPECT_EQ(rows[1].summary, QStringLiteral("3 × Ø5 × 13, pitch 32 along u from (37, 37)"));
    EXPECT_EQ(rows[2].summary, QStringLiteral("4 × 8, full length along u, 20 from the near edge"));
    EXPECT_EQ(rows[2].face, QStringLiteral("B (bottom)"));
    EXPECT_EQ(rows[3].kind, QStringLiteral("Cut-out"));
}

// Groove along u measured 20 from the far edge of a 600 x 300 face: centre v = 280; moving its
// anchor to (100, 250) sets offset = 300 - 250 = 50 and shifts a partial 10..60 groove to 100..150.
TEST(PanelOpsRows, AnchorsAndMoves) {
    const geometry::Vec2 e{600, 300};
    project::PanelGroove g;
    g.fromFarEdge = true;
    g.fullLength = false;
    g.start = 10;
    g.end = 60;
    PanelOperation op{"g", g, ""};
    EXPECT_EQ(panelOpAnchor(op, e), (geometry::Vec2{10, 280}));
    movePanelOp(op, {100, 250}, e);
    const auto& moved = std::get<project::PanelGroove>(op.shape);
    EXPECT_DOUBLE_EQ(moved.offset, 50);
    EXPECT_DOUBLE_EQ(moved.start, 100);
    EXPECT_DOUBLE_EQ(moved.end, 150);
    EXPECT_EQ(panelOpAnchor(op, e), (geometry::Vec2{100, 250}));

    const auto added = newPanelOp(PanelOpKind::Pocket, {op}, Face::A, {300, 150}, e);
    EXPECT_EQ(added.id, "u1");
    EXPECT_EQ(panelOpAnchor(added, e), (geometry::Vec2{300, 150}));
    EXPECT_EQ(snapToGrid({101.4, 33.6}, 32, e), (geometry::Vec2{96, 32}));
    EXPECT_EQ(snapToGrid({-5, 400}, 1, e), (geometry::Vec2{0, 300}));
}

// 600 x 300 into 640 x 340 with margin 20: scale = min(600/600, 300/300) = 1, offset x = 20,
// y of v = 0 at (340 + 300) / 2 = 320; (600, 300) -> (620, 20); round trip exact.
TEST(PanelOpsRows, PreviewMapping) {
    const auto m = fitPreview(600, 300, 640, 340, 20);
    EXPECT_DOUBLE_EQ(m.scale, 1);
    EXPECT_EQ(m.toView({600, 300}), (geometry::Vec2{620, 20}));
    EXPECT_EQ(m.toFace({620, 20}), (geometry::Vec2{600, 300}));
}

TEST(PanelOpsRows, PreviewSizesAndCopyTargets) {
    Session s;
    project::Item a = panelItem("p1", 600), b = panelItem("p2", 600), c = panelItem("p3", 500);
    a.panel()->panel.edges[static_cast<std::size_t>(domain::EdgeSide::W1)] = domain::EdgeBandId(project::defaults::kAbs2);
    a.panel()->operations = {{"u1", domain::Hole{Face::B, 100, 50, 8, 10, false}, ""},
                             {"u2", domain::Hole{Face::W2, 150, 9, 8, 30, false}, ""},
                             {"u3", project::PanelGroove{}, ""}};
    for (auto* item : {&a, &b, &c}) ASSERT_TRUE(s.execute(project::commands::addItem(*item)));
    ASSERT_NE(s.resolved(), nullptr);
    const domain::Part* part = panelItemPart(s.project(), *s.resolved(), "p1");
    ASSERT_NE(part, nullptr);

    // Face A view: the B hole is hidden, the W2 hole an edge mark 146..154, the B groove hidden.
    const PanelPreview pv = panelPreview(*part, Face::A);
    ASSERT_EQ(pv.circles.size(), 1u);
    EXPECT_TRUE(pv.circles[0].hidden);
    EXPECT_TRUE(pv.circles[0].user);
    ASSERT_EQ(pv.edgeMarks.size(), 1u);
    EXPECT_DOUBLE_EQ(pv.edgeMarks[0].from, 146);
    EXPECT_DOUBLE_EQ(pv.edgeMarks[0].to, 154);
    ASSERT_EQ(pv.polygons.size(), 1u);
    EXPECT_TRUE(pv.polygons[0].hidden);
    EXPECT_FALSE(panelPreview(*part, Face::B).circles[0].hidden);

    // 2 mm ABS on W1 shortens the cut length: 600 - 2 = 598 (domain::cutSize).
    const PanelSizeFacts f = panelSizeFacts(*part, s.resolved()->model);
    EXPECT_DOUBLE_EQ(f.cutLength, 598);
    EXPECT_EQ(f.finishedText, QStringLiteral("600 × 300 × 18 mm"));
    EXPECT_EQ(f.cutText, QStringLiteral("598 × 300 mm"));

    EXPECT_EQ(sameSizePanels(s.project(), *s.resolved(), "p1"), std::vector<std::string>{"p2"});
}

} // namespace fos::app::test
