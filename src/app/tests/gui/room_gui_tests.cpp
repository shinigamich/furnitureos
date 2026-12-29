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
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QTabWidget>
#include <QTest>
#include <QTimer>

#include <QComboBox>
#include <QLineEdit>
#include <QLocale>

#include "transform_dialog.hpp"

#include <gtest/gtest.h>

#include <cmath>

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

/// Press, move and release with the left button; `modifiers` are held during the whole drag.
void dragTo(PlanCanvas* canvas, QPointF from, QPointF to, Qt::KeyboardModifiers modifiers = {},
            const std::function<void()>& beforeRelease = {}) {
    const auto send = [&](QEvent::Type type, QPointF at, Qt::MouseButton button, Qt::MouseButtons buttons) {
        QMouseEvent e(type, at, canvas->mapToGlobal(at), button, buttons, modifiers);
        QApplication::sendEvent(canvas, &e);
    };
    send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseMove, (from + to) / 2, Qt::NoButton, Qt::LeftButton);
    send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
    if (beforeRelease) beforeRelease();
    send(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
}

void click(PlanCanvas* canvas, QPointF at) { QTest::mouseClick(canvas, Qt::LeftButton, {}, at.toPoint()); }

std::optional<PlanDimension> dimension(const PlanCanvas* canvas, PlanDimension::Kind kind) {
    for (const auto& d : canvas->dimensions())
        if (d.kind == kind) return d;
    return std::nullopt;
}

void type(PlanCanvas* canvas, const QString& text) {
    auto* edit = canvas->dimensionEditor();
    ASSERT_NE(edit, nullptr);
    edit->setText(text);
    QTest::keyClick(edit, Qt::Key_Return);
    settle();
}

TEST(RoomGui, WallsAreDraggedTypedAndSnappedInThePlan) {
    MainWindow w;
    w.resize(1500, 950);
    w.show();
    w.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&w));
    settle(300);
    Session& s = w.session();
    s.newProject();
    auto* plan = w.planWorkspace();
    auto* canvas = plan->canvas();
    const auto message = [&] { return plan->findChild<QLabel*>("planMessage")->text(); };

    // Base cabinets along the north wall, 40 mm short of it.
    std::vector<std::string> ids;
    for (int i = 0; i < 3; ++i) {
        const auto id = s.addFromTemplate(TemplateKind::BaseCabinet);
        ASSERT_TRUE(id.ok()) << id.error().message;
        ids.push_back(id.value());
    }
    project::RoomSettings room;
    room.width = 4000;
    room.depth = 3000;
    room.height = 2500;
    room.wallThickness = 100;
    ASSERT_TRUE(applyRoomSettings(s, room).ok());
    for (int i = 0; i < 3; ++i) {
        const auto before = planFootprints(s);
        const auto it = std::find_if(before.begin(), before.end(),
                                     [&](const auto& f) { return f.itemId == ids[static_cast<std::size_t>(i)]; });
        ASSERT_NE(it, before.end());
        ASSERT_TRUE(applyPlanMove(s, it->itemId, {500.0 + 600.0 * i - it->bounds.min.x, 2960.0 - it->bounds.max.y}).ok());
    }
    w.workspaces()->setCurrentWidget(plan);
    settle(300);
    canvas->fitToView();
    settle();
    const auto placements = planFootprints(s);
    const double px = canvas->pixelsPerMm();

    // Drag the east wall about 500 mm outwards: 10 mm steps, one undo step, furniture stays.
    const QPointF east = canvas->toScreen({4050, 1500});
    dragTo(canvas, east, east + QPointF(503 * px, 7), {}, [&] {
        EXPECT_EQ(planRoom(s)->width, 4000); // only a preview until the button is released
        QTest::qWait(30);
        saveShot(&w, nullptr, QStringLiteral("plan-wall-drag"));
    });
    settle();
    const double widened = planRoom(s)->width;
    EXPECT_NEAR(widened, 4500, 15);
    EXPECT_NEAR(std::fmod(widened, 10.0), 0, 1e-9);
    EXPECT_EQ(planRoom(s)->depth, 3000);
    EXPECT_EQ(canvas->selectedWall(), 1);
    for (std::size_t i = 0; i < placements.size(); ++i) EXPECT_EQ(planFootprints(s)[i].bounds, placements[i].bounds);
    ASSERT_TRUE(s.undo().ok());
    EXPECT_EQ(planRoom(s)->width, 4000);

    // Alt: free (1 mm). Esc during a drag changes nothing.
    dragTo(canvas, east, east + QPointF(503 * px, 0), Qt::AltModifier);
    settle();
    EXPECT_NEAR(planRoom(s)->width, 4503, 1.5 / px);
    ASSERT_TRUE(s.undo().ok());
    dragTo(canvas, east, east + QPointF(400 * px, 0), {}, [&] { QTest::keyClick(canvas, Qt::Key_Escape); });
    settle();
    EXPECT_EQ(planRoom(s)->width, 4000);

    // The north wall dragged close to the cabinet backs (y = 2960) snaps flush.
    const QPointF north = canvas->toScreen({3000, 3050});
    dragTo(canvas, north, north + QPointF(0, 40 * px + 4)); // overshoots by 4 px: still snaps
    settle();
    EXPECT_NEAR(planRoom(s)->depth, 2960, 1e-6);
    EXPECT_TRUE(itemsOverlappingWalls(*planRoom(s), planFootprints(s)).empty());
    ASSERT_TRUE(s.undo().ok());

    // Pushed past the backs without snapping (Alt): allowed, with a warning.
    dragTo(canvas, north, north + QPointF(0, 200 * px), Qt::AltModifier);
    settle();
    EXPECT_NEAR(planRoom(s)->depth, 2800, 1.5 / px);
    EXPECT_TRUE(message().contains("runs into a wall")) << message().toStdString();
    ASSERT_TRUE(s.undo().ok());

    // Click the south wall: its length is shown; click it and type the exact value.
    click(canvas, canvas->toScreen({3000, -50}));
    EXPECT_EQ(canvas->selectedWall(), 0);
    auto length = dimension(canvas, PlanDimension::Kind::WallLength);
    ASSERT_TRUE(length.has_value());
    EXPECT_NEAR(length->value, 4000, 1e-9);
    click(canvas, length->label.center());
    type(canvas, "4321");
    EXPECT_EQ(planRoom(s)->width, 4321);
    EXPECT_EQ(planRoom(s)->origin.x, 0);
    // Typing a digit opens the field too; Esc leaves the room alone, too short is refused.
    QTest::keyClick(canvas, Qt::Key_5);
    ASSERT_NE(canvas->dimensionEditor(), nullptr);
    EXPECT_EQ(canvas->dimensionEditor()->text(), "5");
    QTest::keyClick(canvas->dimensionEditor(), Qt::Key_Escape);
    EXPECT_EQ(canvas->dimensionEditor(), nullptr);
    QTest::keyClick(canvas, Qt::Key_5);
    type(canvas, "50");
    EXPECT_EQ(planRoom(s)->width, 4321);
    EXPECT_TRUE(message().contains("Room refused")) << message().toStdString();
    ASSERT_TRUE(s.undo().ok());
    EXPECT_EQ(planRoom(s)->width, 4000);

    // A selected window shows its distances to both corners and its width.
    ASSERT_TRUE(applyAddOpening(s, {project::RoomOpening::Kind::Window, "window-1", 0, 1000, 1200, 1200, 900}).ok());
    click(canvas, canvas->toScreen({1600, -50}));
    EXPECT_EQ(canvas->selectedOpening(), "window-1");
    EXPECT_EQ(canvas->selectedWall(), -1);
    auto end = dimension(canvas, PlanDimension::Kind::OpeningEnd);
    ASSERT_TRUE(end.has_value());
    EXPECT_NEAR(end->value, 1800, 1e-9);
    EXPECT_NEAR(dimension(canvas, PlanDimension::Kind::OpeningStart)->value, 1000, 1e-9);
    click(canvas, end->label.center());
    type(canvas, "300");
    EXPECT_NEAR(planRoom(s)->openings[0].offset, 2500, 1e-9); // 4000 - 1200 - 300
    click(canvas, dimension(canvas, PlanDimension::Kind::OpeningWidth)->label.center());
    type(canvas, "900 mm");
    EXPECT_EQ(planRoom(s)->openings[0].width, 900);
    click(canvas, dimension(canvas, PlanDimension::Kind::OpeningStart)->label.center());
    type(canvas, "250,5");
    EXPECT_NEAR(planRoom(s)->openings[0].offset, 250.5, 1e-9);

    // The east wall cannot be pushed past the window: refused, nothing changes.
    ASSERT_TRUE(applyMoveOpening(s, "window-1", 3000).ok());
    dragTo(canvas, east, east - QPointF(600 * px, 0));
    settle();
    EXPECT_EQ(planRoom(s)->width, 4000);
    EXPECT_TRUE(message().contains("window-1")) << message().toStdString();

    // Items are still selected and moved as before.
    const auto f = planFootprints(s).front();
    const QPointF centre = canvas->toScreen(f.bounds.center());
    dragTo(canvas, centre, centre + QPointF(0, 300 * px));
    settle();
    EXPECT_EQ(s.selection().itemId, f.itemId);
    EXPECT_EQ(canvas->selectedWall(), -1);
    EXPECT_NEAR(planFootprints(s).front().bounds.min.y, f.bounds.min.y - 300, 10);
}

