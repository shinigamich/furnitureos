// SPDX-License-Identifier: AGPL-3.0-only
// GUI step: the bCAD-style 2D modelling tools of the Projections workspace — window / crossing
// box selection, Stretch (one undo step), Fill opening, Array, Rotate 90°, Align, Distribute,
// Move / Copy by base point -> target point, typed coordinates, object snaps (F3, modes) and the
// live gaps while moving. main() is in gui_smoke_tests.cpp. With FOS_PROJECTION_SHOTS=<dir> it
// also saves screenshots of the tools in action.
#include "fos/app/panel_tools.hpp"
#include "fos/app/session.hpp"
#include "fos/project/commands.hpp"
#include "fos/project/explode.hpp"
#include "fos/app/projection_edit.hpp"
#include "fos/app/templates.hpp"
#include "main_window.hpp"
#include "projection_canvas.hpp"
#include "projection_controller.hpp"
#include "projection_tool_options.hpp"
#include "projection_workspace.hpp"

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QStatusBar>
#include <QTabWidget>
#include <QTest>
#include <QToolBar>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

namespace fos::app::gui {
namespace {

using geometry::Vec2;
using geometry::Vec3;

void settle(int ms = 60) {
    QApplication::processEvents();
    QTest::qWait(ms);
}

struct Ui {
    MainWindow w;
    ProjectionWorkspace* ws = nullptr;
    ProjectionCanvas* c = nullptr;
    Ui() {
        w.resize(1440, 900);
        w.show();
        w.activateWindow();
        (void)QTest::qWaitForWindowActive(&w);
        settle();
        ws = w.projectionWorkspace();
        w.workspaces()->setCurrentWidget(ws);
        settle(200);
        c = ws->mainCanvas();
    }
    Session& s() { return w.session(); }
    ProjectionController& ctl() { return ws->controller(); }
    QString status() const { return w.statusBar()->currentMessage(); }
    /// 0.5 px / mm with the front view centred on (300, 350); plain grid / edge snapping off.
    void frame(bool osnap = false) {
        settle(); // the workspace fits the first parts of a project once
        ctl().camera().set(0.5, {300, 0, 350});
        ctl().setSnapping(false);
        ctl().setOsnapEnabled(osnap);
        c->setFocus();
        settle();
    }
};

QPoint px(const ProjectionCanvas* c, Vec2 uv) { return c->toScreen(uv).toPoint(); }

void drag(QWidget* w, QPoint from, QPoint to, Qt::KeyboardModifiers mods = Qt::NoModifier) {
    QTest::mousePress(w, Qt::LeftButton, mods, from);
    QTest::mouseMove(w, from + (to - from) / 3);
    QTest::mouseMove(w, from + (to - from) * 2 / 3);
    QTest::mouseMove(w, to);
    QTest::mouseRelease(w, Qt::LeftButton, mods, to);
    settle(40);
}

void click(ProjectionCanvas* c, Vec2 uv, Qt::KeyboardModifiers mods = Qt::NoModifier) {
    QTest::mouseMove(c, px(c, uv));
    QTest::mouseClick(c, Qt::LeftButton, mods, px(c, uv));
    settle(30);
}

std::string addPanel(Session& s, double length, double width, furniture::PanelOrientation o, Vec3 origin) {
    AddPanelRequest r;
    r.length = length;
    r.width = width;
    r.orientation = o;
    r.materialId = project::defaults::kParticleboard18;
    const auto id = applyAddPanel(s, r);
    EXPECT_TRUE(id.ok()) << (id.ok() ? "" : id.error().message);
    EXPECT_TRUE(s.execute(project::commands::setPlacement(id.value(), geometry::Transform::translation(origin))).ok());
    return id.value();
}

/// A carcass from free 18 mm boards, 600 wide, 400 deep, 700 high: sides x [0,18] / [582,600],
/// bottom z [0,18] and top z [682,700] between them.
struct Carcass {
    std::string left, right, bottom, top;
    explicit Carcass(Session& s) {
        using furniture::PanelOrientation;
        s.newProject();
        left = addPanel(s, 700, 400, PanelOrientation::VerticalSide, {0, 0, 0});
        right = addPanel(s, 700, 400, PanelOrientation::VerticalSide, {582, 0, 0});
        bottom = addPanel(s, 564, 400, PanelOrientation::Horizontal, {18, 0, 0});
        top = addPanel(s, 564, 400, PanelOrientation::Horizontal, {18, 0, 682});
        s.setSelection({});
    }
};

/// A frontal panel drawn in the front view (face-on), id returned.
std::string drawFront(Ui& ui, geometry::Rect2 rect) {
    DrawPanelRequest req;
    req.view = ProjectionView::Front;
    req.rect = rect;
    req.materialId = ui.ctl().newPanelMaterial();
    const auto plan = drawPanelRectCommand(ui.s().project(), req);
    EXPECT_TRUE(plan.ok()) << (plan.ok() ? "" : plan.error().message);
    EXPECT_TRUE(ui.s().execute(plan.value().command).ok());
    return plan.value().newItemId;
}

geometry::Rect2 rectOf(const ProjectionCanvas* c, const std::string& itemId) {
    geometry::Rect2 r;
    for (const auto& p : c->projection().parts)
        if (p.itemId == itemId) r.expand(p.rect);
    return r;
}

std::vector<std::string> sorted(std::vector<std::string> v) {
    std::sort(v.begin(), v.end());
    return v;
}

/// A workspace action by object name (the toolbar is re-parented to the main window).
QAction* action(Ui& ui, const char* name) {
    QAction* a = ui.ws->toolBar()->findChild<QAction*>(QString::fromLatin1(name));
    if (!a) a = ui.ws->findChild<QAction*>(QString::fromLatin1(name));
    EXPECT_NE(a, nullptr) << name;
    return a;
}

QString stepHint(Ui& ui) { return ui.ws->findChild<QLabel*>(QStringLiteral("projectionStepHint"))->text(); }

TEST(ProjectionTools, BoxSelectionWindowCrossingShiftAddsCtrlToggles) {
    Ui ui;
    Carcass k(ui.s());
    ui.frame();
    ProjectionCanvas* c = ui.c;
    ASSERT_EQ(c->projection().parts.size(), 4u);

    // Left to right = WINDOW: only the left side lies completely inside.
    drag(c, px(c, {-50, -50}), px(c, {300, 750}));
    EXPECT_EQ(ui.s().selection().allItems(), std::vector<std::string>{k.left});
    // Right to left = CROSSING: the bottom and the top touch the box too.
    drag(c, px(c, {300, 750}), px(c, {-50, -50}));
    EXPECT_EQ(sorted(ui.s().selection().allItems()), sorted({k.left, k.bottom, k.top}));
    // Shift adds (window around the right side), Ctrl toggles it out again.
    drag(c, px(c, {550, -50}), px(c, {650, 750}), Qt::ShiftModifier);
    EXPECT_EQ(ui.s().selection().allItems().size(), 4u);
    drag(c, px(c, {550, -50}), px(c, {650, 750}), Qt::ControlModifier);
    EXPECT_EQ(sorted(ui.s().selection().allItems()), sorted({k.left, k.bottom, k.top}));
    // A window over empty space clears the selection.
    drag(c, px(c, {100, 200}), px(c, {200, 300}));
    EXPECT_TRUE(ui.s().selection().allItems().empty());
}

TEST(ProjectionTools, StretchByCrossingBoxIsOneUndoStep) {
    Ui ui;
    Carcass k(ui.s());
    ui.frame();
    ProjectionCanvas* c = ui.c;
    const geometry::Rect2 bottom0 = rectOf(c, k.bottom), right0 = rectOf(c, k.right);

    QTest::keyClick(c, Qt::Key_E);
    settle();
    ASSERT_EQ(ui.ctl().tool(), ProjectionTool::Stretch);
    const QString h0 = stepHint(ui);
    // Crossing box over the right side and the right ends of the bottom and the top.
    drag(c, px(c, {550, -50}), px(c, {650, 750}));
    ASSERT_EQ(c->pickedPoints().size(), 2u);
    const QString h2 = stepHint(ui);
    click(c, {600, 350}); // base point
    ASSERT_EQ(c->pickedPoints().size(), 3u);
    const QString h3 = stepHint(ui);
    EXPECT_NE(h0, h2);
    EXPECT_NE(h2, h3);
    EXPECT_TRUE(h3.contains(QStringLiteral("Esc")));
    const auto rev = ui.s().revision();
    click(c, {700, 350}); // target: +100 mm
    EXPECT_TRUE(c->pickedPoints().empty());
    EXPECT_NEAR(rectOf(c, k.right).min.x, right0.min.x + 100, 1e-6) << ui.status().toStdString();
    EXPECT_NEAR(rectOf(c, k.bottom).width(), bottom0.width() + 100, 1e-6);
    EXPECT_NEAR(rectOf(c, k.top).width(), bottom0.width() + 100, 1e-6);
    EXPECT_NEAR(rectOf(c, k.left).min.x, 0, 1e-6);
    EXPECT_GT(ui.s().revision(), rev);
    // ONE undo step restores everything.
    ASSERT_TRUE(ui.s().undo().ok());
    settle();
    EXPECT_NEAR(rectOf(c, k.right).min.x, right0.min.x, 1e-6);
    EXPECT_NEAR(rectOf(c, k.bottom).width(), bottom0.width(), 1e-6);
    EXPECT_NEAR(rectOf(c, k.top).width(), bottom0.width(), 1e-6);
    // Esc cancels a half-done stretch; a second Esc returns to Select.
    click(c, {550, -50});
    EXPECT_EQ(c->pickedPoints().size(), 1u);
    QTest::keyClick(c, Qt::Key_Escape);
    EXPECT_TRUE(c->pickedPoints().empty());
    QTest::keyClick(c, Qt::Key_Escape);
    EXPECT_EQ(ui.ctl().tool(), ProjectionTool::Select);
}

TEST(ProjectionTools, FillOpeningHoverShowsSizeAndClickAddsPanels) {
    Ui ui;
    Carcass k(ui.s());
    ui.frame();
    ProjectionCanvas* c = ui.c;
    QTest::keyClick(c, Qt::Key_I);
    settle();
    ASSERT_EQ(ui.ctl().tool(), ProjectionTool::Fill);
    ASSERT_TRUE(ui.ws->fillOptionsBar()->isVisible());
    // Two shelves (the toolbar's options bar writes the controller's remembered options).
    ui.ws->fillOptionsBar()->count()->setValue(2);
    EXPECT_EQ(ui.ctl().fillOptions().count, 2);
    QTest::mouseMove(c, px(c, {300, 350}));
    settle();
    ASSERT_TRUE(c->hoveredOpening().has_value());
    EXPECT_NEAR(c->hoveredOpening()->rect.width(), 564, 1e-6);
    EXPECT_NEAR(c->hoveredOpening()->rect.height(), 664, 1e-6);
    EXPECT_TRUE(stepHint(ui).contains(QStringLiteral("564"))) << stepHint(ui).toStdString();
    QTest::mouseClick(c, Qt::LeftButton, Qt::NoModifier, px(c, {300, 350}));
    settle();
    EXPECT_EQ(ui.s().project().items.size(), 6u) << ui.status().toStdString();
    EXPECT_EQ(ui.s().selection().allItems().size(), 2u); // the new shelves
    ASSERT_TRUE(ui.s().undo().ok());
    settle();
    EXPECT_EQ(ui.s().project().items.size(), 4u);
    // Over a panel there is no opening; a click is refused with a message, nothing changes.
    QTest::mouseMove(c, px(c, {9, 350}));
    settle();
    EXPECT_FALSE(c->hoveredOpening().has_value());
    const auto rev = ui.s().revision();
    QTest::mouseClick(c, Qt::LeftButton, Qt::NoModifier, px(c, {9, 350}));
    settle();
    EXPECT_EQ(ui.s().revision(), rev);
    EXPECT_FALSE(ui.status().isEmpty());
    ui.ws->fillOptionsBar()->count()->setValue(1);
}

TEST(ProjectionTools, ArrayRotateAlignDistribute) {
    Ui ui;
    ui.s().newProject();
    ProjectionCanvas* c = ui.c;
    const std::string a = drawFront(ui, {{0, 0}, {400, 100}});
    ui.frame();

    // Array (A): 2 copies, step 500 to the right -> copies at +500 and +1000.
    ui.s().selectItem(a);
    QTest::keyClick(c, Qt::Key_A);
    ASSERT_TRUE(c->entryOpen());
    QTest::keyClicks(c, QStringLiteral("2"));
    QTest::keyClick(c, Qt::Key_Tab);
    QTest::keyClicks(c, QStringLiteral("500"));
    QTest::keyClick(c, Qt::Key_Return);
    settle();
    ASSERT_EQ(ui.s().project().items.size(), 3u) << ui.status().toStdString();
    const auto copies = ui.s().selection().allItems();
    ASSERT_EQ(copies.size(), 2u);
    std::vector<double> xs;
    for (const auto& id : copies) xs.push_back(rectOf(c, id).min.x);
    std::sort(xs.begin(), xs.end());
    EXPECT_NEAR(xs[0], 500, 1e-6);
    EXPECT_NEAR(xs[1], 1000, 1e-6);
    ASSERT_TRUE(ui.s().undo().ok()); // one undo step removes both copies
    settle();
    EXPECT_EQ(ui.s().project().items.size(), 1u);

    // Rotate 90° (Shift+R) about the centre of the selection: 400 x 100 -> 100 x 400.
    ui.s().selectItem(a);
    const Vec2 centre = rectOf(c, a).center();
    QTest::keyClick(c, Qt::Key_R, Qt::ShiftModifier);
    settle();
    EXPECT_NEAR(rectOf(c, a).width(), 100, 1e-6) << ui.status().toStdString();
    EXPECT_NEAR(rectOf(c, a).height(), 400, 1e-6);
    EXPECT_NEAR(rectOf(c, a).center().x, centre.x, 1e-6);
    EXPECT_NEAR(rectOf(c, a).center().y, centre.y, 1e-6);
    EXPECT_EQ(ui.ctl().tool(), ProjectionTool::Select); // Shift+R is not the Draw panel key
    QTest::keyClick(c, Qt::Key_R, Qt::ControlModifier | Qt::ShiftModifier); // and back
    settle();
    EXPECT_NEAR(rectOf(c, a).width(), 400, 1e-6);

    // Align left to the first selected item; distribute three items with equal gaps.
    const std::string b = drawFront(ui, {{250, 300}, {450, 400}});
    const std::string d = drawFront(ui, {{900, 300}, {1000, 400}});
    settle();
    ui.s().selectItems({a, b});
    action(ui, "actionProjAlignLeft")->trigger();
    settle();
    EXPECT_NEAR(rectOf(c, b).min.x, rectOf(c, a).min.x, 1e-6) << ui.status().toStdString();
    EXPECT_NEAR(rectOf(c, a).min.x, 0, 1e-6); // the first stays
    ui.s().selectItems({a, b, d});
    action(ui, "actionProjDistributeH")->trigger();
    settle();
    const auto ra = rectOf(c, a), rb = rectOf(c, b), rd = rectOf(c, d);
    EXPECT_NEAR(rb.min.x - ra.max.x, rd.min.x - rb.max.x, 1e-6) << ui.status().toStdString();
    // Distribute with two items is refused with a hint.
    ui.s().selectItems({a, b});
    const auto rev = ui.s().revision();
    action(ui, "actionProjDistributeH")->trigger();
    EXPECT_EQ(ui.s().revision(), rev);
}

TEST(ProjectionTools, MoveAndRepeatedCopyByPointsWithObjectSnapAndTypedOffset) {
    Ui ui;
    ui.s().newProject();
    ProjectionCanvas* c = ui.c;
    const std::string a = drawFront(ui, {{0, 0}, {400, 300}});
    ui.frame(true);
    ui.s().selectItem(a);

    // Move (V): base point near the corner (snapped to it), target typed relative: @500,100.
    QTest::keyClick(c, Qt::Key_V);
    ASSERT_EQ(ui.ctl().tool(), ProjectionTool::Move);
    QTest::mouseMove(c, px(c, {40, 40}));
    QTest::mouseMove(c, px(c, {6, 5}));
    settle();
    ASSERT_TRUE(c->objectSnapPoint().has_value());
    EXPECT_EQ(c->objectSnapPoint()->kind, OsnapKind::Corner);
    QTest::mouseClick(c, Qt::LeftButton, Qt::NoModifier, px(c, {6, 5}));
    settle();
    ASSERT_EQ(c->pickedPoints().size(), 1u);
    EXPECT_NEAR(c->pickedPoints()[0].x, 0, 1e-9);
    EXPECT_NEAR(c->pickedPoints()[0].y, 0, 1e-9);
    QTest::keyClicks(c, QStringLiteral("@500,100"));
    ASSERT_TRUE(c->coordinateInputOpen());
    EXPECT_EQ(c->coordinateInput()->text(), QStringLiteral("@500,100"));
    QTest::keyClick(c, Qt::Key_Return);
    settle();
    EXPECT_FALSE(c->coordinateInputOpen());
    EXPECT_NEAR(rectOf(c, a).min.x, 500, 1e-6) << ui.status().toStdString();
    EXPECT_NEAR(rectOf(c, a).min.y, 100, 1e-6);
    ASSERT_TRUE(ui.s().undo().ok()); // one step
    settle();
    EXPECT_NEAR(rectOf(c, a).min.x, 0, 1e-6);

    // Copy (C): one base point, two targets -> two copies; Esc ends the repeat.
    ui.ctl().setOsnapEnabled(false);
    QTest::keyClick(c, Qt::Key_C);
    ASSERT_EQ(ui.ctl().tool(), ProjectionTool::Copy);
    ui.s().selectItem(a);
    click(c, {0, 0});
    click(c, {0, 500});
    EXPECT_EQ(ui.s().project().items.size(), 2u) << ui.status().toStdString();
    EXPECT_EQ(c->pickedPoints().size(), 1u); // the base point stays
    click(c, {600, 500});
    EXPECT_EQ(ui.s().project().items.size(), 3u);
    EXPECT_EQ(ui.s().selection().allItems(), std::vector<std::string>{a}); // copies of the originals
    QTest::keyClick(c, Qt::Key_Escape);
    EXPECT_TRUE(c->pickedPoints().empty());
    EXPECT_EQ(ui.ctl().tool(), ProjectionTool::Copy);
    // Each copy was one undo step.
    ASSERT_TRUE(ui.s().undo().ok());
    settle();
    EXPECT_EQ(ui.s().project().items.size(), 2u);
}

TEST(ProjectionTools, CoordinateInputDrawsAPanelAndRefusalsGoToTheHint) {
    Ui ui;
    ui.s().newProject();
    ui.frame();
    ProjectionCanvas* c = ui.c;
    ui.ctl().setTool(ProjectionTool::DrawPanel);
    // First corner typed absolute, opposite corner relative.
    QTest::keyClicks(c, QStringLiteral("100,50"));
    ASSERT_TRUE(c->coordinateInputOpen());
    QTest::keyClick(c, Qt::Key_Return);
    settle();
    EXPECT_FALSE(c->coordinateInputOpen());
    QTest::keyClicks(c, QStringLiteral("@400,300"));
    ASSERT_TRUE(c->coordinateInputOpen());
    QTest::keyClick(c, Qt::Key_Return);
    settle();
    ASSERT_EQ(ui.s().project().items.size(), 1u) << ui.status().toStdString();
    const auto r = rectOf(c, ui.s().project().items.front().id());
    EXPECT_NEAR(r.min.x, 100, 1e-6);
    EXPECT_NEAR(r.min.y, 50, 1e-6);
    EXPECT_NEAR(r.width(), 400, 1e-6);
    EXPECT_NEAR(r.height(), 300, 1e-6);
    EXPECT_NEAR(c->lastPoint().x, 500, 1e-6);

    // An ambiguous text is refused: the line stays open, the hint shows the reason, nothing changes.
    const auto rev = ui.s().revision();
    QTest::keyClicks(c, QStringLiteral("1,2,3"));
    QTest::keyClick(c, Qt::Key_Return);
    settle();
    EXPECT_TRUE(c->coordinateInputOpen());
    EXPECT_TRUE(ui.ctl().hintError());
    EXPECT_FALSE(ui.ctl().hint().isEmpty());
    EXPECT_EQ(ui.s().revision(), rev);
    QTest::keyClick(c, Qt::Key_Escape);
    EXPECT_FALSE(c->coordinateInputOpen());
    EXPECT_FALSE(ui.ctl().hintError());
    // The Select tool does not open the line (digits there type an edge size).
    ui.ctl().setTool(ProjectionTool::Select);
    QTest::keyClicks(c, QStringLiteral("12"));
    EXPECT_FALSE(c->coordinateInputOpen());
}

TEST(ProjectionTools, ObjectSnapToggleModesAndMarkers) {
    Ui ui;
    ui.s().newProject();
    ProjectionCanvas* c = ui.c;
    const std::string a = drawFront(ui, {{0, 0}, {400, 300}});
    ui.frame(true);
    ui.s().selectItem(a);
    ui.ctl().setTool(ProjectionTool::Mirror);
    // Midpoint of the bottom edge.
    QTest::mouseMove(c, px(c, {204, 4}));
    settle();
    ASSERT_TRUE(c->objectSnapPoint().has_value());
    EXPECT_EQ(c->objectSnapPoint()->kind, OsnapKind::Midpoint);
    EXPECT_NEAR(c->objectSnapPoint()->point.x, 200, 1e-9);
    // F3 switches object snaps off (and on again).
    QTest::keyClick(c, Qt::Key_F3);
    settle();
    EXPECT_FALSE(ui.ctl().osnapEnabled());
    QTest::mouseMove(c, px(c, {206, 5}));
    settle();
    EXPECT_FALSE(c->objectSnapPoint().has_value());
    QTest::keyClick(c, Qt::Key_F3);
    settle();
    EXPECT_TRUE(ui.ctl().osnapEnabled());
    // The menu toggles snap kinds: without Midpoint the same point finds nothing (Nearest is off).
    QAction* mid = action(ui, "actionOsnap_Midpoint");
    ASSERT_NE(mid, nullptr);
    EXPECT_TRUE(mid->isChecked());
    mid->trigger();
    EXPECT_FALSE(ui.ctl().osnapModes().has(OsnapMode::Midpoint));
    QTest::mouseMove(c, px(c, {204, 4}));
    settle();
    EXPECT_FALSE(c->objectSnapPoint().has_value());
    QAction* nearest = action(ui, "actionOsnap_Nearest");
    nearest->trigger();
    QTest::mouseMove(c, px(c, {206, 5}));
    settle();
    ASSERT_TRUE(c->objectSnapPoint().has_value());
    EXPECT_EQ(c->objectSnapPoint()->kind, OsnapKind::Nearest);
    nearest->trigger();
    mid->trigger();
    EXPECT_EQ(ui.ctl().osnapModes().bits, OsnapModes{}.bits);
}

TEST(ProjectionTools, LiveGapsWhileDraggingAPart) {
    Ui ui;
    ui.s().newProject();
    ProjectionCanvas* c = ui.c;
    const std::string a = drawFront(ui, {{0, 0}, {400, 300}});
    drawFront(ui, {{600, 0}, {1000, 300}});
    ui.frame();
    ui.s().selectItem(a);
    const QPoint from = px(c, {200, 150}), to = px(c, {250, 150});
    QTest::mousePress(c, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(c, from + QPoint(10, 0));
    QTest::mouseMove(c, to);
    settle();
    c->repaint();
    bool found = false;
    for (const auto& d : c->dimensions())
        if (d.caption == ProjectionCanvas::tr("Gap") && std::fabs(d.value - 150) < 1.5) found = true;
    EXPECT_TRUE(found);
    QTest::mouseRelease(c, Qt::LeftButton, Qt::NoModifier, to);
    settle();
    EXPECT_NEAR(rectOf(c, a).min.x, 50, 1.5);
}

void shot(QWidget* w, const QString& dir, const QString& name) {
    const QImage img = w->grab().toImage();
    ASSERT_FALSE(img.isNull());
    img.save(QDir(dir).filePath(name + QStringLiteral(".png")));
}

TEST(ProjectionTools, Screenshots) {
    const QString dir = qEnvironmentVariable("FOS_PROJECTION_SHOTS");
    if (dir.isEmpty()) GTEST_SKIP() << "FOS_PROJECTION_SHOTS not set";
    QDir().mkpath(dir);
    Ui ui;
    Carcass k(ui.s());
    ui.ctl().camera().set(0.9, {300, 0, 350});
    ui.ctl().setSnapping(false);
    ui.ctl().setOsnapEnabled(true);
    ProjectionCanvas* c = ui.c;
    c->setFocus();
    settle(200);
    // 1. Fill opening: the opening under the cursor with its size, two shelves planned.
    ui.ctl().setTool(ProjectionTool::Fill);
    ui.ws->fillOptionsBar()->count()->setValue(2);
    QTest::mouseMove(c, px(c, {300, 350}));
    settle(150);
    shot(&ui.w, dir, QStringLiteral("tools-fill-opening"));
    ui.ws->fillOptionsBar()->count()->setValue(1);
    // 2. Stretch: crossing box picked, base point, ghost at the target and the corner snap.
    ui.ctl().setTool(ProjectionTool::Stretch);
    drag(c, px(c, {540, -60}), px(c, {660, 760}));
    click(c, {600, 700});
    QTest::mouseMove(c, px(c, {700, 702}));
    settle(150);
    shot(&ui.w, dir, QStringLiteral("tools-stretch"));
    QTest::keyClick(c, Qt::Key_Escape);
    // 3. Copy by points: base on the bottom's corner, target near the top's midpoint, gaps shown.
    ui.s().selectItem(k.bottom);
    ui.ctl().setTool(ProjectionTool::Copy);
    click(c, {18, 18});
    QTest::mouseMove(c, px(c, {18, 340}));
    settle(100);
    QTest::keyClicks(c, QStringLiteral("@0,"));
    settle(150);
    shot(&ui.w, dir, QStringLiteral("tools-copy-by-points"));
    QTest::keyClick(c, Qt::Key_Escape);
    // 4. Window box selection in progress.
    ui.ctl().setTool(ProjectionTool::Select);
    const QPoint from = px(c, {-60, -60}), to = px(c, {320, 400});
    QTest::mousePress(c, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(c, from + QPoint(20, -20));
    QTest::mouseMove(c, to);
    settle(150);
    shot(&ui.w, dir, QStringLiteral("tools-window-selection"));
    QTest::mouseRelease(c, Qt::LeftButton, Qt::NoModifier, to);
}


// Dragging the inner face of a cabinet side: the cabinet is converted to panels after one
// question per session; No changes nothing, Yes converts and resizes in one undo step.
TEST(ProjectionTools, CabinetPartEdgeAsksOnceThenConverts) {
    Ui ui;
    ASSERT_TRUE(ui.s().newFromTemplate(TemplateKind::BaseCabinet, TemplateSize{800, 820, 560}).ok());
    ui.frame();
    const std::string cabinet = ui.s().project().items.front().id();
    auto innerEdge = [&]() -> std::optional<ProjectionEdge> {
        const auto pr = projectParts(ui.s(), ProjectionView::Front);
        for (const auto& p : pr.parts)
            if (p.role == domain::PartRole::Side && std::abs(p.rect.min.x) < 1e-9) return p.edge(ViewSide::Right);
        return std::nullopt;
    };
    auto edge = innerEdge();
    ASSERT_TRUE(edge.has_value());
    ASSERT_EQ(edge->mapping.kind, EdgeEditKind::ConvertCabinet);
    int asked = 0;
    bool answer = false;
    ui.ctl().setConvertConfirmation([&](const QString& text) {
        ++asked;
        EXPECT_TRUE(text.contains(QString::fromStdString(ui.s().project().items.front().name()))) << text.toStdString();
        return answer;
    });
    const auto rev = ui.s().revision();
    // No: nothing changes.
    EXPECT_FALSE(ui.ctl().run(QStringLiteral("Resize"), moveEdgeByCommand(ui.s().project(), *edge, 7)));
    EXPECT_EQ(asked, 1);
    EXPECT_EQ(ui.s().revision(), rev);
    EXPECT_TRUE(project::canExplode(ui.s().project(), cabinet));
    // Yes: converted and resized, one undo step.
    answer = true;
    EXPECT_TRUE(ui.ctl().run(QStringLiteral("Resize"), moveEdgeByCommand(ui.s().project(), *edge, 7)));
    EXPECT_EQ(asked, 2);
    EXPECT_FALSE(project::canExplode(ui.s().project(), cabinet));
    EXPECT_TRUE(ui.status().contains(QStringLiteral("converted"))) << ui.status().toStdString();
    ASSERT_TRUE(ui.s().undo().ok());
    EXPECT_TRUE(project::canExplode(ui.s().project(), cabinet));
    // Asked once per session: the next conversion goes ahead without a question.
    edge = innerEdge();
    ASSERT_TRUE(edge.has_value());
    EXPECT_TRUE(ui.ctl().run(QStringLiteral("Resize"), moveEdgeByCommand(ui.s().project(), *edge, 7)));
    EXPECT_EQ(asked, 2);
    EXPECT_FALSE(project::canExplode(ui.s().project(), cabinet));
}

} // namespace
} // namespace fos::app::gui
