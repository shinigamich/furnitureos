// SPDX-License-Identifier: AGPL-3.0-only
// GUI workflow (label `gui`): an experienced cabinet maker builds a carcass FROM SCRATCH with the
// 3D tools and real input (no templates, no direct API calls for the modelling): 600 x 720 x 560
// from two sides, bottom, top and back, a shelf and a door; edits size / material / edge bands in
// the Properties panel, connects the panels with confirmats, groups them, places a drawing with
// dimensions in Drawing Studio and checks the cut list.
// Optional: FOS_APP_SHOT_DIR=<dir> writes a screenshot after every step.
#include "drawing_studio.hpp"
#include "drawing_studio_canvas.hpp"
#include "fos/app/edit_tools.hpp"
#include "fos/app/session.hpp"
#include "fos/project/panel_ops.hpp"
#include "fos/viewport/viewport_widget.hpp"
#include "inspector_panel.hpp"
#include "production_workspace.hpp"
#include "main_window.hpp"
#include "tool_controller.hpp"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QStatusBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QTest>
#include <QTimer>

#include <gtest/gtest.h>

#include <cmath>
#include <functional>

namespace fos::app::gui {
namespace {

using geometry::Vec3;

void settle(int ms = 120) {
    QApplication::processEvents();
    QTest::qWait(ms);
}

class Workflow {
public:
    Workflow() {
        w.resize(1500, 950);
        w.show();
        w.activateWindow();
        EXPECT_TRUE(QTest::qWaitForWindowActive(&w));
        settle(300);
        s().newProject();
        vp = w.findChild<viewport::ViewportWidget*>();
        settle();
    }

    Session& s() { return w.session(); }

    void shot(const QString& name) {
        settle(150);
        QImage image = w.grab().toImage();
        if (vp->isVisible()) {
            // The window grab leaves out what the 3D view paints over the model (tool overlays,
            // value box): put the view's own frame buffer on top.
            QPainter p(&image);
            p.drawImage(vp->mapTo(&w, QPoint(0, 0)), vp->grabFramebuffer());
        }
        EXPECT_FALSE(image.isNull());
        const QString dir = qEnvironmentVariable("FOS_APP_SHOT_DIR");
        if (dir.isEmpty()) return;
        QDir().mkpath(dir);
        image.save(QDir(dir).filePath(QStringLiteral("%1-%2.png").arg(++shots_, 2, 10, QLatin1Char('0')).arg(name)));
    }

    QPoint px(Vec3 world) const {
        auto cam = vp->camera();
        cam.setViewportSize(vp->width(), vp->height());
        const auto p = cam.projectToPixel(world);
        EXPECT_TRUE(p.has_value());
        return p ? QPoint(static_cast<int>(std::lround(p->x)), static_cast<int>(std::lround(p->y))) : QPoint();
    }
    void hover(Vec3 world) {
        QTest::mouseMove(vp, px(world));
        settle(40);
    }
    void click(Vec3 world, Qt::KeyboardModifiers mods = {}) {
        const QPoint p = px(world);
        QTest::mouseMove(vp, p);
        settle(40);
        QTest::mouseClick(vp, Qt::LeftButton, mods, p);
        settle(60);
    }
    void drag(Vec3 from, Vec3 to) {
        const QPoint a = px(from), b = px(to);
        QTest::mouseMove(vp, a);
        QTest::mousePress(vp, Qt::LeftButton, {}, a);
        for (int i = 1; i <= 6; ++i) QTest::mouseMove(vp, a + (b - a) * i / 6, 10);
        QTest::mouseRelease(vp, Qt::LeftButton, {}, b);
        settle(80);
    }
    void key(int k, Qt::KeyboardModifiers mods = {}) {
        QTest::keyClick(vp, static_cast<Qt::Key>(k), mods);
        settle(30);
    }
    void type(const QString& text) {
        QTest::keyClicks(vp, text);
        settle(30);
    }
    QString status() const { return w.statusBar()->currentMessage(); }
    /// The id of the selected item.
    std::string selected() { return s().selection().itemId; }
    std::optional<geometry::Aabb> box(const std::string& id) {
        return s().resolved() ? itemBounds(*s().resolved(), id) : std::nullopt;
    }
    /// Part under the screen point of `world` (empty: nothing).
    std::string itemAt(Vec3 world) { return s().itemOfPart(vp->partAt(px(world))); }

