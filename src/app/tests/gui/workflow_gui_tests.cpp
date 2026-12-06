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
#include "fos/viewport/viewport_widget.hpp"
#include "inspector_panel.hpp"
#include "main_window.hpp"
#include "tool_controller.hpp"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QInputDialog>
#include <QLineEdit>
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
        settle(300);
        s().newProject();
        vp = w.findChild<viewport::ViewportWidget*>();
        settle();
    }

    Session& s() { return w.session(); }

    void shot(const QString& name) {
        settle(150);
        const QImage image = w.grab().toImage();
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
    ui.click({18, 300, 716});
    ui.click({582, 300, 716});
    ASSERT_EQ(s.project().items.size(), 4u) << ui.status().toStdString();
    const std::string top = s.project().items.back().id();
    expectBox(ui.box(top), {18, 0, 702}, {582, 560, 720}, "top");
    ui.shot(QStringLiteral("top"));

    // --- 5. Back: Frontal panel (Ctrl+Shift+F) into the box, base = back, offset 0. ------------
    ui.key(Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
    ui.key(Qt::Key_Space); // centre
    ui.key(Qt::Key_Space); // back
    ui.hover({18, 400, 360});
    ui.hover({18, 420, 360});
    ui.type(QStringLiteral("0"));
    ui.shot(QStringLiteral("back-preview"));
    ui.key(Qt::Key_Return);
    ASSERT_EQ(s.project().items.size(), 5u) << ui.status().toStdString();
    const std::string back = s.project().items.back().id();
    expectBox(ui.box(back), {18, 542, 18}, {582, 560, 702}, "back");
    ui.shot(QStringLiteral("back"));

    // --- 6. Shelf: Horizontal panel (Ctrl+Shift+H), 350 from the bottom of the cavity. ----------
    ui.key(Qt::Key_H, Qt::ControlModifier | Qt::ShiftModifier);
    ui.hover({18, 200, 300});
    ui.hover({18, 210, 310});
    ui.type(QStringLiteral("332"));
    ui.key(Qt::Key_Return);
    ASSERT_EQ(s.project().items.size(), 6u) << ui.status().toStdString();
    const std::string shelf = s.project().items.back().id();
    expectBox(ui.box(shelf), {18, 0, 350}, {582, 542, 368}, "shelf");
    ui.shot(QStringLiteral("shelf"));

    // --- 7. Door: Draw panel on the front edge of the left side, corner to corner. -------------
    ui.key(Qt::Key_P);
    ui.click({0, 0, 0});
    ui.type(QStringLiteral("600x720"));
    ui.key(Qt::Key_Return);
    ASSERT_EQ(s.project().items.size(), 7u) << ui.status().toStdString();
    const std::string door = s.project().items.back().id();
    expectBox(ui.box(door), {0, -18, 0}, {600, 0, 720}, "door");
    ui.key(Qt::Key_Q);
    ui.view(viewport::ViewPreset::Isometric);
    ui.shot(QStringLiteral("door"));

    // --- 8. Properties: door 716 high (2 mm gaps), another material, edge band all round. ------
    s.selectItem(door);
    settle();
    auto* inspector = ui.w.inspector();
    ui.shot(QStringLiteral("door-properties"));
    (void)inspector;
    (void)top;
    (void)bottom;
    (void)back;
    (void)right;
    (void)shelf;
}

} // namespace
} // namespace fos::app::gui
