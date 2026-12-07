// SPDX-License-Identifier: AGPL-3.0-only
// GUI step: the Projections workspace (bCAD-style 2D projection editor): tab and toolbar, view
// switcher and the aligned 3-view layout, drawing a panel, selecting and dragging an edge, typed
// edge size, nudging, selection sync with the session, delete, undo. main() is in
// gui_smoke_tests.cpp. With FOS_PROJECTION_SHOTS=<dir> it also saves screenshots of a cabinet
// and a desk (single view and 3-view, light and dark theme).
#include "fos/app/session.hpp"
#include "main_window.hpp"
#include "projection_canvas.hpp"
#include "projection_controller.hpp"
#include "projection_workspace.hpp"
#include "theme_manager.hpp"

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QImage>
#include <QStatusBar>
#include <QTabWidget>
#include <QTest>
#include <QToolBar>

#include <gtest/gtest.h>

#include <cmath>

namespace fos::app::gui {
namespace {

void settle(int ms = 100) {
    QApplication::processEvents();
    QTest::qWait(ms);
}

struct Ui {
    MainWindow w;
    ProjectionWorkspace* ws = nullptr;
    Ui() {
        w.resize(1440, 900);
        w.show();
        w.activateWindow();
        (void)QTest::qWaitForWindowActive(&w);
        settle();
        ws = w.projectionWorkspace();
        w.workspaces()->setCurrentWidget(ws);
        settle(200);
    }
    Session& s() { return w.session(); }
};

QPoint px(const ProjectionCanvas* c, geometry::Vec2 uv) { return c->toScreen(uv).toPoint(); }

void drag(QWidget* w, QPoint from, QPoint to, Qt::KeyboardModifiers mods = Qt::NoModifier) {
    QTest::mousePress(w, Qt::LeftButton, mods, from);
    QTest::mouseMove(w, from + (to - from) / 3);
    QTest::mouseMove(w, from + (to - from) * 2 / 3);
    QTest::mouseMove(w, to);
    QTest::mouseRelease(w, Qt::LeftButton, mods, to);
    settle(50);
}

/// The only free panel item's part in the canvas's projection, or nullptr.
const ProjectedPart* freePanel(const ProjectionCanvas* c) {
    for (const auto& p : c->projection().parts)
        if (!p.cabinetPart) return &p;
    return nullptr;
}

TEST(ProjectionGui, TabToolbarViewsAndAlignedThreeViewLayout) {
    Ui ui;
    ASSERT_NE(ui.ws, nullptr);
    EXPECT_TRUE(ui.ws->toolBar()->isVisible());
    ASSERT_TRUE(ui.s().newFromTemplate(TemplateKind::BaseCabinet).ok());
    settle(200);
    ProjectionCanvas* main = ui.ws->mainCanvas();
    EXPECT_FALSE(main->projection().parts.empty());
    EXPECT_EQ(main->view(), ProjectionView::Front);

    // Ctrl+2 = Top (shortcut while the workspace has the focus).
    main->setFocus();
    QTest::keyClick(main, Qt::Key_2, Qt::ControlModifier);
    settle();
    EXPECT_EQ(main->view(), ProjectionView::Top);

    // 3-view: top above front, right view to the right; a model point lines up across views.
    QTest::keyClick(main, Qt::Key_0, Qt::ControlModifier);
    settle(250);
    ASSERT_TRUE(ui.ws->threeViews());
    ProjectionCanvas *front = ui.ws->frontCanvas(), *top = ui.ws->topCanvas(), *side = ui.ws->sideCanvas();
    ASSERT_TRUE(front->isVisible() && top->isVisible() && side->isVisible());
    EXPECT_FALSE(main->isVisible());
    const geometry::Vec3 p{123, 456, 789};
    const QPoint f = front->mapTo(ui.ws, px(front, toView(ProjectionView::Front, p)));
    const QPoint t = top->mapTo(ui.ws, px(top, toView(ProjectionView::Top, p)));
    const QPoint r = side->mapTo(ui.ws, px(side, toView(ProjectionView::Right, p)));
    EXPECT_NEAR(f.x(), t.x(), 1); // same X column
    EXPECT_NEAR(f.y(), r.y(), 1); // same Z row
    EXPECT_LT(t.y(), f.y());      // top view above
    EXPECT_GT(r.x(), f.x());      // side view to the right
    // The fit shows the whole cabinet in every view.
    for (ProjectionCanvas* c : {front, top, side}) {
        const auto b = c->projection().bounds;
        const QRect box = QRect(px(c, b.min), px(c, b.max)).normalized();
        EXPECT_TRUE(c->rect().contains(box)) << fos::app::toString(c->view());
    }
    // Zooming one view zooms all (shared scale).
    const double s0 = front->pixelsPerMm();
    front->zoomAt(QPointF(50, 50), 1.5);
    EXPECT_NEAR(top->pixelsPerMm(), s0 * 1.5, 1e-9);
    EXPECT_NEAR(side->pixelsPerMm(), s0 * 1.5, 1e-9);
    QTest::keyClick(front, Qt::Key_0, Qt::ControlModifier);
    settle();
    EXPECT_FALSE(ui.ws->threeViews());
}

TEST(ProjectionGui, DrawPanelDragEdgeTypeSizeNudgeDeleteUndo) {
    Ui ui;
    ui.s().newProject();
    settle();
    ProjectionCanvas* c = ui.ws->mainCanvas();
    ui.ws->controller().camera().set(0.5, {300, 0, 300}); // 0.5 px / mm, centre (300, 300) in the front view
    ui.ws->controller().setSnapping(false);

    // Draw tool: a 400 x 300 mm rectangle (200 x 150 px) -> a frontal panel (face-on).
    ui.ws->controller().setTool(ProjectionTool::DrawPanel);
    drag(c, px(c, {100, 100}), px(c, {500, 400}));
    settle(100);
    ASSERT_EQ(ui.s().project().items.size(), 1u) << ui.w.statusBar()->currentMessage().toStdString();
    const ProjectedPart* panel = freePanel(c);
    ASSERT_NE(panel, nullptr);
    EXPECT_NEAR(panel->rect.width(), 400, 2.5);
    EXPECT_NEAR(panel->rect.height(), 300, 2.5);
    EXPECT_EQ(ui.s().selection().itemId, panel->itemId); // the new panel is selected

    // Select tool: drag the right edge 100 mm (50 px) to the right -> 500 mm wide, left edge fixed.
    ui.ws->controller().setTool(ProjectionTool::Select);
    const double left = panel->rect.min.x, right = panel->rect.max.x, midV = panel->rect.center().y;
    drag(c, px(c, {right, midV}), px(c, {right + 100, midV}));
    panel = freePanel(c);
    ASSERT_NE(panel, nullptr);
    EXPECT_NEAR(panel->rect.width(), right + 100 - left, 2.5) << ui.w.statusBar()->currentMessage().toStdString();
    EXPECT_NEAR(panel->rect.min.x, left, 1e-6);
    const double widened = panel->rect.width();

    // One undo step restores the width.
    ASSERT_TRUE(ui.s().undo().ok());
    settle();
    EXPECT_NEAR(freePanel(c)->rect.width(), right - left, 1e-6);
    ASSERT_TRUE(ui.s().redo().ok());
    settle();
    EXPECT_NEAR(freePanel(c)->rect.width(), widened, 1e-6);

    // Click the top edge (selects it), type 250 Enter: height 250, bottom edge fixed.
    panel = freePanel(c);
    const double bottom = panel->rect.min.y;
    QTest::mouseClick(c, Qt::LeftButton, Qt::NoModifier, px(c, {panel->rect.center().x, panel->rect.max.y}));
    settle();
    ASSERT_TRUE(c->selectedEdge().has_value());
    EXPECT_EQ(c->selectedEdge()->side, ViewSide::Top);
    QTest::keyClicks(c, QStringLiteral("250"));
    EXPECT_TRUE(c->entryOpen());
    QTest::keyClick(c, Qt::Key_Return);
    settle();
    panel = freePanel(c);
    EXPECT_NEAR(panel->rect.height(), 250, 1e-6) << ui.w.statusBar()->currentMessage().toStdString();
    EXPECT_NEAR(panel->rect.min.y, bottom, 1e-6);

    // Esc drops the edge; arrow keys then move the selection (1 mm, Shift 10 mm).
    QTest::keyClick(c, Qt::Key_Escape);
    EXPECT_FALSE(c->selectedEdge().has_value());
    const double x0 = freePanel(c)->rect.min.x;
    QTest::keyClick(c, Qt::Key_Right);
    QTest::keyClick(c, Qt::Key_Right, Qt::ShiftModifier);
    settle();
    EXPECT_NEAR(freePanel(c)->rect.min.x, x0 + 11, 1e-6);

    // Live dimensions of the selected panel: width and height, editable.
    c->repaint();
    ASSERT_GE(c->dimensions().size(), 2u);
    EXPECT_NEAR(c->dimensions()[0].value, freePanel(c)->rect.width(), 1e-6);
    EXPECT_TRUE(c->dimensions()[0].editable);

    // Ctrl+drag copies; Delete removes the selected copy.
    const auto mid = freePanel(c)->rect.center();
    drag(c, px(c, mid), px(c, {mid.x + 600, mid.y}), Qt::ControlModifier);
    EXPECT_EQ(ui.s().project().items.size(), 2u) << ui.w.statusBar()->currentMessage().toStdString();
    QTest::keyClick(c, Qt::Key_Delete);
    settle();
    EXPECT_EQ(ui.s().project().items.size(), 1u);
}

TEST(ProjectionGui, SelectionSyncsBothWaysAndRefusalsGoToTheStatusBar) {
    Ui ui;
    ASSERT_TRUE(ui.s().newFromTemplate(TemplateKind::BaseCabinet).ok());
    settle(250);
    ProjectionCanvas* c = ui.ws->mainCanvas();
    ui.ws->fit();
    settle();
    // Click a visible part: the session selects exactly that part.
    const ProjectedPart& nearest = c->projection().parts.back();
    QTest::mouseClick(c, Qt::LeftButton, Qt::NoModifier, px(c, nearest.rect.center()));
    settle();
    ASSERT_EQ(ui.s().selection().partIds.size(), 1u);
    const std::string clicked = ui.s().selection().partIds.front();
    EXPECT_FALSE(clicked.empty());
    // Selecting in the session (browser, 3D view) shows here: dimensions of the selection.
    ui.s().selectItem(ui.s().project().items.front().id());
    settle();
    c->repaint();
    ASSERT_GE(c->dimensions().size(), 2u);
    EXPECT_NEAR(c->dimensions()[0].value, c->projection().outlines.front().rect.width(), 1e-6);
    // Empty-space click clears the selection.
    QTest::mouseClick(c, Qt::LeftButton, Qt::NoModifier, QPoint(5, c->height() - 5));
    settle();
    EXPECT_TRUE(ui.s().selection().itemId.empty());
    // Scale refuses cabinets: one message in the status bar, project unchanged.
    ui.s().selectItem(ui.s().project().items.front().id());
    const auto rev = ui.s().revision();
    ui.ws->controller().setTool(ProjectionTool::Scale);
    QTest::mouseClick(c, Qt::LeftButton, Qt::NoModifier, px(c, c->projection().bounds.min));
    ASSERT_TRUE(c->entryOpen());
    QTest::keyClicks(c, QStringLiteral("900"));
    QTest::keyClick(c, Qt::Key_Return);
    settle();
    EXPECT_EQ(ui.s().revision(), rev);
    EXPECT_FALSE(ui.w.statusBar()->currentMessage().isEmpty());
}

void shot(QWidget* w, const QString& dir, const QString& name) {
    const QImage img = w->grab().toImage();
    ASSERT_FALSE(img.isNull());
    img.save(QDir(dir).filePath(name + QStringLiteral(".png")));
}

TEST(ProjectionGui, Screenshots) {
    const QString dir = qEnvironmentVariable("FOS_PROJECTION_SHOTS");
    if (dir.isEmpty()) GTEST_SKIP() << "FOS_PROJECTION_SHOTS not set";
    QDir().mkpath(dir);
    Ui ui;
    auto& theme = ThemeManager::instance();
    for (const auto& [kind, name] : {std::pair{TemplateKind::BaseCabinet, QStringLiteral("cabinet")},
                                     std::pair{TemplateKind::Desk, QStringLiteral("desk")}}) {
        ASSERT_TRUE(ui.s().newFromTemplate(kind).ok());
        settle(300);
        ProjectionCanvas* c = ui.ws->mainCanvas();
        // Select a part and its top edge so the handles and dimensions show.
        const ProjectedPart part = c->projection().parts.back();
        for (const auto& [mode, suffix] : {std::pair{ThemeMode::Light, QStringLiteral("light")},
                                           std::pair{ThemeMode::Dark, QStringLiteral("dark")}}) {
            theme.apply(mode);
            ui.ws->setThreeViews(false);
            ui.ws->setView(ProjectionView::Front);
            settle(250);
            ui.ws->fit();
            settle();
            ui.s().selectPart(part.partId);
            ui.ws->controller().setSelectedEdge(ProjectionEdgeKey{ProjectionView::Front, part.itemId, part.partId, ViewSide::Top});
            QTest::mouseMove(c, px(c, c->projection().parts.front().rect.center()));
            settle(150);
            shot(&ui.w, dir, name + QStringLiteral("-single-") + suffix);
            ui.ws->setThreeViews(true);
            settle(300);
            ui.s().selectItem(part.itemId);
            settle(150);
            shot(&ui.w, dir, name + QStringLiteral("-three-") + suffix);
        }
    }
    theme.apply(ThemeMode::System);
}

} // namespace
} // namespace fos::app::gui