    void view(viewport::ViewPreset preset) {
        vp->setAnimationDuration(0);
        vp->setViewPreset(preset);
        vp->zoomExtents();
        settle(80);
    }

    MainWindow w;
    viewport::ViewportWidget* vp = nullptr;
    int shots_ = 0;
};

void expectBox(const std::optional<geometry::Aabb>& b, Vec3 min, Vec3 max, const char* what) {
    ASSERT_TRUE(b.has_value()) << what;
    EXPECT_NEAR(b->min.x, min.x, 0.01) << what;
    EXPECT_NEAR(b->min.y, min.y, 0.01) << what;
    EXPECT_NEAR(b->min.z, min.z, 0.01) << what;
    EXPECT_NEAR(b->max.x, max.x, 0.01) << what;
    EXPECT_NEAR(b->max.y, max.y, 0.01) << what;
    EXPECT_NEAR(b->max.z, max.z, 0.01) << what;
}

/// Runs `trigger`; the first modal dialog it opens is given to `answer` (then closed if still open).
void withModal(const std::function<void()>& trigger, const std::function<void(QWidget*)>& answer) {
    bool done = false;
    QTimer timer;
    timer.setInterval(50);
    QObject::connect(&timer, &QTimer::timeout, [&] {
        QWidget* modal = QApplication::activeModalWidget();
        if (!modal || done) return;
        done = true;
        QTimer::singleShot(150, modal, [modal, &answer] { answer(modal); });
    });
    timer.start();
    trigger();
    settle(200);
    timer.stop();
    EXPECT_TRUE(done) << "no dialog opened";
}

TEST(WorkflowGui, CarcassFromScratchShelfDoorConnectGroupDrawing) {
    Workflow ui;
    Session& s = ui.s();
    auto* vp = ui.vp;
    ASSERT_NE(vp, nullptr);
    ui.shot(QStringLiteral("empty"));

    // --- 1. Left side: Draw panel (P) on the side plane through the origin, typed size. --------
    vp->setFocus();
    ui.key(Qt::Key_P);
    ASSERT_NE(vp->activeTool(), nullptr) << "P did not start Draw panel";
    ui.shot(QStringLiteral("draw-panel-active"));
    ui.key(Qt::Key_Tab); // front
    ui.key(Qt::Key_Tab); // side (X = 0)
    EXPECT_TRUE(ui.status().contains(QStringLiteral("side"))) << ui.status().toStdString();
    ui.hover({0, 250, 300});
    ui.shot(QStringLiteral("side-plane"));
    ui.click({0, 0, 0});
    ui.type(QStringLiteral("560x720"));
    ui.shot(QStringLiteral("left-side-typed"));
    ui.key(Qt::Key_Return);
    ASSERT_EQ(s.project().items.size(), 1u) << ui.status().toStdString();
    const std::string left = s.project().items.front().id();
    expectBox(ui.box(left), {0, 0, 0}, {18, 560, 720}, "left side");
    ui.view(viewport::ViewPreset::Isometric);
    ui.shot(QStringLiteral("left-side"));

    // --- 2. Right side: Move tool, X lock, copy (Ctrl) 582 mm. --------------------------------
    s.selectItem(left);
    ui.key(Qt::Key_M);
    ui.key(Qt::Key_X);
    ui.click({9, 280, 360}); // base point on the left side
    ui.type(QStringLiteral("582"));
    ui.key(Qt::Key_Return, Qt::ControlModifier);
    ASSERT_EQ(s.project().items.size(), 2u) << ui.status().toStdString();
    const std::string right = s.project().items.back().id();
    expectBox(ui.box(right), {582, 0, 0}, {600, 560, 720}, "right side");
    ui.key(Qt::Key_Escape);
    ui.view(viewport::ViewPreset::Isometric);
    ui.shot(QStringLiteral("right-side"));

    // --- 3. Bottom: Panel between (B) the inner faces of the two sides, near the floor. -------
    ui.key(Qt::Key_B);
    ui.click({18, 300, 4});
    ui.click({582, 300, 4});
    ASSERT_EQ(s.project().items.size(), 3u) << ui.status().toStdString();
    const std::string bottom = s.project().items.back().id();
    expectBox(ui.box(bottom), {18, 0, 0}, {582, 560, 18}, "bottom");
    ui.shot(QStringLiteral("bottom"));

    // --- 4. Top: Panel between near the top edge. -----------------------------------------------
    ui.click({18, 300, 690});
    ui.click({582, 300, 690});
    ASSERT_EQ(s.project().items.size(), 4u) << ui.status().toStdString();
    const std::string top = s.project().items.back().id();
    expectBox(ui.box(top), {18, 0, 702}, {582, 560, 720}, "top");
    ui.shot(QStringLiteral("top"));

    // --- 5. Back: Frontal panel (Ctrl+Shift+F) into the box, base = back, offset 0, 3 mm thick
    //        (Tab to the thickness field: the 3 mm HDF of the library is used). ---------------
    ui.key(Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
    ui.key(Qt::Key_Space); // centre
    ui.key(Qt::Key_Space); // back
    ui.hover({18, 400, 360});
    ui.hover({18, 420, 360});
    ui.type(QStringLiteral("0"));
    ui.key(Qt::Key_Tab);
    ui.type(QStringLiteral("3"));
    ui.shot(QStringLiteral("back-preview"));
    ui.key(Qt::Key_Return);
    ASSERT_EQ(s.project().items.size(), 5u) << ui.status().toStdString();
    const std::string back = s.project().items.back().id();
    expectBox(ui.box(back), {18, 557, 18}, {582, 560, 702}, "back");
    ui.shot(QStringLiteral("back"));

    // --- 6. Shelf: Horizontal panel (Ctrl+Shift+H), 332 above the bottom (z 350). ---------------
    ui.key(Qt::Key_H, Qt::ControlModifier | Qt::ShiftModifier);
    ui.hover({18, 200, 300});
    ui.hover({18, 210, 310});
    ui.type(QStringLiteral("332"));
    ui.key(Qt::Key_Return);
    ASSERT_EQ(s.project().items.size(), 6u) << ui.status().toStdString();
    const std::string shelf = s.project().items.back().id();
    expectBox(ui.box(shelf), {18, 0, 350}, {582, 557, 368}, "shelf");
    ui.shot(QStringLiteral("shelf"));

    // --- 7. Door: Draw panel on the front edge of the left side, from its corner, typed size. --
    ui.key(Qt::Key_P);
    ui.click({6, 0, 6}); // the front edge face of the left side; snaps to the corner (0, 0, 0)
    ui.type(QStringLiteral("600x720"));
    ui.key(Qt::Key_Return);
    ASSERT_EQ(s.project().items.size(), 7u) << ui.status().toStdString();
    const std::string door = s.project().items.back().id();
    expectBox(ui.box(door), {0, -18, 0}, {600, 0, 720}, "door");
    ui.key(Qt::Key_Q);
    ui.view(viewport::ViewPreset::Isometric);
    ui.shot(QStringLiteral("door"));

    // --- 8. Properties: door 716 high with 2 mm gaps, MDF, ABS 2 all round. ---------------------
    s.selectItem(door);
    settle();
    auto* inspector = ui.w.inspector();
    auto edit = [&](const QString& name, const QString& text) {
        auto* e = inspector->findChild<QLineEdit*>(name);
        ASSERT_NE(e, nullptr) << name.toStdString();
        e->setFocus();
        e->selectAll();
        QTest::keyClicks(e, text);
        QTest::keyClick(e, Qt::Key_Return);
        settle();
    };
    auto choose = [&](const QString& name, const QString& data) {
        auto* c = inspector->findChild<QComboBox*>(name);
        ASSERT_NE(c, nullptr) << name.toStdString();
        const int target = c->findData(data);
        ASSERT_GE(target, 0) << data.toStdString();
        c->setFocus();
        while (c->currentIndex() != target) {
            QTest::keyClick(c, c->currentIndex() < target ? Qt::Key_Down : Qt::Key_Up);
            settle(30);
            c = inspector->findChild<QComboBox*>(name); // the inspector rebuilds after a change
            ASSERT_NE(c, nullptr);
            c->setFocus();
        }
        settle();
    };
    edit(QStringLiteral("placement:width"), QStringLiteral("716"));
    edit(QStringLiteral("placement:z"), QStringLiteral("2"));
    expectBox(ui.box(door), {0, -18, 2}, {600, 0, 718}, "door after Properties");
    choose(QStringLiteral("panelMaterial"), QString::fromLatin1(project::defaults::kMdf18));
    for (const char* side : {"L1", "L2", "W1", "W2"})
        choose(QStringLiteral("panelEdge%1").arg(QLatin1String(side)), QString::fromLatin1(project::defaults::kAbs2));
    {
        const auto* item = s.project().findItem(door);
        ASSERT_NE(item, nullptr);
        const auto props = project::panelProperties(*item->panel());
        EXPECT_EQ(props.material.str(), project::defaults::kMdf18);
        for (const auto& e : props.edges) {
            ASSERT_TRUE(e.has_value());
            EXPECT_EQ(e->str(), project::defaults::kAbs2);
        }
    }
    ui.shot(QStringLiteral("door-properties"));

    // --- 9. Connect panels: confirmats between the carcass panels (not the door / back). -------
    s.selectItem(left);
    settle();
    QAction* connectAction = ui.w.findChild<QAction*>(QStringLiteral("actionConnectPanels"));
    ASSERT_NE(connectAction, nullptr) << "no Edit > Connect panels";
    ASSERT_TRUE(connectAction->isEnabled());
    withModal([&] { connectAction->trigger(); }, [&](QWidget* modal) {
        ui.shot(QStringLiteral("connect-dialog"));
        auto* table = modal->findChild<QTableWidget*>();
        ASSERT_NE(table, nullptr);
        for (int r = 0; r < table->rowCount(); ++r) {
            const QString a = table->item(r, 0)->text(), b = table->item(r, 1)->text();
            auto* combo = qobject_cast<QComboBox*>(table->cellWidget(r, 3));
            ASSERT_NE(combo, nullptr);
            const auto* doorItem = s.project().findItem(door);
            const auto* backItem = s.project().findItem(back);
            const QString doorName = QString::fromStdString(doorItem->name());
            const QString backName = QString::fromStdString(backItem->name());
            const bool skip = a.contains(doorName) || b.contains(doorName) || a.contains(backName) || b.contains(backName);
            const int want = combo->findData(static_cast<int>(skip ? project::ConnectorType::None : project::ConnectorType::Confirmat));
            if (want >= 0) combo->setCurrentIndex(want);
        }
        modal->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    settle();
    // Without a window manager (xvfb) the main window is not re-activated after a modal dialog.
    ui.w.activateWindow();
    EXPECT_TRUE(QTest::qWaitForWindowActive(&ui.w));
    EXPECT_GE(s.project().joints.size(), 6u) << "sides x (bottom, top, shelf)";
    ui.shot(QStringLiteral("connected"));

    // --- 10. Group everything (box select in the 3D view, Ctrl+G) and set the width. -----------
    ui.key(Qt::Key_Q);
    vp->setFocus();
    {
        const QPoint a(5, 5), b(vp->width() - 5, vp->height() - 5);
        QTest::mouseMove(vp, a);
        QTest::mousePress(vp, Qt::LeftButton, {}, a);
        for (int i = 1; i <= 6; ++i) QTest::mouseMove(vp, a + (b - a) * i / 6, 10);
        QTest::mouseRelease(vp, Qt::LeftButton, {}, b);
        settle();
    }
    EXPECT_EQ(s.selection().allItems().size(), 7u) << ui.status().toStdString();
    ui.key(Qt::Key_G, Qt::ControlModifier);
    ASSERT_EQ(s.project().groups.size(), 1u) << ui.status().toStdString();
    settle();
    ui.shot(QStringLiteral("grouped"));
    auto* params = inspector->findChild<QTableWidget*>(QStringLiteral("groupParameters"));
    ASSERT_NE(params, nullptr) << "no group parameter table";
    int widthRow = -1;
    for (int r = 0; r < params->rowCount(); ++r)
        if (params->item(r, 0)->text() == QStringLiteral("width")) widthRow = r;
    ASSERT_GE(widthRow, 0);
    EXPECT_EQ(params->item(widthRow, 2)->text().left(3), QStringLiteral("600"));
    {
        params->scrollToItem(params->item(widthRow, 1));
        inspector->ensureWidgetVisible(params);
        settle();
        const QRect cell = params->visualItemRect(params->item(widthRow, 1));
        QTest::mouseClick(params->viewport(), Qt::LeftButton, {}, cell.center());
        settle(50);
        QTest::mouseDClick(params->viewport(), Qt::LeftButton, {}, cell.center());
        settle();
        QWidget* editor = QApplication::focusWidget();
        ASSERT_NE(editor, nullptr);
        if (auto* line = qobject_cast<QLineEdit*>(editor)) line->selectAll();
        QTest::keyClicks(editor, QStringLiteral("800"));
        QTest::keyClick(editor, Qt::Key_Return);
        settle();
    }
    ui.view(viewport::ViewPreset::Isometric);
    ui.shot(QStringLiteral("group-width-800"));
    const auto all = itemsBounds(*s.resolved(), s.selection().allItems());
    ASSERT_TRUE(all.ok());
    EXPECT_NEAR(all.value().size().x, 800, 0.01) << "group width 800 did not resize the carcass";

    // --- 11. Drawing Studio: a front view with two dimensions. ----------------------------------
    auto* studio = ui.w.findChild<DrawingStudio*>();
    ASSERT_NE(studio, nullptr);
    ui.w.workspaces()->setCurrentWidget(studio);
    settle(300);
    QPushButton* place = nullptr;
    for (auto* b : studio->findChildren<QPushButton*>())
        if (b->text().startsWith(QStringLiteral("Place view"))) place = b;
    ASSERT_NE(place, nullptr);
    QTest::mouseClick(place, Qt::LeftButton);
    settle();
    DraftCanvas* canvas = studio->canvas();
    QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->rect().center());
    settle(300);
    ASSERT_NE(canvas->render(), nullptr);
    ASSERT_FALSE(canvas->render()->views.empty()) << "no view placed";
    geometry::Vec2 lo{1e9, 1e9}, hi{-1e9, -1e9};
    for (const auto& seg : canvas->render()->segments)
        if (!seg.viewId.empty())
            for (const auto& p : {seg.a, seg.b}) {
                lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)};
                hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
            }
    ui.shot(QStringLiteral("drawing-view"));
    auto clickPaper = [&](geometry::Vec2 p) {
        const QPoint at = canvas->paperToWidget(p).toPoint();
        QTest::mouseMove(canvas, at);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at);
        settle(60);
    };
    QAction* hDim = nullptr;
    QAction* vDim = nullptr;
    for (auto* a : studio->findChildren<QAction*>()) {
        if (a->toolTip() == QStringLiteral("Horizontal dimension")) hDim = a;
        if (a->toolTip() == QStringLiteral("Vertical dimension")) vDim = a;
    }
    ASSERT_NE(hDim, nullptr);
    ASSERT_NE(vDim, nullptr);
    const std::size_t before = studio->document().sheets.empty() ? 0 : studio->document().sheets[0].entities.size();
    hDim->trigger();
    clickPaper(lo);
    clickPaper({hi.x, lo.y});
    clickPaper({(lo.x + hi.x) / 2, lo.y - 15});
    vDim->trigger();
    clickPaper({hi.x, lo.y});
    clickPaper(hi);
    clickPaper({hi.x + 15, (lo.y + hi.y) / 2});
    settle(200);
    ASSERT_FALSE(studio->document().sheets.empty());
    EXPECT_EQ(studio->document().sheets[0].entities.size(), before + 2);
    std::vector<double> measured;
    for (const auto& e : canvas->render()->entities)
        if (e.measure) measured.push_back(e.measure->value);
    ASSERT_EQ(measured.size(), 2u);
    EXPECT_NEAR(measured[0], 800, 0.5);
    // The door corners (2 mm gaps) lie 2 mm (a fraction of a paper mm) from the carcass corners:
    // the snap may take either.
    EXPECT_NEAR(measured[1], 719, 1.01);
    ui.shot(QStringLiteral("drawing-dimensions"));

    // --- 12. Cut list: 8 parts with the intended sizes. -----------------------------------------
    ui.w.workspaces()->setCurrentWidget(ui.w.productionWorkspace());
    settle(300);
    ui.shot(QStringLiteral("cut-list"));
    const auto& cut = s.productionReports().cutList;
    int parts = 0;
    for (const auto& row : cut.rows) parts += row.quantity;
    EXPECT_EQ(parts, 7);
    bool doorRow = false;
    for (const auto& row : cut.rows)
        if (row.materialId.str() == project::defaults::kMdf18 && std::abs(row.length - 800) < 0.01 &&
            std::abs(row.width - 716) < 0.01)
            doorRow = true;
    EXPECT_TRUE(doorRow) << "the door (MDF, 800 x 716 after the width change) is not in the cut list";
    (void)top;
    (void)bottom;
    (void)right;
    (void)shelf;
}

} // namespace
} // namespace fos::app::gui
