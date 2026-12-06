// SPDX-License-Identifier: AGPL-3.0-only
// Group / ungroup through the selection, group-aware copies, group components.
#include "fos/app/component_browser.hpp"
#include "fos/app/edit_tools.hpp"
#include "fos/app/group_actions.hpp"
#include "fos/project/group_commands.hpp"
#include "test_support.hpp"

#include "fos/furniture/panel.hpp"

namespace fos::app::test {
namespace {

using geometry::Transform;
using geometry::Vec3;

project::Item panelAt(const std::string& id, Vec3 at) {
    auto panel = furniture::makePanel(domain::PartId(id + "/panel"), "Panel " + id,
                                      domain::MaterialId(project::defaults::kParticleboard18));
    return project::Item{project::PanelItem{domain::AssemblyId(id), Transform::translation(at), std::move(panel)}};
}

/// p1 at the origin (600 x 300 x 18), p2 at z = 400, p3 at x = 2000.
struct Shelves {
    Session s;
    Shelves() {
        s.newProject();
        EXPECT_TRUE(s.execute(project::commands::addItem(panelAt("p1", {0, 0, 0}))).ok());
        EXPECT_TRUE(s.execute(project::commands::addItem(panelAt("p2", {0, 0, 400}))).ok());
        EXPECT_TRUE(s.execute(project::commands::addItem(panelAt("p3", {2000, 0, 0}))).ok());
    }
    const project::Project& p() const { return s.project(); }
};

TEST(GroupActions, GroupSelectionWithBoxParametersAndUngroup) {
    Shelves t;
    t.s.selectItems({"p1", "p2"});
    auto id = groupSelection(t.s, "Shelf pair");
    ASSERT_TRUE(id.ok()) << id.error().message;
    const project::Group* g = t.p().findGroup(id.value());
    ASSERT_NE(g, nullptr);
    // Union box [0,600] x [0,300] x [0,418]: width 600, depth 300, height 418.
    EXPECT_DOUBLE_EQ(g->parameters.value("width").value(), 600.0);
    EXPECT_DOUBLE_EQ(g->parameters.value("depth").value(), 300.0);
    EXPECT_DOUBLE_EQ(g->parameters.value("height").value(), 418.0);
    EXPECT_EQ(selectedGroup(t.p(), {"p2", "p1"}), id.value());
    EXPECT_EQ(contextGroup(t.p(), {"p1"}), id.value());
    EXPECT_TRUE(contextGroup(t.p(), {"p3"}).empty());
    // Ctrl+G on the whole group plus p3 nests the group.
    t.s.selectItems({"p1", "p2", "p3"});
    EXPECT_EQ(groupingMembers(t.p(), {"p1", "p2", "p3"}), (std::vector<std::string>{id.value(), "p3"}));
    auto outer = groupSelection(t.s, "Unit");
    ASSERT_TRUE(outer.ok()) << outer.error().message;
    EXPECT_EQ(project::parentGroupOf(t.p(), id.value()), outer.value());
    ASSERT_TRUE(ungroupSelection(t.s).ok()); // the selection is exactly the outer group
    EXPECT_EQ(t.p().findGroup(outer.value()), nullptr);
    ASSERT_TRUE(selectGroup(t.s, id.value()).ok());
    EXPECT_EQ(t.s.selection().allItems(), (std::vector<std::string>{"p1", "p2"}));
}

// A carcass of free panels: 18 mm sides at x 0 and 582 (560 deep, 720 high), bottom / top
// between them, a 3 mm back at y 557. Grouping binds the stretch rule; width 800 then moves the
// right side by 200 and lengthens bottom and top by 200, in one undo step.
TEST(GroupActions, GroupWidthStretchesACarcassOfFreePanels) {
    Session s;
    s.newProject();
    auto add = [&](const std::string& id, Vec3 at, furniture::PanelOrientation o, double length, double width,
                   const char* material = project::defaults::kParticleboard18) {
        auto panel = furniture::makePanel(domain::PartId(id + "/panel"), "Panel " + id, domain::MaterialId(material));
        panel.orientation = o;
        EXPECT_TRUE(panel.parameters.setValue("length", length).ok());
        EXPECT_TRUE(panel.parameters.setValue("width", width).ok());
        EXPECT_TRUE(s.execute(project::commands::addItem(project::Item{project::PanelItem{
                                  domain::AssemblyId(id), Transform::translation(at), std::move(panel)}}))
                        .ok());
    };
    using O = furniture::PanelOrientation;
    add("left", {0, 0, 0}, O::VerticalSide, 720, 560);
    add("right", {582, 0, 0}, O::VerticalSide, 720, 560);
    add("bottom", {18, 0, 0}, O::Horizontal, 564, 560);
    add("top", {18, 0, 702}, O::Horizontal, 564, 560);
    add("back", {18, 557, 18}, O::VerticalFront, 564, 684, project::defaults::kHdf3);
    const std::vector<std::string> ids{"left", "right", "bottom", "top", "back"};
    // Box 600 x 560 x 720, middle (300, 280, 360). X: bottom / top / back cross x 300 -> length
    // = width - 36; right (middle 591) moves: x = width - 600 (its x offset is 0). Y: sides,
    // bottom, top cross y 280 -> width = depth - 0; back (middle 558.5) moves: y = depth - 560.
    // Z: sides (length) = height, back (width 684) = height - 36; top moves: z = height - 720.
    const auto b = stretchBindings(s.project(), *s.resolved(), ids);
    auto find = [&](const std::string& target, const std::string& parameter) -> std::string {
        for (const auto& x : b)
            if (x.target == target && x.parameter == parameter) return x.expression;
        return "<none>";
    };
    EXPECT_EQ(find("right", "x"), "width - 600");
    EXPECT_EQ(find("bottom", "length"), "width - 36");
    EXPECT_EQ(find("left", "x"), "<none>");
    EXPECT_EQ(find("left", "width"), "depth");
    EXPECT_EQ(find("back", "y"), "depth - 560");
    EXPECT_EQ(find("left", "length"), "height");
    EXPECT_EQ(find("back", "width"), "height - 36");
    EXPECT_EQ(find("top", "z"), "height - 720");
    EXPECT_EQ(find("bottom", "z"), "<none>");

    s.selectItems(ids);
    auto id = groupSelection(s, "Carcass");
    ASSERT_TRUE(id.ok()) << id.error().message;
    const auto undo = s.document().undoCount();
    ASSERT_TRUE(s.execute(project::commands::setGroupParameterValue(id.value(), "width", 800)).ok());
    EXPECT_EQ(s.document().undoCount(), undo + 1);
    auto box = itemBounds(*s.resolved(), "right");
    ASSERT_TRUE(box.has_value());
    EXPECT_NEAR(box->min.x, 782, 1e-9); // 582 + 200
    box = itemBounds(*s.resolved(), "bottom");
    EXPECT_NEAR(box->max.x - box->min.x, 764, 1e-9); // 564 + 200
    const auto all = itemsBounds(*s.resolved(), ids);
    ASSERT_TRUE(all.ok());
    EXPECT_NEAR(all.value().size().x, 800, 1e-9);
    EXPECT_NEAR(all.value().size().z, 720, 1e-9); // height unchanged
}

TEST(GroupActions, DeleteAndDuplicateActOnTheWholeGroup) {
    Shelves t;
    t.s.selectItems({"p1", "p2"});
    auto id = groupSelection(t.s, "Pair");
    ASSERT_TRUE(id.ok());
    const auto steps = t.s.document().undoCount();
    auto copies = duplicateSelectedItems(t.s);
    ASSERT_TRUE(copies.ok()) << copies.error().message;
    EXPECT_EQ(t.s.document().undoCount(), steps + 1); // copies + their group: one step
    ASSERT_EQ(t.p().groups.size(), 2u);
    EXPECT_EQ(t.p().groups[1].name, "Pair 2");
    EXPECT_EQ(project::groupItems(t.p(), t.p().groups[1].id), copies.value());
    t.s.selectItems(copies.value());
    ASSERT_TRUE(deleteSelectedItems(t.s).ok());
    EXPECT_EQ(t.p().groups.size(), 1u); // the emptied copy group disappeared
    EXPECT_EQ(t.p().items.size(), 3u);
}

TEST(GroupActions, GroupComponentSavedAndInsertedThroughTheComponentBrowser) {
    Shelves t;
    t.s.selectItems({"p1", "p2"});
    auto id = groupSelection(t.s, "Pair");
    ASSERT_TRUE(id.ok());
    TempDir dir;
    auto path = saveGroupAsComponent(t.p(), id.value(), {}, dir.path);
    ASSERT_TRUE(path.ok()) << path.error().message;
    auto loaded = project::loadComponents(path.value());
    ASSERT_TRUE(loaded.ok()) << loaded.error().message;
    auto inserted = insertComponentIntoSession(t.s, loaded.value()[0], formats::ConflictPolicy::Skip);
    ASSERT_TRUE(inserted.ok()) << inserted.error().message;
    const project::Group* g = t.p().findGroup(inserted.value());
    ASSERT_NE(g, nullptr);
    EXPECT_EQ(g->members.size(), 2u);
    EXPECT_DOUBLE_EQ(g->parameters.value("height").value(), 418.0);
    EXPECT_EQ(t.s.selection().allItems().size(), 2u);
    auto text = groupProductionText(t.p(), *t.s.resolved(), inserted.value());
    ASSERT_TRUE(text.ok());
    EXPECT_TRUE(text.value().contains(QStringLiteral("2 parts")));
}

} // namespace
} // namespace fos::app::test