TEST(TransformGui, AngleTakesDecimalPointAndCommaInAnyLanguage) {
    const QLocale before;
    for (const QLocale::Language language : {QLocale::English, QLocale::Ukrainian}) {
        QLocale::setDefault(QLocale(language));
        TransformDialog d({0, 0, 0}, true, 1);
        auto* edit = d.findChild<QComboBox*>(QStringLiteral("rotationAngle"))->lineEdit();
        for (const char* text : {"22.5", "22,5"}) {
            edit->clear();
            QTest::keyClicks(edit, QString::fromLatin1(text));
            EXPECT_DOUBLE_EQ(d.angle(), 22.5) << text;
        }
        edit->clear();
        QTest::keyClicks(edit, QStringLiteral("-359.5"));
        EXPECT_DOUBLE_EQ(d.angle(), -359.5);
        edit->clear();
        QTest::keyClicks(edit, QStringLiteral("400"));
        EXPECT_DOUBLE_EQ(d.angle(), 40); // more than a full turn cannot be typed
    }
    QLocale::setDefault(before);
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
    // Decimal commas, blanks and units.
    d.findChild<QPlainTextEdit*>("roomOutline")
        ->setPlainText(QString::fromUtf8("0,0\n3000,5; 0\n3000,5 мм; 2000 мм\n0 2000,5\n"));
    EXPECT_TRUE(d.problem().isEmpty()) << d.problem().toStdString();
    EXPECT_NEAR(d.room().width, 3000.5, 1e-9);
    EXPECT_NEAR(d.room().depth, 2000.5, 1e-9);
    d.findChild<QPlainTextEdit*>("roomOutline")->setPlainText(QStringLiteral("0, 0\n1, 2, 3"));
    EXPECT_FALSE(d.problem().isEmpty());
    d.findChild<QPlainTextEdit*>("roomOutline")->setPlainText(QStringLiteral("0, 0\nabc"));
    EXPECT_FALSE(d.problem().isEmpty());
}

} // namespace
} // namespace fos::app::gui
