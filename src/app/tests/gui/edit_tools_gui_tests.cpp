// SPDX-License-Identifier: AGPL-3.0-only
// GUI step: free modelling — Add panel dialog, multi-selection (inspector box), copy / paste
// through the clipboard, plan-view arrow nudge and multi-item delete as one undo step.
#include "add_panel_dialog.hpp"
#include "edit_tools_controller.hpp"
#include "dimension_edit.hpp"
#include "fos/app/edit_tools.hpp"
#include "fos/app/tools3d_gaps.hpp"
#include "fos/viewport/viewport_widget.hpp"
#include "tool_controller.hpp"
#include "tool_oriented_panel.hpp"
#include "inspector_panel.hpp"
#include "main_window.hpp"
#include "plan_canvas.hpp"
#include "plan_workspace.hpp"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QTabWidget>
#include <QTest>

#include <gtest/gtest.h>

namespace fos::app::gui {
namespace {

void settle(int ms = 100) {
    QApplication::processEvents();
    QTest::qWait(ms);
}

TEST(EditToolsGui, AddPanelMultiSelectCopyPasteNudgeDelete) {
    MainWindow w;
    w.resize(1440, 900);
    w.show();
    Session& s = w.session();
    s.newProject();
    settle();

    // Add panel dialog without a selection: origin placement, live preview.
    {
        AddPanelDialog dialog(s, {}, &w);
        dialog.findChild<QDoubleSpinBox*>(QStringLiteral("panelLength"))->setValue(800);
        const auto r = dialog.request();
        EXPECT_EQ(r.placement, PanelPlacement::Origin);
        EXPECT_DOUBLE_EQ(r.length, 800);
        EXPECT_TRUE(dialog.findChild<QLabel*>(QStringLiteral("panelPreview"))->text().contains(QStringLiteral("800")));
        ASSERT_TRUE(applyAddPanel(s, r).ok());
    }
    // A second panel to the right of the first (dialog defaults to "On top" with a selection).
    {
        AddPanelDialog dialog(s, s.selection().allItems(), &w);
        EXPECT_EQ(dialog.request().placement, PanelPlacement::OnTop);
        dialog.setPlacement(PanelPlacement::RightOf);
        ASSERT_TRUE(applyAddPanel(s, dialog.request()).ok());
    }
    ASSERT_EQ(s.project().items.size(), 2u);
    settle();

    // Multi-selection: inspector shows the common actions.
    s.selectItems({"panel1", "panel2"});
    settle();
    auto* box = w.inspector()->findChild<QGroupBox*>(QStringLiteral("multiSelection"));
    ASSERT_NE(box, nullptr);
    EXPECT_TRUE(box->title().contains(QStringLiteral("2")));

    // Copy + paste: two new items beside the originals, selected, one undo step.
    const auto steps = s.document().undoCount();
    w.editTools()->copy();
    w.editTools()->paste();
    settle();
    EXPECT_EQ(s.project().items.size(), 4u);
    EXPECT_EQ(s.document().undoCount(), steps + 1);
    EXPECT_EQ(s.selection().allItems().size(), 2u);

    // Arrow key in the plan view nudges the selection by 10 mm with Shift.
    w.workspaces()->setCurrentWidget(w.planWorkspace());
    settle();
    auto* canvas = w.planWorkspace()->findChild<PlanCanvas*>();
    ASSERT_NE(canvas, nullptr);
    const auto before = itemBounds(*s.resolved(), s.selection().itemId);
    QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier);
    settle();
    const auto after = itemBounds(*s.resolved(), s.selection().itemId);
    ASSERT_TRUE(before && after);
    EXPECT_NEAR(after->min.x - before->min.x, 10.0, 1e-9);

