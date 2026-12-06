// SPDX-License-Identifier: AGPL-3.0-only
// GUI step: right-click context menu on a panel in the 3D view (Material, Edge bands, Delete),
// right drag still orbits, double-click opens the size field, F2 / Ctrl+A / Esc. main() is in
// gui_smoke_tests.cpp.
#include "context_menu.hpp"
#include "fos/furniture/panel.hpp"
#include "fos/project/panel_ops.hpp"
#include "fos/viewport/camera.hpp"
#include "fos/viewport/viewport_widget.hpp"
#include "main_window.hpp"
#include "project_browser.hpp"

#include <QAction>
#include <QApplication>
#include <QLineEdit>
#include <QMenu>
#include <QTest>
#include <QTimer>

#include <gtest/gtest.h>

namespace fos::app::gui {
namespace {

void settle(int ms = 100) {
    QApplication::processEvents();
    QTest::qWait(ms);
}

/// A pixel of the viewport where `partId` is picked (CPU picking), or (-1, -1).
QPoint pixelOf(const viewport::ViewportWidget& vp, const std::string& partId) {
    for (int y = 10; y < vp.height() - 10; y += 8)
        for (int x = 10; x < vp.width() - 10; x += 8)
            if (vp.partAt({x, y}) == partId) return {x, y};
    return {-1, -1};
}

/// Right-clicks `pos` in the viewport and triggers the menu action `name` (nullptr = just close).
/// Returns whether a menu was shown.
bool rightClickAndRun(MainWindow& w, viewport::ViewportWidget& vp, QPoint pos, const char* name) {
    bool shown = false;
    auto c = QObject::connect(w.contextMenus(), &ContextMenuController::menuAboutToShow, &w, [&shown, name](QMenu* menu) {
        shown = true;
        QTimer::singleShot(50, menu, [menu, name] {
            if (name) {
                QAction* a = menu->findChild<QAction*>(QString::fromLatin1(name));
                EXPECT_NE(a, nullptr) << name;
                if (a) {
                    EXPECT_TRUE(a->isEnabled()) << name;
                    a->trigger();
                }
            }
            menu->close();
        });
    });
    QTest::mouseClick(&vp, Qt::RightButton, Qt::NoModifier, pos);
    settle();
    QObject::disconnect(c);
    return shown;
}

TEST(ContextMenuGui, PanelMenuMaterialEdgeBandsDeleteAndKeys) {
    MainWindow w;
    w.resize(1440, 900);
    w.show();
    Session& s = w.session();
    s.newProject();
    auto panel = furniture::makePanel(domain::PartId("p1/panel"), "Shelf",
                                      domain::MaterialId(project::defaults::kParticleboard18));
    ASSERT_TRUE(s.execute(project::commands::addItem(project::Item{project::PanelItem{
                              domain::AssemblyId("p1"), geometry::Transform::identity(), std::move(panel)}}))
                    .ok());
    auto* vp = w.findChild<viewport::ViewportWidget*>(QStringLiteral("viewport"));
    ASSERT_NE(vp, nullptr);
    vp->setAnimationDuration(0);
    vp->zoomExtents();
    settle(200);
    const QPoint at = pixelOf(*vp, "p1/panel");
    ASSERT_GE(at.x(), 0) << "panel not visible in the 3D view";

    // Material ▸ MDF: one undo step, the panel is selected by the right click.
    const auto steps = s.document().undoCount();
    ASSERT_TRUE(rightClickAndRun(w, *vp, at, "ctxMaterial:mat.generic.mdf18"));
    EXPECT_EQ(s.selection().itemId, "p1");
    EXPECT_EQ(s.findPart("p1/panel")->material.str(), project::defaults::kMdf18);
    EXPECT_EQ(s.document().undoCount(), steps + 1);
    EXPECT_EQ(w.contextMenus()->lastPlan().kind, ContextTargetKind::Panel);

    // Edge bands ▸ All edges ▸ ABS 2 mm.
    ASSERT_TRUE(rightClickAndRun(w, *vp, pixelOf(*vp, "p1/panel"), "ctxEdgeAll:eb.generic.abs2"));
    for (const auto& e : project::panelProperties(*s.project().findItem("p1")->panel()).edges)
        EXPECT_EQ(e.value_or(domain::EdgeBandId("-")).str(), project::defaults::kAbs2);

    // A right DRAG orbits and opens no menu.
    const viewport::Camera before = vp->camera();
    bool shown = false;
    auto c = QObject::connect(w.contextMenus(), &ContextMenuController::menuAboutToShow, &w, [&shown](QMenu* m) {
        shown = true;
        QTimer::singleShot(0, m, &QMenu::close);
    });
    QTest::mousePress(vp, Qt::RightButton, Qt::NoModifier, {200, 200});
    for (int i = 1; i <= 6; ++i) {
        QMouseEvent move(QEvent::MouseMove, QPointF(200 + 10 * i, 200), vp->mapToGlobal(QPointF(200 + 10 * i, 200)),
                         Qt::NoButton, Qt::RightButton, Qt::NoModifier);
        QApplication::sendEvent(vp, &move);
    }
    QTest::mouseRelease(vp, Qt::RightButton, Qt::NoModifier, {260, 200});
    settle();
    QObject::disconnect(c);
    EXPECT_FALSE(shown);
    EXPECT_NE(vp->camera().viewMatrix(), before.viewMatrix());
    vp->setCamera(before);
    settle();

    // Esc in the 3D view clears the selection; Ctrl+A selects every item.
    s.selectItem("p1");
    QTest::keyClick(vp, Qt::Key_Escape);
    EXPECT_TRUE(s.selection().allItems().empty());
    w.findChild<QAction*>(QStringLiteral("actionSelectAll"))->trigger();
    EXPECT_EQ(s.selection().allItems(), (std::vector<std::string>{"p1"}));

    // Double click: Properties with the size field focused.
    s.setSelection({});
    w.contextMenus()->editPart(QStringLiteral("p1/panel"));
    settle();
    EXPECT_EQ(s.selection().itemId, "p1");
    if (QApplication::focusWidget() != nullptr)
        EXPECT_TRUE(QApplication::focusWidget()->objectName().endsWith(QStringLiteral("length")))
            << QApplication::focusWidget()->objectName().toStdString();

    // F2: inline rename in the browser.
    w.findChild<QAction*>(QStringLiteral("actionRename"))->trigger();
    settle();
    EXPECT_EQ(w.browser()->state(), QAbstractItemView::EditingState);
    QTest::keyClick(w.browser()->viewport()->focusWidget() ? w.browser()->viewport()->focusWidget() : w.browser(),
                    Qt::Key_Escape);
    settle();

    // Empty space: creation entries, no Delete.
    QPoint empty{-1, -1};
    for (int y = 20; y < vp->height() - 20 && empty.x() < 0; y += 20)
        for (int x = 20; x < vp->width() / 2 && empty.x() < 0; x += 20)
            if (vp->partAt({x, y}).empty() && !vp->viewCubeAt({x, y})) empty = {x, y};
    ASSERT_GE(empty.x(), 0);
    ASSERT_TRUE(rightClickAndRun(w, *vp, empty, nullptr));
    EXPECT_EQ(w.contextMenus()->lastPlan().kind, ContextTargetKind::Empty);
    EXPECT_TRUE(w.contextMenus()->lastPlan().has(ContextAction::DrawPanelHere));

    // Delete from the menu: removed in one undo step, undo brings it back.
    const auto beforeDelete = s.document().undoCount();
    ASSERT_TRUE(rightClickAndRun(w, *vp, pixelOf(*vp, "p1/panel"), "ctxDelete"));
    EXPECT_TRUE(s.project().items.empty());
    EXPECT_EQ(s.document().undoCount(), beforeDelete + 1);
    ASSERT_TRUE(s.undo().ok());
    EXPECT_EQ(s.project().items.size(), 1u);
}

} // namespace
} // namespace fos::app::gui
