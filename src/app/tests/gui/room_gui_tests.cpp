// SPDX-License-Identifier: AGPL-3.0-only
// Room in the desktop app (label `gui`): a kitchen in a room with a window and a door, edited in
// the Plan view with real mouse input; the 3D view shows the room. Optional:
// FOS_APP_SHOT_DIR=<dir> writes screenshots (plan and 3D, rectangular and L-shaped room).
#include "fos/app/plan_view.hpp"
#include "fos/app/room_edit.hpp"
#include "fos/app/session.hpp"
#include "fos/app/templates.hpp"
#include "fos/viewport/viewport_widget.hpp"
#include "main_window.hpp"
#include "plan_canvas.hpp"
#include "plan_workspace.hpp"
#include "room_dialog.hpp"

#include <QPlainTextEdit>
#include <QApplication>
#include <QDir>
#include <QDoubleSpinBox>
#include <QPainter>
#include <QPushButton>
#include <QTabWidget>
#include <QTest>
#include <QTimer>

#include <gtest/gtest.h>

namespace fos::app::gui {
namespace {

void settle(int ms = 150) {
    QApplication::processEvents();
    QTest::qWait(ms);
}

void saveShot(QWidget* w, viewport::ViewportWidget* vp, const QString& name) {
    settle(250);
    QImage image = w->grab().toImage();
    if (vp != nullptr && vp->isVisible()) {
        QPainter p(&image);
        p.drawImage(vp->mapTo(w, QPoint(0, 0)), vp->grabFramebuffer());
    }
    EXPECT_FALSE(image.isNull());
    const QString dir = qEnvironmentVariable("FOS_APP_SHOT_DIR");
    if (dir.isEmpty()) return;
    QDir().mkpath(dir);
    image.save(QDir(dir).filePath(name + QStringLiteral(".png")));
}

/// Accepts the modal dialog of type T that opens while `action` runs, after `fill` set its fields.
template <class T, class Fill> void withDialog(Fill fill, const std::function<void()>& action) {
    bool seen = false;
    QTimer::singleShot(200, [&] {
        for (QWidget* w : QApplication::topLevelWidgets())
            if (auto* d = qobject_cast<T*>(w)) {
                if (!d->isVisible()) continue;
                fill(d);
                seen = true;
                d->accept();
                return;
            }
    });
    action();
    EXPECT_TRUE(seen);
}

TEST(RoomGui, KitchenInARoomPlanAndThreeD) {
    MainWindow w;
    w.resize(1500, 950);
    w.show();
    w.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&w));
    settle(300);
    Session& s = w.session();
    s.newProject();
    auto* vp = w.findChild<viewport::ViewportWidget*>();
    auto* plan = w.planWorkspace();
    auto* canvas = plan->canvas();
    ASSERT_NE(vp, nullptr);

    // A kitchen run along the north wall of a 4000 x 3000 room: base cabinets 600 wide, 560 deep.
    for (int i = 0; i < 4; ++i) {
        const auto id = s.addFromTemplate(TemplateKind::BaseCabinet);
        ASSERT_TRUE(id.ok()) << id.error().message;
        ASSERT_TRUE(applyPlanMove(s, id.value(), {400.0 + 600.0 * i, 3000.0 - 560.0}).ok());
    }
    const auto wallItem = s.addFromTemplate(TemplateKind::WallCabinet);
    ASSERT_TRUE(wallItem.ok());
    project::RoomSettings room;
    room.width = 4000;
    room.depth = 3000;
    room.height = 2500;
    room.wallThickness = 100;
    room.skirtingHeight = 0;
    room.wallColor = domain::Color{236, 232, 224};
    room.floorColor = domain::Color{190, 160, 125};
    room.floorName = "Oak parquet";
    ASSERT_TRUE(applyRoomSettings(s, room).ok());