    // Delete removes every selected item in one step.
    const auto beforeDelete = s.document().undoCount();
    for (QAction* a : w.findChildren<QAction*>())
        if (a->shortcut() == QKeySequence(QKeySequence::Delete)) a->trigger();
    settle();
    EXPECT_EQ(s.project().items.size(), 2u);
    EXPECT_EQ(s.document().undoCount(), beforeDelete + 1);
    ASSERT_TRUE(s.undo().ok());
    EXPECT_EQ(s.project().items.size(), 4u);
}

// Inspector "Placement" group: typed expression moves the selected panel (one undo step);
// a refused value shows the engine's message inline and changes nothing.
TEST(EditToolsGui, InspectorPlacementFields) {
    MainWindow w;
    w.resize(1440, 900);
    w.show();
    Session& s = w.session();
    s.newProject();
    settle();
    {
        AddPanelDialog dialog(s, {}, &w);
        ASSERT_TRUE(applyAddPanel(s, dialog.request()).ok()); // selects the new panel
    }
    settle();
    const std::string id = s.selection().itemId;
    ASSERT_FALSE(id.empty());
    auto* inspector = w.findChild<InspectorPanel*>();
    ASSERT_NE(inspector, nullptr);
    auto* x = inspector->findChild<QLineEdit*>(QStringLiteral("placement:x"));
    ASSERT_NE(x, nullptr);
    ASSERT_NE(inspector->findChild<QLineEdit*>(QStringLiteral("placement:rx")), nullptr); // free panel
    const auto undo = s.document().undoCount();
    x->setText(QStringLiteral("100+50"));
    QTest::keyClick(x, Qt::Key_Return);
    settle();
    EXPECT_EQ(s.document().undoCount(), undo + 1);
    EXPECT_NEAR(itemBounds(*s.resolved(), id)->min.x, 150, 1e-9);
    auto* width = inspector->findChild<QLineEdit*>(QStringLiteral("placement:width"));
    ASSERT_NE(width, nullptr);
    width->setText(QStringLiteral("0"));
    QTest::keyClick(width, Qt::Key_Return);
    settle();
    EXPECT_EQ(s.document().undoCount(), undo + 1);
    auto* error = inspector->findChild<QLabel*>(QStringLiteral("placementError"));
    ASSERT_NE(error, nullptr);
    EXPECT_FALSE(error->text().isEmpty());
}

// Gap dimensions of the selected free panel, a typed gap and a typed handle value (one undo
// step each), and the oriented panel tools (actions with Ctrl+Shift shortcuts).
TEST(EditToolsGui, GapDimensionsTypedHandleAndOrientedPanelTools) {
    MainWindow w;
    w.resize(1440, 900);
    w.show();
    Session& s = w.session();
    s.newProject();
    settle();
    const std::string mat = project::defaults::kParticleboard18;
    auto draw = [&](DrawPlane plane, geometry::Vec3 a, geometry::Vec3 b) {
        const auto panel = planRectanglePanel(s.project(), plane, a, b, mat);
        EXPECT_TRUE(panel.ok());
        return panel ? applyRectanglePanel(s, panel.value()).valueOr("") : std::string{};
    };
    draw({Axis::X, 0, true}, {0, 0, 0}, {0, 400, 700});
    draw({Axis::X, 582, true}, {582, 0, 0}, {582, 400, 700});
    draw({Axis::Z, 0, true}, {18, 0, 0}, {582, 400, 0});
    draw({Axis::Z, 682, true}, {18, 0, 682}, {582, 400, 682});
    const std::string shelf = draw({Axis::Z, 300, true}, {18, 0, 300}, {582, 400, 300}); // selected
    settle();

    auto* vp = w.findChild<viewport::ViewportWidget*>();
    ASSERT_NE(vp, nullptr);
    DimensionEditController* dims = w.tools3d()->dimensions();
    ASSERT_EQ(dims->gaps().size(), 2u); // 282 to the bottom, 364 to the top
    ASSERT_EQ(vp->dimensionLines().size(), 2u);
    EXPECT_EQ(vp->dimensionLines()[0].label, "282");

    // Click the bottom gap, type 320, Enter: the shelf moves up by 38 in one undo step.
    const auto steps = s.document().undoCount();
    dims->editGap(0);
    EXPECT_EQ(vp->activeTool(), static_cast<viewport::ViewportTool*>(dims->tool()));
    vp->setFocus();
    QTest::keyClicks(vp, QStringLiteral("320"));
    QTest::keyClick(vp, Qt::Key_Return);
    settle();
    EXPECT_EQ(vp->activeTool(), nullptr);
    EXPECT_EQ(s.document().undoCount(), steps + 1);
    auto box = itemBounds(*s.resolved(), shelf);
    ASSERT_TRUE(box.has_value());
    EXPECT_NEAR(box->min.z, 338.0, 1e-9);
    ASSERT_EQ(dims->gaps().size(), 2u);
    EXPECT_NEAR(dims->gaps()[0].gap, 320.0, 1e-9);

    // Typed length on the +X handle: 500.
    s.selectItem(shelf);
    settle();
    ASSERT_TRUE(vp->resizeTarget().has_value());
    dims->editHandle(QString::fromStdString(shelf), viewport::HandleAxis::X, false, 564);
    QTest::keyClicks(vp, QStringLiteral("500"));
    QTest::keyClick(vp, Qt::Key_Return);
    settle();
    box = itemBounds(*s.resolved(), shelf);
    ASSERT_TRUE(box.has_value());
    EXPECT_NEAR(box->max.x - box->min.x, 500.0, 1e-9);
    EXPECT_EQ(s.document().undoCount(), steps + 2);

    // Esc dismisses an edit without changing anything.
    dims->editGap(0);
    QTest::keyClick(vp, Qt::Key_Escape);
    settle();
    EXPECT_EQ(vp->activeTool(), nullptr);
    EXPECT_EQ(s.document().undoCount(), steps + 2);

    // Ctrl+Shift+H / V / F activate the oriented panel tools; Space cycles the base point.
    auto* vAction = w.findChild<QAction*>(QStringLiteral("actionToolVerticalPanel"));
    ASSERT_NE(vAction, nullptr);
    EXPECT_EQ(vAction->shortcut(), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_V));
    vAction->trigger();
    settle();
    auto* vertical = dynamic_cast<OrientedPanelTool*>(vp->activeTool());
    ASSERT_NE(vertical, nullptr);
    EXPECT_EQ(vertical->orientation(), furniture::PanelOrientation::VerticalSide);
    EXPECT_EQ(vertical->base(), PanelBase::Min);
    QTest::keyClick(vp, Qt::Key_Space);
    EXPECT_EQ(vertical->base(), PanelBase::Centre);
    auto* hAction = w.findChild<QAction*>(QStringLiteral("actionToolHorizontalPanel"));
    ASSERT_NE(hAction, nullptr);
    EXPECT_EQ(hAction->shortcut(), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_H));
    hAction->trigger();
    settle();
    auto* horizontal = dynamic_cast<OrientedPanelTool*>(vp->activeTool());
    ASSERT_NE(horizontal, nullptr);
    EXPECT_EQ(horizontal->orientation(), furniture::PanelOrientation::Horizontal);
    w.tools3d()->activate(0);
    EXPECT_EQ(vp->activeTool(), nullptr);
}

} // namespace
} // namespace fos::app::gui
