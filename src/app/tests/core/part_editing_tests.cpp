// SPDX-License-Identifier: AGPL-3.0-only
// Hand editing of single parts: selection modes, Convert to panels on the session (selection kept,
// one undo step), Edges-mode face edits (move a board face, push/pull an edge face) of a panel
// inside the converted group, rubber band of parts, copies joining the group.
#include "fos/app/group_actions.hpp"
#include "fos/app/part_editing.hpp"
#include "fos/project/group.hpp"
#include "test_support.hpp"

namespace fos::app::test {
namespace {

using geometry::Vec3;

/// The base cabinet template converted to panels; ids of some panels by part role.
struct Converted {
    Session s;
    std::string cabinet;
    Converted() {
        EXPECT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet).ok());
        cabinet = s.project().items.front().id();
    }
    /// Part id of the first part with `role` whose box centre has the smaller x (left) when `left`.
    std::string part(domain::PartRole role, bool left = true) const {
        std::string best;
        double bestX = left ? 1e300 : -1e300;
        for (const auto& a : s.resolved()->model.assemblies)
            for (const auto& p : a.parts) {
                if (p.role != role) continue;
                const double x = p.localBounds().transformed(a.placement * p.placement).center().x;
                if (left ? x < bestX : x > bestX) best = p.id.str(), bestX = x;
            }
        return best;
    }
    std::optional<geometry::Aabb> box(const std::string& partId) const {
        for (const auto& a : s.resolved()->model.assemblies)
            if (const auto* p = a.findPart(domain::PartId(partId)))
                return p->localBounds().transformed(a.placement * p->placement);
        return std::nullopt;
    }
};

TEST(PartEditing, ConvertKeepsThePartSelectionAndIsOneUndoStep) {
    Converted t;
    const std::string side = t.part(domain::PartRole::Side);
    ASSERT_FALSE(side.empty());
    t.s.selectPart(side);
    const auto offer = selectedTemplatePart(t.s);
    ASSERT_TRUE(offer.has_value());
    EXPECT_EQ(offer->itemId, t.cabinet);
    EXPECT_EQ(convertibleSelection(t.s), t.cabinet);
    const auto steps = t.s.document().undoCount();
    const auto before = *t.box(side);

    auto r = convertToPanels(t.s, t.cabinet);
    ASSERT_TRUE(r.ok()) << r.error().message;
    EXPECT_EQ(t.s.document().undoCount(), steps + 1);
    EXPECT_GT(r.value().panelItemIds.size(), 5u);
    // The selection is now the free panel of the same part (same part id).
    EXPECT_EQ(t.s.selection().itemId, r.value().itemOfPart.at(side));
    EXPECT_EQ(t.s.selection().partIds, std::vector<std::string>{side});
    EXPECT_FALSE(selectedTemplatePart(t.s).has_value());
    EXPECT_TRUE(convertibleSelection(t.s).empty());
    const auto after = *t.box(side);
    EXPECT_TRUE(geometry::approxEqual(before.min, after.min, 1e-9) && geometry::approxEqual(before.max, after.max, 1e-9));
    EXPECT_TRUE(convertReport(r.value()).contains(QString::number(r.value().panelItemIds.size())));

    ASSERT_TRUE(t.s.undo().ok());
    EXPECT_TRUE(t.s.project().items.front().isCabinet());
    EXPECT_TRUE(t.s.project().groups.empty());
}

TEST(PartEditing, SelectionModesPickPartsOrWholeGroups) {
    Converted t;
    ASSERT_TRUE(convertToPanels(t.s, t.cabinet).ok());
    const std::string side = t.part(domain::PartRole::Side), shelf = t.part(domain::PartRole::Shelf);
    const std::string sideItem = t.s.itemOfPart(side), shelfItem = t.s.itemOfPart(shelf);
    const std::size_t panels = project::groupItems(t.s.project(), t.cabinet).size();

    // Parts: just the panel, although it is a member of the group.
    Selection sel = clickSelection(t.s, SelectMode::Parts, side, false);
    EXPECT_EQ(sel.itemId, sideItem);
    EXPECT_TRUE(sel.extraItemIds.empty());
    t.s.setSelection(sel);
    t.s.setSelection(clickSelection(t.s, SelectMode::Parts, shelf, true)); // Ctrl adds
    EXPECT_EQ(t.s.selection().allItems(), (std::vector<std::string>{sideItem, shelfItem}));
    t.s.setSelection(clickSelection(t.s, SelectMode::Parts, shelf, true)); // Ctrl again removes
    EXPECT_EQ(t.s.selection().allItems(), std::vector<std::string>{sideItem});

    // Items: the whole converted cabinet (its outermost group), the clicked panel first.
    t.s.setSelection(clickSelection(t.s, SelectMode::Items, shelf, false));
    EXPECT_EQ(t.s.selection().allItems().size(), panels);
    EXPECT_EQ(t.s.selection().itemId, shelfItem);
    EXPECT_EQ(selectedGroup(t.s.project(), t.s.selection().allItems()), t.cabinet);
    // Empty space clears; with Ctrl it keeps.
    EXPECT_EQ(clickSelection(t.s, SelectMode::Items, {}, true), t.s.selection());
    EXPECT_EQ(clickSelection(t.s, SelectMode::Parts, {}, false), Selection{});
}