    // Plan tab: arm "Add window", click the north wall (wall 2, y 3000..3100) near x = 2000.
    w.workspaces()->setCurrentWidget(plan);
    settle(300);
    canvas->fitToView();
    settle();
    ASSERT_TRUE(plan->addWindowButton()->isEnabled());
    plan->addWindowButton()->click();
    ASSERT_TRUE(canvas->addOpeningMode().has_value());
    withDialog<OpeningDialog>(
        [](OpeningDialog* d) {
            // Typed numbers: the offset counts from the start corner of the wall (wall 3 runs along -X,
            // so the window ends up between x = 2400 and x = 1400).
            d->findChild<QDoubleSpinBox*>("openingOffset")->setValue(1600);
            d->findChild<QDoubleSpinBox*>("openingWidth")->setValue(1000);
        },
        [&] {
            const QPointF at = canvas->toScreen({2000, 3050});
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at.toPoint());
        });
    settle();
    ASSERT_EQ(planRoom(s)->openings.size(), 1u);
    const auto window = planRoom(s)->openings[0];
    EXPECT_EQ(window.kind, project::RoomOpening::Kind::Window);
    EXPECT_EQ(window.wall, 2);
    EXPECT_NEAR(window.offset, 1600, 1e-9);
    EXPECT_NEAR(window.width, 1000, 1e-9);
    EXPECT_FALSE(canvas->addOpeningMode().has_value());

    // A door on the east wall (wall 1), typed offset.
    plan->addDoorButton()->click();
    withDialog<OpeningDialog>([](OpeningDialog* d) { d->findChild<QDoubleSpinBox*>("openingOffset")->setValue(500); },
                              [&] {
                                  const QPointF at = canvas->toScreen({4050, 1000});
                                  QTest::mouseClick(canvas, Qt::LeftButton, {}, at.toPoint());
                              });
    settle();
    ASSERT_EQ(planRoom(s)->openings.size(), 2u);
    EXPECT_EQ(planRoom(s)->openings[1].kind, project::RoomOpening::Kind::Door);
    EXPECT_EQ(planRoom(s)->openings[1].wall, 1);

    // Drag the door 300 mm further along the wall (+y) with the mouse: one undo step.
    const auto door = planRoom(s)->openings[1];
    const QPointF from = canvas->toScreen({4050, door.offset + door.width / 2});
    const QPointF to = canvas->toScreen({4050, door.offset + door.width / 2 + 300});
    QTest::mousePress(canvas, Qt::LeftButton, {}, from.toPoint());
    QTest::mouseMove(canvas, ((from + to) / 2).toPoint());
    QTest::mouseMove(canvas, to.toPoint());
    QTest::mouseRelease(canvas, Qt::LeftButton, {}, to.toPoint());
    settle();
    EXPECT_NEAR(planRoom(s)->openings[1].offset, door.offset + 300, 15.0);
    ASSERT_TRUE(s.undo().ok());
    EXPECT_NEAR(planRoom(s)->openings[1].offset, door.offset, 1e-9);
    ASSERT_TRUE(applyMoveOpening(s, door.id, door.offset + 300).ok());
    saveShot(&w, nullptr, QStringLiteral("room-plan"));

    // 3D tab: the room is shown around the kitchen.
    w.workspaces()->setCurrentWidget(vp);
    settle(300);
    vp->animateViewDirection({-0.45, -0.75, 0.5});
    settle(600);
    saveShot(&w, vp, QStringLiteral("room-3d-walls-facing-camera-hidden"));

    // Polygon (L-shaped) room through the Room dialog numbers.
    withDialog<RoomDialog>([](RoomDialog* d) {
        auto* text = d->findChild<QPlainTextEdit*>("roomOutline");
        text->setPlainText(QStringLiteral("0, 0\n4000, 0\n4000, 1500\n2000, 1500\n2000, 3000\n0, 3000"));
    }, [&] { plan->editRoomDialog(); });
    // The openings of the rectangular room do not fit the six walls: the dialog refuses until they are removed,
    // so the project room is unchanged.
    EXPECT_EQ(planRoom(s)->wallCount(), 4u);
    ASSERT_TRUE(applySetRoomOutline(s, {{0, 0}, {4000, 0}, {4000, 1500}, {2000, 1500}, {2000, 3000}, {0, 3000}}).ok());
    EXPECT_EQ(planRoom(s)->wallCount(), 6u);
    ASSERT_TRUE(applyAddOpening(s, defaultOpening(*planRoom(s), project::RoomOpening::Kind::Window, 4, 1000)).ok());
    ASSERT_TRUE(applyAddOpening(s, defaultOpening(*planRoom(s), project::RoomOpening::Kind::Door, 3, 750)).ok());
    w.workspaces()->setCurrentWidget(plan);
    settle(300);
    canvas->fitToView();
    saveShot(&w, nullptr, QStringLiteral("room-plan-l-shape"));
    w.workspaces()->setCurrentWidget(vp);
    settle(500);
    saveShot(&w, vp, QStringLiteral("room-3d-l-shape"));
}

TEST(RoomGui, RoomDialogValidatesAndBuildsTheRoom) {
    RoomDialog d(std::nullopt);
    EXPECT_TRUE(d.problem().isEmpty());
    EXPECT_NEAR(d.room().width, 4000, 1e-9);
    d.findChild<QPlainTextEdit*>("roomOutline")->setPlainText(QStringLiteral("0, 0\n4000, 3000\n4000, 0\n0, 3000"));
    EXPECT_FALSE(d.problem().isEmpty()); // bow-tie
    d.findChild<QPlainTextEdit*>("roomOutline")->setPlainText(QStringLiteral("0, 0\n3000, 0\n3000, 2000\n0, 2000"));
    EXPECT_TRUE(d.problem().isEmpty()) << d.problem().toStdString();
    EXPECT_NEAR(d.room().width, 3000, 1e-9);
    EXPECT_EQ(d.room().wallCount(), 4u);
    d.findChild<QPlainTextEdit*>("roomOutline")->setPlainText(QStringLiteral("0, 0\nabc"));
    EXPECT_FALSE(d.problem().isEmpty());
}

} // namespace
} // namespace fos::app::gui
