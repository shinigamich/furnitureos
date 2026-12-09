// SPDX-License-Identifier: AGPL-3.0-only
// Context-menu logic: which actions a selection offers, what a right click selects, and the
// material / edge-band / shelf / divider / paste-here commands (one undo step each).
#include "fos/app/context_actions.hpp"
#include "fos/app/edit_tools.hpp"
#include "fos/app/group_actions.hpp"
#include "fos/app/item_clipboard.hpp"
#include "fos/furniture/panel.hpp"
#include "fos/project/panel_ops.hpp"
#include "test_support.hpp"

namespace fos::app::test {
namespace {

using A = ContextAction;
using geometry::Transform;
using geometry::Vec3;

project::Item panelAt(const std::string& id, Vec3 at) {
    auto panel = furniture::makePanel(domain::PartId(id + "/panel"), "Panel " + id,
                                      domain::MaterialId(project::defaults::kParticleboard18));
    return project::Item{project::PanelItem{domain::AssemblyId(id), Transform::translation(at), std::move(panel)}};
}

/// Free panel p1 (600 x 300 x 18, horizontal, at the origin) and a base cabinet right of it.
struct Scene {
    Session s;
    std::string cab;
    Scene() {
        s.newProject();
        EXPECT_TRUE(s.execute(project::commands::addItem(panelAt("p1", {0, 0, 0}))).ok());
        auto id = s.addFromTemplate(TemplateKind::BaseCabinet);
        EXPECT_TRUE(id.ok());
        cab = id.value();
    }
    std::string cabinetPart(const std::string& slot) const {
        return cab + "/" + slot;
    }
    ContextMenuPlan plan(bool clipboard = false) const { return planContextMenu(s, {clipboard, false}); }
};

TEST(ContextActions, EmptySpaceOffersCreationAndView) {
    Session s;
    s.newProject();
    auto p = planContextMenu(s, {});
    EXPECT_EQ(p.kind, ContextTargetKind::Empty);
    EXPECT_EQ(p.actions, (std::vector<A>{A::DrawPanelHere, A::AddFromTemplate, A::ZoomExtents}));
    // Separator before ZoomExtents (index 2), never before the first entry.
    EXPECT_EQ(p.separators, (std::vector<std::size_t>{2}));
    // With clipboard items, something hidden and items in the project.
    ASSERT_TRUE(s.execute(project::commands::addItem(panelAt("p1", {0, 0, 0}))).ok());
    p = planContextMenu(s, {true, true});
    EXPECT_EQ(p.actions, (std::vector<A>{A::DrawPanelHere, A::Paste, A::AddFromTemplate, A::ZoomExtents, A::ShowAll,
                                         A::SelectAll}));
    EXPECT_FALSE(p.has(A::Delete));
}

TEST(ContextActions, FreePanelOffersPanelActionsButNoInterior) {
    Scene t;
    t.s.selectItem("p1");
    const auto p = t.plan();
    EXPECT_EQ(p.kind, ContextTargetKind::Panel);
    EXPECT_EQ(p.partId, "p1/panel");
    for (A a : {A::Properties, A::EditSize, A::Rename, A::Move, A::Rotate90, A::Copy, A::Cut, A::Duplicate,
                A::MirrorCopy, A::Array, A::Delete, A::Material, A::EdgeBands, A::Machining, A::ConnectNeighbours,
                A::Group, A::SaveAsComponent, A::Hide, A::Isolate, A::SelectAll})
        EXPECT_TRUE(p.has(a)) << static_cast<int>(a);
    for (A a : {A::Interior, A::AddShelf, A::AddDivider, A::Ungroup, A::Paste, A::ShowAll, A::DrawPanelHere})
        EXPECT_FALSE(p.has(a)) << static_cast<int>(a);
    EXPECT_TRUE(t.plan(true).has(A::Paste));
}

TEST(ContextActions, CabinetPartGetsMaterialEdgesAndInteriorButNoMachining) {
    Scene t;
    const std::string side = t.cabinetPart("side.left");
    ASSERT_NE(t.s.findPart(side), nullptr);
    t.s.setSelection(contextSelection(t.s, side));
    const auto p = t.plan();
    EXPECT_EQ(p.kind, ContextTargetKind::CabinetPart);
    EXPECT_EQ(p.itemId, t.cab);
    EXPECT_EQ(p.slot, "side.left");
    EXPECT_TRUE(p.has(A::Material));
    EXPECT_TRUE(p.has(A::EdgeBands));
    EXPECT_TRUE(p.has(A::Interior));
    EXPECT_FALSE(p.has(A::Machining));
    EXPECT_TRUE(p.has(A::ConvertToPanels)) << "every part hand-editable after Convert to panels";
    // The whole cabinet (no part): no panel actions.
    t.s.selectItem(t.cab);
    const auto c = t.plan();
    EXPECT_EQ(c.kind, ContextTargetKind::Cabinet);
    EXPECT_FALSE(c.has(A::Material));
    EXPECT_TRUE(c.has(A::Interior));
    EXPECT_TRUE(c.has(A::SaveAsComponent));
    EXPECT_TRUE(c.has(A::ConvertToPanels));
}

TEST(ContextActions, MultiSelectionOffersOnlyItemActionsAndUngroupForGroups) {
    Scene t;
    t.s.selectItems({"p1", t.cab});
    auto p = t.plan();
    EXPECT_EQ(p.kind, ContextTargetKind::Items);
    for (A a : {A::Rename, A::EditSize, A::Material, A::EdgeBands, A::Machining, A::Interior, A::SaveAsComponent,
                A::Ungroup})
        EXPECT_FALSE(p.has(a)) << static_cast<int>(a);
    for (A a : {A::Delete, A::Copy, A::Group, A::Move, A::Array}) EXPECT_TRUE(p.has(a)) << static_cast<int>(a);
    ASSERT_TRUE(groupSelection(t.s, "Pair").ok());
    EXPECT_TRUE(t.plan().has(A::Ungroup));
}

TEST(ContextActions, RightClickSelection) {
    Scene t;
    const std::string side = t.cabinetPart("side.left");
    // Empty space clears; an unknown part clears.
    t.s.selectItem("p1");
    EXPECT_EQ(contextSelection(t.s, ""), Selection{});
    EXPECT_EQ(contextSelection(t.s, "nope/part"), Selection{});
    // A free panel selects its item; a cabinet part selects that part.
    EXPECT_EQ(contextSelection(t.s, "p1/panel"), (Selection{"p1", {}, {}}));
    t.s.setSelection({});
    EXPECT_EQ(contextSelection(t.s, side), (Selection{t.cab, {side}, {}}));
    // The whole cabinet selected: a click on one of its parts narrows to that part.
    t.s.selectItem(t.cab);
    EXPECT_EQ(contextSelection(t.s, side), (Selection{t.cab, {side}, {}}));
    t.s.setSelection(Selection{t.cab, {side}, {}});
    EXPECT_EQ(contextSelection(t.s, side), t.s.selection());
    // Inside a multi-selection: kept as it is.
    t.s.selectItems({"p1", t.cab});
    EXPECT_EQ(contextSelection(t.s, side), t.s.selection());
    EXPECT_EQ(contextSelection(t.s, "p1/panel"), t.s.selection());
}

TEST(ContextActions, MaterialOfPanelAndOfCabinetPartIsOneUndoStep) {
    Scene t;
    t.s.selectItem("p1");
    auto plan = t.plan();
    const auto steps = t.s.document().undoCount();
    auto cmd = contextMaterialCommand(t.s.project(), plan, project::defaults::kMdf18);
    ASSERT_TRUE(cmd.ok()) << cmd.error().message;
    ASSERT_TRUE(t.s.execute(cmd.value()).ok());
    EXPECT_EQ(t.s.findPart("p1/panel")->material.str(), project::defaults::kMdf18);
    EXPECT_EQ(t.s.document().undoCount(), steps + 1);
    ASSERT_TRUE(t.s.undo().ok());
    EXPECT_EQ(t.s.findPart("p1/panel")->material.str(), project::defaults::kParticleboard18);
    // Unknown material: NotFound naming it.
    const auto bad = contextMaterialCommand(t.s.project(), plan, "mat.none");
    ASSERT_FALSE(bad.ok());
    EXPECT_EQ(bad.error().code, core::ErrorCode::NotFound);
    EXPECT_NE(bad.error().message.find("mat.none"), std::string::npos);
    // Cabinet part: a material override of that slot only.
    const std::string side = t.cabinetPart("side.left");
    t.s.setSelection(contextSelection(t.s, side));
    plan = t.plan();
    cmd = contextMaterialCommand(t.s.project(), plan, project::defaults::kMdf18);
    ASSERT_TRUE(cmd.ok()) << cmd.error().message;
    ASSERT_TRUE(t.s.execute(cmd.value()).ok());
    EXPECT_EQ(t.s.findPart(side)->material.str(), project::defaults::kMdf18);
    EXPECT_EQ(t.s.findPart(t.cabinetPart("side.right"))->material.str(), project::defaults::kParticleboard18);
    // No panel target (whole cabinet): InvalidArgument.
    t.s.selectItem(t.cab);
    EXPECT_EQ(contextMaterialCommand(t.s.project(), t.plan(), project::defaults::kMdf18).error().code,
              core::ErrorCode::InvalidArgument);
}

TEST(ContextActions, EdgeBandsAllNoneAndOneSide) {
    Scene t;
    t.s.selectItem("p1");
    const auto plan = t.plan();
    const std::string band = project::defaults::kAbs2;
    auto edges = [&t] { return project::panelProperties(*t.s.project().findItem("p1")->panel()).edges; };
    auto run = [&](EdgeBandChange change) {
        auto cmd = contextEdgeBandCommand(t.s.project(), plan, change);
        ASSERT_TRUE(cmd.ok()) << cmd.error().message;
        ASSERT_TRUE(t.s.execute(cmd.value()).ok());
    };
    run({EdgeBandChange::Scope::All, domain::EdgeSide::L1, band});
    for (const auto& e : edges()) EXPECT_EQ(e.value_or(domain::EdgeBandId("-")).str(), band);
    run({EdgeBandChange::Scope::One, domain::EdgeSide::W2, std::nullopt});
    EXPECT_TRUE(edges()[0].has_value());
    EXPECT_TRUE(edges()[2].has_value());
    EXPECT_FALSE(edges()[3].has_value()); // W2 = index 3 raw
    run({EdgeBandChange::Scope::All, domain::EdgeSide::L1, std::nullopt});
    for (const auto& e : edges()) EXPECT_FALSE(e.has_value());
    // The generated part follows.
    EXPECT_FALSE(t.s.findPart("p1/panel")->edge(domain::EdgeSide::L1).has_value());
    EXPECT_EQ(contextEdgeBandCommand(t.s.project(), plan, {EdgeBandChange::Scope::All, domain::EdgeSide::L1,
                                                           std::string("eb.none")})
                  .error()
                  .code,
              core::ErrorCode::NotFound);
    // Cabinet part: explicit raw edges on all four sides.
    const std::string side = t.cabinetPart("side.left");
    t.s.setSelection(contextSelection(t.s, side));
    auto cmd = contextEdgeBandCommand(t.s.project(), t.plan(), {EdgeBandChange::Scope::All, domain::EdgeSide::L1, {}});
    ASSERT_TRUE(cmd.ok()) << cmd.error().message;
    ASSERT_TRUE(t.s.execute(cmd.value()).ok());
    for (const domain::EdgeSide e : domain::kAllEdges) EXPECT_FALSE(t.s.findPart(side)->edge(e).has_value());
}

TEST(ContextActions, AddShelfAndDividerOnUndividedInteriorOnly) {
    Scene t;
    // Make the root an undivided leaf first (the template may come divided).
    ASSERT_TRUE(t.s.execute(project::commands::setInterior(t.cab, furniture::Section{})).ok());
    const auto shelves = [&t] { return t.s.project().findItem(t.cab)->cabinet()->interior.shelfCount; };
    ASSERT_EQ(shelves(), 0);
    t.s.selectItem(t.cab);
    EXPECT_TRUE(t.plan().has(A::AddShelf));
    auto cmd = addShelfCommand(t.s.project(), t.cab);
    ASSERT_TRUE(cmd.ok()) << cmd.error().message;
    ASSERT_TRUE(t.s.execute(cmd.value()).ok());
    ASSERT_TRUE(t.s.execute(addShelfCommand(t.s.project(), t.cab).value()).ok());
    EXPECT_EQ(shelves(), 2); // 0 + 1 + 1
    cmd = addDividerCommand(t.s.project(), t.cab);
    ASSERT_TRUE(cmd.ok()) << cmd.error().message;
    ASSERT_TRUE(t.s.execute(cmd.value()).ok());
    const auto& root = t.s.project().findItem(t.cab)->cabinet()->interior;
    EXPECT_EQ(root.split, furniture::SplitDirection::Vertical);
    EXPECT_EQ(root.children.size(), 2u);
    // Divided now: neither is offered and both are refused with the reason.
    t.s.selectItem(t.cab);
    EXPECT_FALSE(t.plan().has(A::AddShelf));
    EXPECT_FALSE(t.plan().has(A::AddDivider));
    const auto refused = addShelfCommand(t.s.project(), t.cab);
    ASSERT_FALSE(refused.ok());
    EXPECT_NE(refused.error().message.find("already divided"), std::string::npos);
    EXPECT_EQ(addShelfCommand(t.s.project(), "p1").error().code, core::ErrorCode::InvalidArgument);
    EXPECT_EQ(addDividerCommand(t.s.project(), "zzz").error().code, core::ErrorCode::NotFound);
}

TEST(ContextActions, PasteHerePlacesTheCopyAtThePointInOneStep) {
    Scene t;
    t.s.selectItem("p1");
    const auto text = copySelectedItems(t.s);
    ASSERT_TRUE(text.ok());
    const auto steps = t.s.document().undoCount();
    const auto ids = pasteItemsAt(t.s, text.value(), {1000, 500, 0});
    ASSERT_TRUE(ids.ok()) << ids.error().message;
    ASSERT_EQ(ids.value().size(), 1u);
    EXPECT_EQ(t.s.document().undoCount(), steps + 1);
    EXPECT_EQ(t.s.selection().allItems(), ids.value());
    // p1 box [0,600] x [0,300] x [0,18] -> copy box min (1000, 500, 0), max (1600, 800, 18).
    const auto box = itemBounds(*t.s.resolved(), ids.value().front());
    ASSERT_TRUE(box.has_value());
    EXPECT_NEAR(box->min.x, 1000, 1e-9);
    EXPECT_NEAR(box->min.y, 500, 1e-9);
    EXPECT_NEAR(box->min.z, 0, 1e-9);
    EXPECT_NEAR(box->max.x, 1600, 1e-9);
    EXPECT_NEAR(box->max.y, 800, 1e-9);
    EXPECT_FALSE(pasteItemsAt(t.s, "not json", {0, 0, 0}).ok());
}

} // namespace
} // namespace fos::app::test