TEST(PartEditing, PartsOfAStillParametricCabinetAreSelectedSingly) {
    Converted t;
    const std::string a = t.part(domain::PartRole::Side, true), b = t.part(domain::PartRole::Side, false);
    t.s.setSelection(clickSelection(t.s, SelectMode::Parts, a, false));
    t.s.setSelection(clickSelection(t.s, SelectMode::Parts, b, true));
    EXPECT_EQ(t.s.selection().itemId, t.cabinet);
    EXPECT_EQ(t.s.selection().partIds, (std::vector<std::string>{a, b}));
    // Rubber band over both sides selects those two parts of the cabinet.
    const std::vector<ScreenPart> boxes{{a, {10, 10}, {20, 100}}, {b, {200, 10}, {210, 100}}, {"x", {500, 0}, {600, 50}}};
    const auto hit = boxSelectParts(boxes, {0, 0}, {300, 200}); // window: both inside, "x" outside
    EXPECT_EQ(hit, (std::vector<std::string>{a, b}));
    EXPECT_EQ(boxSelectParts(boxes, {590, 40}, {150, 0}).size(), 2u) << "crossing: b and x touch";
    const Selection band = boxSelection(t.s, SelectMode::Parts, hit, false);
    EXPECT_EQ(band.itemId, t.cabinet);
    EXPECT_EQ(band.partIds, (std::vector<std::string>{a, b}));
    EXPECT_EQ(boxSelection(t.s, SelectMode::Items, hit, false).allItems(), std::vector<std::string>{t.cabinet});

    // A face of a cabinet part cannot be dragged: the message offers the conversion.
    const auto box = *t.box(a);
    const auto face = faceAt(*t.s.resolved(), a, {box.min.x, box.center().y, box.center().z});
    ASSERT_TRUE(face.has_value());
    const auto target = faceEditTarget(t.s.project(), *face, false);
    ASSERT_FALSE(target.ok());
    EXPECT_NE(target.error().message.find("convert it to panels"), std::string::npos);
}

TEST(PartEditing, EdgesModeMovesAndPushPullsOnePanelInsideTheGroup) {
    Converted t;
    ASSERT_TRUE(convertToPanels(t.s, t.cabinet).ok());
    const std::string side = t.part(domain::PartRole::Side, true);
    const std::string sideItem = t.s.itemOfPart(side);
    const auto box0 = *t.box(side);

    // Outer (-X) board face of the left side: a move along the normal; 50 mm outward.
    auto outer = faceAt(*t.s.resolved(), side, {box0.min.x, box0.center().y, box0.center().z});
    ASSERT_TRUE(outer.has_value());
    auto edit = faceEditTarget(t.s.project(), *outer, false);
    ASSERT_TRUE(edit.ok()) << edit.error().message;
    EXPECT_EQ(edit.value().kind, FaceEditKind::Move);
    EXPECT_NEAR(edit.value().thickness, 18, 1e-9);
    EXPECT_TRUE(faceDescription(*t.s.resolved(), *outer).contains(QStringLiteral("x = ")));
    auto cmd = faceEditCommand(t.s.project(), edit.value(), 50);
    ASSERT_TRUE(cmd.ok()) << cmd.error().message;
    ASSERT_TRUE(t.s.execute(cmd.value()).ok());
    const auto box1 = *t.box(side);
    EXPECT_NEAR(box1.min.x, box0.min.x - 50, 1e-9);
    EXPECT_NEAR(box1.max.x - box1.min.x, 18, 1e-9);
    EXPECT_EQ(project::parentGroupOf(t.s.project(), sideItem), t.cabinet) << "still a member of the group";

    // Front (-Y) edge face of the same panel: push/pull resizes it 30 mm forward.
    auto front = faceAt(*t.s.resolved(), side, {box1.center().x, box1.min.y, box1.center().z});
    ASSERT_TRUE(front.has_value());
    edit = faceEditTarget(t.s.project(), *front, false);
    ASSERT_TRUE(edit.ok()) << edit.error().message;
    EXPECT_EQ(edit.value().kind, FaceEditKind::Resize);
    const double depth = box1.max.y - box1.min.y;
    EXPECT_NEAR(edit.value().value, depth, 1e-9);
    ASSERT_TRUE(t.s.execute(faceEditCommand(t.s.project(), edit.value(), 30).value()).ok());
    const auto box2 = *t.box(side);
    EXPECT_NEAR(box2.min.y, box1.min.y - 30, 1e-9);
    EXPECT_NEAR(box2.max.y, box1.max.y, 1e-9) << "the back edge stays";
    // Shift (forceMove) on an edge face moves instead of resizing.
    edit = faceEditTarget(t.s.project(), *front, true);
    ASSERT_TRUE(edit.ok());
    EXPECT_EQ(edit.value().kind, FaceEditKind::Move);
    EXPECT_FALSE(faceEditCommand(t.s.project(), edit.value(), 0).ok());
}

TEST(PartEditing, CopiesOfAPanelJoinItsGroup) {
    Converted t;
    ASSERT_TRUE(convertToPanels(t.s, t.cabinet).ok());
    const std::string shelfItem = t.s.itemOfPart(t.part(domain::PartRole::Shelf));
    auto copies = applyMoveOrCopy(t.s, {shelfItem}, {0, 0, 100}, true);
    ASSERT_TRUE(copies.ok()) << copies.error().message;
    ASSERT_EQ(copies.value().size(), 1u);
    EXPECT_EQ(project::parentGroupOf(t.s.project(), copies.value().front()), t.cabinet);
    // Moving it keeps every membership.
    ASSERT_TRUE(applyMoveOrCopy(t.s, copies.value(), {0, 0, 32}, false).ok());
    EXPECT_EQ(project::parentGroupOf(t.s.project(), copies.value().front()), t.cabinet);
    EXPECT_EQ(nextSelectMode(SelectMode::Edges), SelectMode::Items);
    EXPECT_EQ(withWholeGroups(t.s.project(), {shelfItem}).size(), project::groupItems(t.s.project(), t.cabinet).size());
}

} // namespace
} // namespace fos::app::test
