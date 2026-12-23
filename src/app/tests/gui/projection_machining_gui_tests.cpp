// SPDX-License-Identifier: AGPL-3.0-only
// GUI step: machining, shape and measure tools of the Projections workspace driven by real mouse
// and key events, the conversion of cabinets, hide / isolate shared with the 3D view and the
// grouped toolbar. main() is in gui_smoke_tests.cpp. With FOS_PROJECTION_SHOTS=<dir> it also saves
// screenshots of the tools.
#include "value_box.hpp"
#include "fos/app/panel_tools.hpp"
#include "fos/app/projection_edit.hpp"
#include "fos/app/session.hpp"
#include "fos/app/templates.hpp"
#include "fos/project/commands.hpp"
#include "fos/project/explode.hpp"
#include "fos/viewport/viewport_widget.hpp"
#include "main_window.hpp"
#include "projection_canvas.hpp"
#include "projection_controller.hpp"
#include "projection_tool_options.hpp"
#include "projection_workspace.hpp"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QImage>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QSpinBox>
#include <QStatusBar>
#include <QTabWidget>
#include <QTest>
#include <QToolBar>
#include <QToolButton>
#include <QTranslator>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace fos::app::gui {
namespace {

using geometry::Rect2;
using geometry::Vec2;

void settle(int ms = 40) {
    QApplication::processEvents();
    QTest::qWait(ms);
}

QPoint px(const ProjectionCanvas* c, Vec2 uv) { return c->toScreen(uv).toPoint(); }

struct Ui {
    MainWindow w;
    ProjectionWorkspace* ws = nullptr;
    ProjectionCanvas* c = nullptr;
    explicit Ui(QSize size = {1440, 900}) {
        w.resize(size);
        w.show();
        w.activateWindow();
        (void)QTest::qWaitForWindowActive(&w);
        settle();
        ws = w.projectionWorkspace();
        w.workspaces()->setCurrentWidget(ws);
        settle(200);
        c = ws->mainCanvas();
        ctl().setToolValues({});
    }
    Session& s() { return w.session(); }
    ProjectionController& ctl() { return ws->controller(); }
    std::string status() const { return w.statusBar()->currentMessage().toStdString(); }
    /// `scale` px / mm with (u, v) = `centre` in the middle of the front view; grid snapping off.
    void frame(double scale = 1.0, Vec2 centre = {300, 200}) {
        settle();
        // Whole pixels on whole millimetres: half a pixel aside when the canvas has an odd size.
        const double half = 0.5 / scale;
        ctl().camera().set(scale, {centre.x + (c->width() % 2 ? half : 0), 0, centre.y + (c->height() % 2 ? half : 0)});
        ctl().setSnapping(false);
        ctl().setOsnapEnabled(false);
        c->setFocus();
        settle();
    }
    void key(Qt::Key k, Qt::KeyboardModifiers mods = Qt::NoModifier) {
        QTest::keyClick(c, k, mods);
        settle(20);
    }
    void type(const char* text) {
        QTest::keyClicks(c, QString::fromLatin1(text));
        key(Qt::Key_Return);
    }
    void move(Vec2 uv) {
        QTest::mouseMove(c, px(c, uv));
        settle(20);
    }
    void click(Vec2 uv, Qt::KeyboardModifiers mods = Qt::NoModifier) {
        QTest::mouseMove(c, px(c, uv));
        QTest::mouseClick(c, Qt::LeftButton, mods, px(c, uv));
        settle(20);
    }
    /// Mouse move with the button (and `mods`) held; QTest::mouseMove knows no modifiers.
    void dragMove(QPoint to, Qt::KeyboardModifiers mods) {
        QMouseEvent e(QEvent::MouseMove, QPointF(to), QPointF(c->mapToGlobal(to)), Qt::NoButton, Qt::LeftButton, mods);
        QApplication::sendEvent(c, &e);
    }
    void copyDrag(Vec2 a, Vec2 b) {
        const QPoint from = px(c, a), to = px(c, b);
        QTest::mousePress(c, Qt::LeftButton, Qt::ControlModifier, from);
        dragMove(from + (to - from) / 2, Qt::ControlModifier);
        dragMove(to, Qt::ControlModifier);
        QTest::mouseRelease(c, Qt::LeftButton, Qt::ControlModifier, to);
        settle(20);
    }
    void drag(Vec2 a, Vec2 b) {
        const QPoint from = px(c, a), to = px(c, b);
        QTest::mouseMove(c, from);
        QTest::mousePress(c, Qt::LeftButton, Qt::NoModifier, from);
        QTest::mouseMove(c, from + (to - from) / 2);
        QTest::mouseMove(c, to);
        QTest::mouseRelease(c, Qt::LeftButton, Qt::NoModifier, to);
        settle(20);
    }
    void undo() {
        ASSERT_TRUE(s().undo().ok());
        settle(20);
    }
    /// Clicks the painted distance label next to the edge on `side` of the panel rectangle.
    bool clickDistance(double value) {
        c->repaint();
        for (const auto& d : c->dimensions())
            if (d.editable && std::fabs(d.value - value) < 1e-6) {
                QTest::mouseClick(c, Qt::LeftButton, Qt::NoModifier, d.label.center().toPoint());
                settle(20);
                return c->entryOpen();
            }
        return false;
    }
};

QAction* action(Ui& ui, const char* name) {
    QAction* a = ui.ws->findChild<QAction*>(QString::fromLatin1(name));
    EXPECT_NE(a, nullptr) << name;
    return a;
}

/// A panel drawn as `rect` in the front view; returns its item id.
std::string drawFront(Ui& ui, Rect2 rect, double depth = 0) {
    DrawPanelRequest req;
    req.view = ProjectionView::Front;
    req.rect = rect;
    req.depth = depth;
    req.materialId = ui.ctl().newPanelMaterial();
    const auto plan = drawPanelRectCommand(ui.s().project(), req);
    EXPECT_TRUE(plan.ok()) << (plan.ok() ? "" : plan.error().message);
    EXPECT_TRUE(ui.s().execute(plan.value().command).ok());
    return plan.value().newItemId;
}

const std::vector<project::PanelOperation>& ops(Ui& ui, const std::string& id) {
    return ui.s().project().findItem(id)->panel()->operations;
}

std::vector<ProjectedMachining> features(Ui& ui) {
    std::vector<ProjectedMachining> out;
    for (const auto& p : ui.c->machining()) out.insert(out.end(), p.features.begin(), p.features.end());
    return out;
}

/// Area of the only part's outline in the view (its rectangle when it has no shape).
double outlineArea(Ui& ui) {
    const auto& p = ui.c->projection().parts.front();
    return p.contour.empty() ? p.rect.area() : std::fabs(geometry::signedArea(p.contour));
}

TEST(ProjectionMachiningGui, HolePlaceDistanceDragEditDelete) {
    Ui ui;
    ui.s().newProject();
    const std::string id = drawFront(ui, {{0, 0}, {600, 400}});
    ui.frame();

    ui.key(Qt::Key_D);
    ASSERT_EQ(ui.ctl().tool(), ProjectionTool::Hole);
    EXPECT_TRUE(ui.ws->machiningOptionsBar()->isVisible());
    EXPECT_TRUE(ui.ws->machiningOptionsBar()->centred()->isChecked()); // on by default
    // Hovering shows the live distances: 100 left, 500 right, 50 below, 350 above.
    ui.move({100, 50});
    ui.c->repaint();
    std::vector<double> shown;
    for (const auto& d : ui.c->dimensions()) shown.push_back(std::round(d.value));
    std::sort(shown.begin(), shown.end());
    EXPECT_EQ(shown, (std::vector<double>{50, 100, 350, 500}));

    ui.click({100, 50});
    ASSERT_EQ(ops(ui, id).size(), 1u) << ui.status();
    ASSERT_EQ(features(ui).size(), 1u);
    EXPECT_NEAR(features(ui)[0].centre.x, 100, 1e-6);
    EXPECT_NEAR(features(ui)[0].centre.y, 50, 1e-6);
    EXPECT_NEAR(features(ui)[0].diameter, 5, 1e-9);
    EXPECT_NEAR(features(ui)[0].depth, 13, 1e-9);
    ui.undo(); // one step
    EXPECT_TRUE(ops(ui, id).empty());
    ASSERT_TRUE(ui.s().redo().ok());
    settle();

    // Esc: Select; click the hole, then its left distance, type 37.
    ui.key(Qt::Key_Escape);
    ASSERT_EQ(ui.ctl().tool(), ProjectionTool::Select);
    ui.click({100, 50});
    ASSERT_TRUE(ui.c->selectedMachining().has_value());
    ASSERT_TRUE(ui.clickDistance(100));
    ui.type("37");
    ASSERT_TRUE(ui.c->selectedMachining().has_value()) << ui.status();
    EXPECT_NEAR(ui.c->selectedMachining()->centre.x, 37, 1e-6);
    EXPECT_NEAR(ui.c->selectedMachining()->centre.y, 50, 1e-6);

    // Drag it by (+60, +20); one undo step brings it back.
    ui.drag({37, 50}, {97, 70});
    ASSERT_TRUE(ui.c->selectedMachining().has_value()) << ui.status();
    EXPECT_NEAR(ui.c->selectedMachining()->centre.x, 97, 1e-6);
    EXPECT_NEAR(ui.c->selectedMachining()->centre.y, 70, 1e-6);
    ui.undo();
    EXPECT_NEAR(features(ui)[0].centre.x, 37, 1e-6);
    // An arrow key moves the hole, not the panel.
    ui.key(Qt::Key_Right);
    EXPECT_NEAR(features(ui)[0].centre.x, 38, 1e-6);
    EXPECT_NEAR(ui.c->projection().parts.front().rect.min.x, 0, 1e-9);

    // Double-click: diameter 8, depth 0 = through.
    QTest::mouseDClick(ui.c, Qt::LeftButton, Qt::NoModifier, px(ui.c, {38, 50}));
    settle();
    ASSERT_TRUE(ui.c->entryOpen());
    QTest::keyClicks(ui.c, QStringLiteral("8"));
    ui.key(Qt::Key_Tab);
    ui.type("0");
    EXPECT_NEAR(features(ui)[0].diameter, 8, 1e-9) << ui.status();
    EXPECT_TRUE(features(ui)[0].through);

    // Del removes the hole and leaves the panel.
    ui.key(Qt::Key_Delete);
    EXPECT_TRUE(ops(ui, id).empty()) << ui.status();
    ASSERT_NE(ui.s().project().findItem(id), nullptr);
    ui.undo();
    EXPECT_EQ(ops(ui, id).size(), 1u);
}

TEST(ProjectionMachiningGui, DraggingABoardByAnUnselectedHoleMovesTheBoard) {
    Ui ui;
    ui.s().newProject();
    drawFront(ui, {{0, 0}, {600, 400}});
    ui.frame();
    ui.ctl().setTool(ProjectionTool::Hole);
    ui.click({100, 100});
    ui.key(Qt::Key_Escape);
    ui.key(Qt::Key_Escape); // clears the selected hole
    ASSERT_FALSE(ui.ctl().selectedFeature().has_value());
    ui.drag({100, 100}, {150, 100});
    EXPECT_NEAR(ui.c->projection().parts.front().rect.min.x, 50, 1e-6) << ui.status();
    EXPECT_NEAR(features(ui)[0].centre.x, 150, 1e-6); // moved with the board
}

TEST(ProjectionMachiningGui, CountsAreShownWithoutAUnit) {
    ValueFields f;
    f.define({{QStringLiteral("Pitch"), ValueKind::Length, 32, {}}, {QStringLiteral("Count"), ValueKind::Count, 5, {}}});
    EXPECT_EQ(valueBoxSummary(QStringLiteral("Hole row"), f), QStringLiteral("Hole row: Pitch 32.0 mm, Count 5"));
}

TEST(ProjectionMachiningGui, HoleRowGrooveAndPocket) {
    Ui ui;
    ui.s().newProject();
    const std::string id = drawFront(ui, {{0, 0}, {600, 400}});
    ui.frame();

    // Three holes at the 32 mm pitch towards the right; the second click may be off the line.
    ui.key(Qt::Key_D, Qt::ShiftModifier);
    ASSERT_EQ(ui.ctl().tool(), ProjectionTool::HoleRow);
    EXPECT_DOUBLE_EQ(ui.ws->machiningOptionsBar()->pitch()->value(), 32.0);
    ui.ws->machiningOptionsBar()->count()->setValue(3);
    ui.click({100, 50});
    EXPECT_EQ(ui.c->pickedPoints().size(), 1u);
    ui.click({300, 58});
    ASSERT_EQ(ops(ui, id).size(), 1u) << ui.status();
    ASSERT_EQ(features(ui).size(), 3u);
    for (int k = 0; k < 3; ++k) {
        EXPECT_NEAR(features(ui)[std::size_t(k)].centre.x, 100 + 32 * k, 1e-6);
        EXPECT_NEAR(features(ui)[std::size_t(k)].centre.y, 50, 1e-6);
    }
    ui.undo();
    EXPECT_TRUE(features(ui).empty());

    // Groove 10 wide, 6 deep from (50, 300) to (550, 300): x 50..550, y 295..305.
    ui.key(Qt::Key_J);
    ASSERT_EQ(ui.ctl().tool(), ProjectionTool::Groove);
    ui.ws->machiningOptionsBar()->width()->setValue(10);
    ui.ws->machiningOptionsBar()->depth()->setValue(6);
    ui.click({50, 300});
    ui.click({550, 300});
    ASSERT_EQ(features(ui).size(), 1u) << ui.status();
    EXPECT_EQ(features(ui)[0].kind, MachiningKind::Groove);
    EXPECT_NEAR(features(ui)[0].rect.min.x, 50, 1e-6);
    EXPECT_NEAR(features(ui)[0].rect.max.x, 550, 1e-6);
    EXPECT_NEAR(features(ui)[0].rect.min.y, 295, 1e-6);
    EXPECT_NEAR(features(ui)[0].rect.max.y, 305, 1e-6);
    EXPECT_NEAR(features(ui)[0].depth, 6, 1e-9);
    // 300 mm from the bottom, typed to 380: 20 mm from the top.
    ui.key(Qt::Key_Escape);
    ASSERT_TRUE(ui.clickDistance(300));
    ui.type("380");
    EXPECT_NEAR(features(ui)[0].centre.y, 380, 1e-6) << ui.status();
    ui.undo();
    ui.undo();
    EXPECT_TRUE(features(ui).empty());

    // Pocket by a typed size: from (200, 100) towards the upper right, 100 x 60.
    ui.key(Qt::Key_J, Qt::ShiftModifier);
    ASSERT_EQ(ui.ctl().tool(), ProjectionTool::Pocket);
    ui.click({200, 100});
    ui.move({260, 130});
    ui.type("100x60");
    ASSERT_EQ(features(ui).size(), 1u) << ui.status();
    EXPECT_EQ(features(ui)[0].kind, MachiningKind::Pocket);
    EXPECT_NEAR(features(ui)[0].rect.min.x, 200, 1e-6);
    EXPECT_NEAR(features(ui)[0].rect.min.y, 100, 1e-6);
    EXPECT_NEAR(features(ui)[0].rect.max.x, 300, 1e-6);
    EXPECT_NEAR(features(ui)[0].rect.max.y, 160, 1e-6);
    // A pocket reaching outside the panel is refused and changes nothing.
    const auto rev = ui.s().revision();
    ui.drag({550, 100}, {650, 200});
    EXPECT_EQ(ui.s().revision(), rev);
    EXPECT_NE(ui.status().find("refused"), std::string::npos) << ui.status();
}

TEST(ProjectionMachiningGui, EdgeDrillingIsCentredInTheThickness) {
    Ui ui;
    ui.s().newProject();
    // A thin strip drawn in the front view: a horizontal board 600 long, 18 thick, seen edge-on.
    const std::string id = drawFront(ui, {{0, 0}, {600, 18}});
    ui.frame(2.0, {300, 9});
    ui.key(Qt::Key_D);
    ui.click({100, 5});
    ASSERT_EQ(features(ui).size(), 1u) << ui.status();
    EXPECT_NEAR(features(ui)[0].centre.x, 100, 1e-6);
    EXPECT_NEAR(features(ui)[0].centre.y, 9, 1e-6);
    EXPECT_NE(features(ui)[0].face, domain::Face::A);
    EXPECT_NE(features(ui)[0].face, domain::Face::B);
    // Dragged along and across: it stays in the middle of the thickness.
    ui.key(Qt::Key_Escape);
    ui.drag({100, 9}, {150, 12});
    EXPECT_NEAR(features(ui)[0].centre.x, 150, 1e-6) << ui.status();
    EXPECT_NEAR(features(ui)[0].centre.y, 9, 1e-6);
    // Option off: the hole goes where it was clicked.
    ui.key(Qt::Key_D);
    ui.ws->machiningOptionsBar()->centred()->setChecked(false);
    ui.click({300, 5});
    ASSERT_EQ(ops(ui, id).size(), 2u) << ui.status();
    EXPECT_NEAR(features(ui)[1].centre.y, 5, 1e-6);
}

TEST(ProjectionMachiningGui, ShapeCornersNotchOpeningsReset) {
    Ui ui;
    ui.s().newProject();
    const std::string id = drawFront(ui, {{0, 0}, {600, 400}});
    ui.frame();
    const double full = 600.0 * 400.0;

    // Round corner: the corner near the cursor lights up; radius 40 removes (1 - pi/4) 40^2.
    ui.key(Qt::Key_W);
    ASSERT_EQ(ui.ctl().tool(), ProjectionTool::RoundCorner);
    ui.move({300, 200});
    EXPECT_FALSE(ui.c->hoveredCorner().has_value());
    ui.move({5, 4});
    ASSERT_TRUE(ui.c->hoveredCorner().has_value());
    EXPECT_NEAR(ui.c->hoveredCorner()->x, 0, 1e-9);
    EXPECT_NEAR(ui.c->hoveredCorner()->y, 0, 1e-9);
    ui.click({5, 4});
    ASSERT_TRUE(ui.c->entryOpen());
    ui.type("40");
    const double cut = (1 - std::numbers::pi / 4) * 1600;
    EXPECT_NEAR(outlineArea(ui), full - cut, 30) << ui.status(); // the drawn arc is a polygon (0.5 mm)
    // The radius is remembered: Enter alone rounds the next corner the same.
    ui.click({596, 4});
    ASSERT_TRUE(ui.c->entryOpen());
    ui.key(Qt::Key_Return);
    EXPECT_NEAR(outlineArea(ui), full - 2 * cut, 60) << ui.status();
    ui.undo();
    ui.undo();
    EXPECT_DOUBLE_EQ(outlineArea(ui), full);

    // Chamfer: one value = both; 30 x 30 / 2 = 450. Two values: 30 along the bottom, 20 up: 300.
    ui.key(Qt::Key_W, Qt::ShiftModifier);
    ASSERT_EQ(ui.ctl().tool(), ProjectionTool::Chamfer);
    ui.click({3, 3});
    ui.type("30");
    EXPECT_NEAR(outlineArea(ui), full - 450, 1e-3) << ui.status();
    ui.undo();
    ui.click({3, 3});
    QTest::keyClicks(ui.c, QStringLiteral("30"));
    ui.key(Qt::Key_Tab);
    ui.type("20");
    EXPECT_NEAR(outlineArea(ui), full - 300, 1e-3) << ui.status();
    bool alongBottom = false, up = false;
    for (const Vec2& v : ui.c->projection().parts.front().contour.vertices) {
        alongBottom = alongBottom || geometry::length(v - Vec2{30, 0}) < 1e-6;
        up = up || geometry::length(v - Vec2{0, 20}) < 1e-6;
    }
    EXPECT_TRUE(alongBottom);
    EXPECT_TRUE(up);
    ui.undo();

    // Notch: the drag over the upper right corner overlaps the panel by 100 x 100.
    ui.key(Qt::Key_N);
    ASSERT_EQ(ui.ctl().tool(), ProjectionTool::Notch);
    ui.drag({500, 300}, {650, 440});
    EXPECT_NEAR(outlineArea(ui), full - 10000, 1e-3) << ui.status();
    // Typed: from the snapped lower left corner, 80 x 50.
    ui.ctl().setOsnapEnabled(true);
    ui.click({4, 3});
    ui.move({40, 30});
    ui.type("80x50");
    EXPECT_NEAR(outlineArea(ui), full - 10000 - 4000, 1e-3) << ui.status();
    ui.ctl().setOsnapEnabled(false);
    ui.undo();
    ui.undo();
    EXPECT_DOUBLE_EQ(outlineArea(ui), full);

    // Opening rectangle, then a circle of diameter 80.
    ui.key(Qt::Key_N, Qt::ShiftModifier);
    ASSERT_EQ(ui.ctl().tool(), ProjectionTool::OpeningRect);
    ui.drag({100, 100}, {250, 200});
    ASSERT_EQ(ui.c->openings().size(), 1u) << ui.status();
    EXPECT_NEAR(ui.c->openings()[0].rect.min.x, 100, 1e-6);
    EXPECT_NEAR(ui.c->openings()[0].rect.max.y, 200, 1e-6);
    action(ui, "actionProjOpeningCircle")->trigger();
    ui.c->setFocus();
    ui.click({400, 200});
    ASSERT_TRUE(ui.c->entryOpen());
    ui.type("80");
    ASSERT_EQ(ui.c->openings().size(), 2u) << ui.status();
    EXPECT_NEAR(ui.c->openings()[1].rect.width(), 80, 0.5);
    EXPECT_NEAR(ui.c->openings()[1].rect.center().x, 400, 0.5);
    // Second click instead of typing: 30 mm from the centre = diameter 60.
    ui.click({500, 300});
    ui.click({530, 300});
    ASSERT_EQ(ui.c->openings().size(), 3u) << ui.status();
    EXPECT_NEAR(ui.c->openings()[2].rect.width(), 60, 0.5);

    // Select the rectangle and delete it: the circles stay, one undo step.
    ui.key(Qt::Key_S);
    ui.click({150, 150});
    ASSERT_TRUE(ui.ctl().selectedFeature().has_value());
    EXPECT_EQ(ui.ctl().selectedFeature()->cutout, 0);
    ui.key(Qt::Key_Delete);
    ASSERT_EQ(ui.c->openings().size(), 2u) << ui.status();
    EXPECT_NEAR(ui.c->openings()[0].rect.width(), 80, 0.5);
    ASSERT_NE(ui.s().project().findItem(id), nullptr);
    ui.undo();
    EXPECT_EQ(ui.c->openings().size(), 3u);

    // Reset shape (in the Shape menu).
    auto* shape = ui.ws->toolBar()->findChild<QToolButton*>(QStringLiteral("projectionShapeGroup"));
    ASSERT_NE(shape, nullptr);
    QAction* reset = action(ui, "actionProjResetShape");
    ASSERT_TRUE(shape->menu()->actions().contains(reset));
    reset->trigger();
    settle();
    EXPECT_TRUE(ui.c->openings().empty()) << ui.status();
    EXPECT_FALSE(ui.s().project().findItem(id)->panel()->panel.contour.has_value());
}

TEST(ProjectionMachiningGui, CabinetPartsConvertInOneUndoStep) {
    Ui ui;
    ASSERT_TRUE(ui.s().newFromTemplate(TemplateKind::BaseCabinet, TemplateSize{800, 820, 560}).ok());
    ui.frame(0.8, {400, 410});
    const std::string cabinet = ui.s().project().items.front().id();
    const std::size_t undoDepthItems = ui.s().project().items.size();
    ASSERT_EQ(undoDepthItems, 1u);
    int asked = 0;
    bool answer = false;
    ui.ctl().setConvertConfirmation([&](const QString&) {
        ++asked;
        return answer;
    });
    // The part nearest to the viewer under the point (200, 400): a front.
    const auto top = hitTest(ui.c->projection(), {200, 400}, 1.0);
    ASSERT_FALSE(top.partId.empty());
    const std::string part = top.partId;
    const Rect2 r = ui.c->projection().findPart(part)->rect;
    const auto count = [&] {
        for (const auto& p : ui.c->machining())
            if (p.partId == part) return p.features.size();
        return std::size_t{0};
    };
    const std::size_t before = count();

    ui.key(Qt::Key_D);
    const auto rev = ui.s().revision();
    ui.click({200, 400});
    EXPECT_EQ(asked, 1);
    EXPECT_EQ(ui.s().revision(), rev); // No: nothing changed
    answer = true;
    ui.click({200, 400});
    EXPECT_EQ(asked, 2);
    EXPECT_FALSE(project::canExplode(ui.s().project(), cabinet)) << ui.status();
    EXPECT_EQ(count(), before + 1);
    EXPECT_NEAR(ui.c->selectedMachining().value().centre.x, 200, 1.0); // a pixel is 1.25 mm
    ui.undo(); // ONE step brings the cabinet back
    EXPECT_TRUE(project::canExplode(ui.s().project(), cabinet));
    EXPECT_EQ(count(), before);

    // Rounding a corner of the same part converts too (no second question).
    ui.key(Qt::Key_W);
    ui.click({r.min.x + 3, r.max.y - 3});
    ASSERT_TRUE(ui.c->entryOpen());
    ui.type("50");
    EXPECT_EQ(asked, 2);
    EXPECT_FALSE(project::canExplode(ui.s().project(), cabinet)) << ui.status();
    EXPECT_FALSE(ui.c->projection().findPart(part)->contour.empty());
    ui.undo();
    EXPECT_TRUE(project::canExplode(ui.s().project(), cabinet));

    // A generated hole of the cabinet side: select it in the left view and nudge it by 1 mm.
    ui.ws->setView(ProjectionView::Left);
    settle();
    ui.ctl().camera().set(1.0, {0, 280, 410});
    ui.ctl().setTool(ProjectionTool::Select);
    settle();
    const PartMachining side = ui.c->machining().back();
    ASSERT_TRUE(side.cabinetPart);
    std::optional<ProjectedMachining> hole;
    for (const auto& m : side.features)
        if (!m.side && m.kind == MachiningKind::Hole && m.centre.x > side.rect.min.x + 30 && m.centre.x < side.rect.max.x - 30)
            hole = m;
    ASSERT_TRUE(hole.has_value());
    ui.click(hole->centre);
    ASSERT_TRUE(ui.c->selectedMachining().has_value());
    const Vec2 at = ui.c->selectedMachining()->centre;
    ui.key(Qt::Key_Right);
    EXPECT_FALSE(project::canExplode(ui.s().project(), cabinet)) << ui.status();
    ASSERT_TRUE(ui.c->selectedMachining().has_value());
    EXPECT_NEAR(ui.c->selectedMachining()->centre.x, at.x + 1, 1e-6);
    EXPECT_TRUE(ui.c->selectedMachining()->editable());
    ui.undo();
    EXPECT_TRUE(project::canExplode(ui.s().project(), cabinet));
}

TEST(ProjectionMachiningGui, HideIsolateShowAllSharedWithThe3DView) {
    Ui ui;
    ui.s().newProject();
    // Two boards one behind the other (the near one covers x 0..300) and one to the right.
    const std::string front = drawFront(ui, {{0, 0}, {300, 300}}, 100);
    const std::string back = drawFront(ui, {{0, 0}, {300, 300}}, 0);
    const std::string right = drawFront(ui, {{400, 0}, {600, 300}});
    ui.frame();
    ui.s().setSelection({});
    ui.click({150, 150});
    ASSERT_EQ(ui.s().selection().itemId, front);
    auto* viewport = ui.w.findChild<viewport::ViewportWidget*>();
    ASSERT_NE(viewport, nullptr);
    std::string nearPart, farPart;
    for (const auto& p : ui.c->projection().parts) {
        if (p.itemId == front) nearPart = p.partId;
        if (p.itemId == back) farPart = p.partId;
    }
    QWidget* threeD = nullptr;
    for (int i = 0; i < ui.w.workspaces()->count(); ++i)
        if (ui.w.workspaces()->widget(i)->isAncestorOf(viewport) || ui.w.workspaces()->widget(i) == viewport)
            threeD = ui.w.workspaces()->widget(i);
    ASSERT_NE(threeD, nullptr);
    // Front view of all three (x 0..600, z 0..300): the point (150, 150) is a quarter from the left.
    ui.w.workspaces()->setCurrentWidget(threeD);
    settle(200);
    viewport->animateViewPreset(viewport::ViewPreset::Front);
    settle(900);
    QPoint middle(viewport->width() / 2, viewport->height() / 2);
    while (middle.x() > 0 && viewport->partAt(middle) != nearPart) middle.rx() -= 10;
    ASSERT_GT(middle.x(), 0);
    ui.w.workspaces()->setCurrentWidget(ui.ws);
    settle(200);
    ui.c->setFocus();

    ui.key(Qt::Key_H);
    EXPECT_EQ(ui.c->projection().parts.size(), 2u);
    EXPECT_EQ(ui.ctl().hiddenPartCount(), 1);
    // The same state in the 3D view: from the front, the far board (y 0..18) is hit now.
    ui.w.workspaces()->setCurrentWidget(threeD);
    settle(500);
    EXPECT_EQ(viewport->partAt(middle), farPart);
    ui.w.workspaces()->setCurrentWidget(ui.ws);
    settle(200);
    ui.c->setFocus();
    EXPECT_TRUE(ui.s().selection().itemId.empty()); // what is hidden cannot be deleted by accident
    // Picking reaches the board behind; a box selects only what is seen.
    ui.click({150, 150});
    EXPECT_EQ(ui.s().selection().itemId, back);
    ui.drag({-40, -40}, {640, 340});
    auto items = ui.s().selection().allItems();
    EXPECT_EQ(items.size(), 2u);
    EXPECT_EQ(std::count(items.begin(), items.end(), front), 0);

    // Hide the far board too: nothing to pick or to snap to there.
    ui.click({150, 150});
    ui.key(Qt::Key_H);
    ui.click({150, 150});
    EXPECT_TRUE(ui.s().selection().itemId.empty());
    ui.ctl().setOsnapEnabled(true);
    ui.key(Qt::Key_L);
    ui.move({3, 3});
    EXPECT_FALSE(ui.c->objectSnapPoint().has_value());
    ui.move({403, 3});
    EXPECT_TRUE(ui.c->objectSnapPoint().has_value());
    ui.key(Qt::Key_S);
    ui.key(Qt::Key_H, Qt::AltModifier);
    EXPECT_EQ(ui.c->projection().parts.size(), 3u);
    ui.w.workspaces()->setCurrentWidget(threeD);
    settle(500);
    EXPECT_EQ(viewport->partAt(middle), nearPart);
    // And the other way round: hidden in the 3D view, hidden here.
    ui.s().setSelection({right, {}, {}});
    QTest::keyClick(viewport, Qt::Key_H);
    ui.w.workspaces()->setCurrentWidget(ui.ws);
    settle(200);
    ui.c->setFocus();
    EXPECT_EQ(ui.c->projection().parts.size(), 2u);
    ui.key(Qt::Key_H, Qt::AltModifier);
    ASSERT_EQ(ui.c->projection().parts.size(), 3u);

    // Isolate the right board; a panel drawn meanwhile is shown too; Show all ends it.
    ui.click({500, 150});
    ui.key(Qt::Key_H, Qt::ShiftModifier);
    ASSERT_EQ(ui.c->projection().parts.size(), 1u);
    EXPECT_EQ(ui.c->projection().parts[0].itemId, right);
    ui.ctl().setOsnapEnabled(false);
    ui.key(Qt::Key_R);
    ui.drag({0, 0}, {200, 200});
    EXPECT_EQ(ui.c->projection().parts.size(), 2u) << ui.status();
    EXPECT_EQ(ui.ctl().hiddenPartCount(), 2);
    ui.key(Qt::Key_H, Qt::AltModifier);
    EXPECT_EQ(ui.c->projection().parts.size(), 4u);
    EXPECT_EQ(ui.ctl().hiddenPartCount(), 0);
}

TEST(ProjectionMachiningGui, MeasureChangesNothing) {
    Ui ui;
    ui.s().newProject();
    drawFront(ui, {{0, 0}, {300, 400}});
    ui.frame();
    ui.ctl().setOsnapEnabled(true);
    const auto rev = ui.s().revision();
    ui.key(Qt::Key_L);
    ASSERT_EQ(ui.ctl().tool(), ProjectionTool::Measure);
    ui.click({3, 3});      // snaps to the corner (0, 0)
    ui.click({297, 397});  // snaps to (300, 400)
    ASSERT_TRUE(ui.c->measurement().has_value());
    const ProjectionMeasure m = *ui.c->measurement();
    EXPECT_NEAR(m.distance(), 500, 1e-9); // 3-4-5
    EXPECT_NEAR(m.du(), 300, 1e-9);
    EXPECT_NEAR(m.dv(), 400, 1e-9);
    EXPECT_NEAR(m.angle(), 53.1301, 1e-3);
    // It stays while the mouse moves; the next click starts a new one; Esc clears.
    ui.move({100, 100});
    EXPECT_NEAR(ui.c->measurement()->distance(), 500, 1e-9);
    ui.click({3, 3});
    ui.move({150, 3}); // midpoint of the bottom edge
    EXPECT_NEAR(ui.c->measurement()->distance(), 150, 1e-9);
    ui.key(Qt::Key_Escape);
    EXPECT_FALSE(ui.c->measurement().has_value());
    EXPECT_EQ(ui.ctl().tool(), ProjectionTool::Measure);
    EXPECT_EQ(ui.s().revision(), rev);
}

TEST(ProjectionMachiningGui, MachiningIsComputedOncePerRevision) {
    Ui ui;
    ASSERT_TRUE(ui.s().newFromTemplate(TemplateKind::BaseCabinet, TemplateSize{800, 820, 560}).ok());
    ui.frame(0.8, {400, 410});
    (void)ui.c->machining();
    ASSERT_FALSE(ui.c->machining().empty());
    const int n = ui.c->machiningComputations();
    ui.key(Qt::Key_D);
    for (int x = 0; x < 800; x += 40) ui.move({double(x), 300});
    ui.key(Qt::Key_S);
    for (int x = 0; x < 800; x += 40) ui.move({double(x), 500});
    EXPECT_EQ(ui.c->machiningComputations(), n);
    // The toolbar toggle: not drawn, not picked.
    QAction* show = action(ui, "actionProjShowMachining");
    ASSERT_TRUE(show->isChecked());
    show->trigger();
    EXPECT_TRUE(ui.c->machining().empty());
    show->trigger();
    EXPECT_FALSE(ui.c->machining().empty());
    EXPECT_EQ(ui.c->machiningComputations(), n);
}

/// Loads the Ukrainian translation (FOS_PROJECTION_QM_DIR: another directory with the .qm file).
bool loadUkrainian(QTranslator& translator) {
    const QString dir = qEnvironmentVariable("FOS_PROJECTION_QM_DIR", QStringLiteral(FOS_APP_QM_DIR));
    return translator.load(QStringLiteral("furnitureos_uk"), dir);
}

TEST(ProjectionMachiningGui, ToolbarFits1366AndGroupsRememberTheLastTool) {
    for (const bool ukrainian : {false, true}) {
        QTranslator translator;
        if (ukrainian) {
            ASSERT_TRUE(loadUkrainian(translator));
            QCoreApplication::installTranslator(&translator);
        }
        Ui ui(QSize(1366, 768));
        QToolBar* bar = ui.ws->toolBar();
        ASSERT_LE(ui.w.width(), 1366);
        for (int t = 0; t < static_cast<int>(kProjectionToolCount); ++t) {
            ui.ctl().setTool(static_cast<ProjectionTool>(t));
            settle(60);
            const std::string at = "tool " + std::to_string(t) + (ukrainian ? " (uk), needs " : ", needs ") +
                                   std::to_string(bar->sizeHint().width()) + " of " + std::to_string(bar->width());
            EXPECT_LE(bar->sizeHint().width() + 16, bar->width()) << at; // room for wider fonts
            for (QToolButton* b : bar->findChildren<QToolButton*>()) {
                // The buttons for a selected feature show only with one (SelectedFeatureButtonsFit1366).
                if (b->parentWidget()->objectName() == QLatin1String("projectionFeatureBar")) {
                    EXPECT_FALSE(b->isVisible()) << at;
                    continue;
                }
                const bool overflow = b->objectName() == QLatin1String("qt_toolbar_ext_button");
                EXPECT_EQ(b->isVisible(), !overflow) << b->objectName().toStdString() << ", " << at;
            }
        }
        QCoreApplication::removeTranslator(&translator);
    }
    Ui ui;
    QToolBar* bar = ui.ws->toolBar();
    auto* shape = bar->findChild<QToolButton*>(QStringLiteral("projectionShapeGroup"));
    ASSERT_NE(shape, nullptr);
    ui.ctl().setTool(ProjectionTool::Notch);
    EXPECT_EQ(shape->defaultAction(), action(ui, "actionProjNotch"));
    ui.ctl().setTool(ProjectionTool::Select);
    EXPECT_EQ(shape->defaultAction(), action(ui, "actionProjNotch"));
    QTest::mouseClick(shape, Qt::LeftButton, Qt::NoModifier, QPoint(8, shape->height() / 2));
    settle();
    EXPECT_EQ(ui.ctl().tool(), ProjectionTool::Notch);
    ui.ctl().setTool(ProjectionTool::RoundCorner);
}

void expectOpening(Ui& ui, std::size_t k, Rect2 r) {
    ASSERT_GT(ui.c->openings().size(), k) << ui.status();
    const Rect2 now = ui.c->openings()[k].rect;
    EXPECT_NEAR(now.min.x, r.min.x, 1e-6) << ui.status();
    EXPECT_NEAR(now.min.y, r.min.y, 1e-6) << ui.status();
    EXPECT_NEAR(now.max.x, r.max.x, 1e-6) << ui.status();
    EXPECT_NEAR(now.max.y, r.max.y, 1e-6) << ui.status();
}

TEST(ProjectionMachiningGui, OpeningsMoveLikeMachining) {
    Ui ui;
    ui.s().newProject();
    drawFront(ui, {{0, 0}, {600, 400}});
    ui.frame();
    ui.key(Qt::Key_N, Qt::ShiftModifier);
    ui.drag({100, 100}, {250, 200});
    ui.key(Qt::Key_S);
    ui.click({150, 150});
    ASSERT_NE(ui.c->selectedOpening(), nullptr);
    // From its sides to the panel edges: 100 left, 350 right, 100 below, 200 above.
    ui.c->repaint();
    std::vector<double> shown;
    for (const auto& d : ui.c->dimensions())
        if (d.editable && d.apply) shown.push_back(std::round(d.value));
    std::sort(shown.begin(), shown.end());
    EXPECT_EQ(shown, (std::vector<double>{100, 100, 200, 350}));
    ASSERT_TRUE(ui.clickDistance(350));
    ui.type("50");
    expectOpening(ui, 0, {{400, 100}, {550, 200}});
    ASSERT_NE(ui.c->selectedOpening(), nullptr); // stays selected

    ui.drag({475, 150}, {375, 200});
    expectOpening(ui, 0, {{300, 150}, {450, 250}});
    EXPECT_NEAR(ui.c->projection().parts.front().rect.min.x, 0, 1e-9); // the panel stays
    ui.undo(); // one step
    expectOpening(ui, 0, {{400, 100}, {550, 200}});
    ui.key(Qt::Key_Left);
    ui.key(Qt::Key_Up, Qt::ShiftModifier);
    expectOpening(ui, 0, {{399, 110}, {549, 210}});

    // The shift typed during the drag wins over the mouse.
    const QPoint from = px(ui.c, {450, 150});
    QTest::mousePress(ui.c, Qt::LeftButton, Qt::NoModifier, from);
    ui.dragMove(from + QPoint(-30, 0), Qt::NoModifier);
    ASSERT_TRUE(ui.c->entryOpen());
    QTest::keyClicks(ui.c, QStringLiteral("-99"));
    ui.key(Qt::Key_Tab);
    ui.type("40");
    QTest::mouseRelease(ui.c, Qt::LeftButton, Qt::NoModifier, from + QPoint(-30, 0));
    settle();
    expectOpening(ui, 0, {{300, 150}, {450, 250}});

    // Double-click: 100 x 60 with radius 10 about the centre (375, 200).
    QTest::mouseDClick(ui.c, Qt::LeftButton, Qt::NoModifier, px(ui.c, {375, 200}));
    settle();
    ASSERT_TRUE(ui.c->entryOpen());
    ASSERT_EQ(ui.c->entryFields().size(), 3u);
    QTest::keyClicks(ui.c, QStringLiteral("100"));
    ui.key(Qt::Key_Tab);
    QTest::keyClicks(ui.c, QStringLiteral("60"));
    ui.key(Qt::Key_Tab);
    ui.type("10");
    expectOpening(ui, 0, {{325, 170}, {425, 230}});
    EXPECT_NEAR(std::fabs(geometry::signedArea(ui.c->openings()[0].polygon)), 6000 - 100 * (4 - std::numbers::pi), 20);

    // Out of the panel: refused, nothing changes.
    const auto rev = ui.s().revision();
    ui.drag({375, 200}, {30, 200});
    EXPECT_EQ(ui.s().revision(), rev);
    EXPECT_NE(ui.status().find("completely inside"), std::string::npos) << ui.status();

    // Ctrl+drag copies; the copy is selected and mirrored to the left.
    ui.copyDrag({375, 200}, {475, 300});
    expectOpening(ui, 0, {{325, 170}, {425, 230}});
    expectOpening(ui, 1, {{425, 270}, {525, 330}});
    ASSERT_NE(ui.c->selectedOpening(), nullptr);
    EXPECT_EQ(ui.c->selectedOpening()->index, 1);
    action(ui, "actionProjMirrorFeatureH")->trigger();
    settle();
    expectOpening(ui, 2, {{75, 270}, {175, 330}});
    EXPECT_EQ(ui.c->selectedOpening()->index, 2);

    // A round opening: one diameter.
    action(ui, "actionProjOpeningCircle")->trigger();
    ui.c->setFocus();
    ui.click({150, 120});
    ui.type("80");
    ui.key(Qt::Key_S);
    QTest::mouseDClick(ui.c, Qt::LeftButton, Qt::NoModifier, px(ui.c, {150, 120}));
    settle();
    ASSERT_EQ(ui.c->entryFields().size(), 1u);
    ui.type("50");
    ASSERT_EQ(ui.c->openings().size(), 4u);
    EXPECT_NEAR(ui.c->openings()[3].rect.width(), 50, 0.5) << ui.status();
    EXPECT_NEAR(ui.c->openings()[3].rect.center().x, 150, 0.5);
}

TEST(ProjectionMachiningGui, CtrlDragCopiesAndMirrorAddsTheSecondOne) {
    Ui ui;
    ui.s().newProject();
    const std::string id = drawFront(ui, {{0, 0}, {600, 400}});
    ui.frame();
    auto* bar = ui.ws->toolBar()->findChild<QWidget*>(QStringLiteral("projectionFeatureBar"));
    ASSERT_NE(bar, nullptr);
    ui.key(Qt::Key_D);
    ui.click({100, 50});
    EXPECT_FALSE(bar->isVisible());
    ui.key(Qt::Key_Escape);
    settle();
    EXPECT_TRUE(bar->isVisible());

    ui.copyDrag({100, 50}, {200, 150});
    ASSERT_EQ(ops(ui, id).size(), 2u) << ui.status();
    EXPECT_NEAR(features(ui)[0].centre.x, 100, 1e-6);
    ASSERT_TRUE(ui.c->selectedMachining().has_value());
    EXPECT_NEAR(ui.c->selectedMachining()->centre.x, 200, 1e-6);
    EXPECT_NEAR(ui.c->selectedMachining()->centre.y, 150, 1e-6);
    ui.undo(); // one step
    EXPECT_EQ(ops(ui, id).size(), 1u);

    ui.click({100, 50});
    QToolButton* mirror = nullptr;
    for (QToolButton* b : bar->findChildren<QToolButton*>())
        if (b->defaultAction() == action(ui, "actionProjMirrorFeatureV")) mirror = b;
    ASSERT_NE(mirror, nullptr);
    QTest::mouseClick(mirror, Qt::LeftButton);
    settle();
    ASSERT_EQ(ops(ui, id).size(), 2u) << ui.status();
    EXPECT_NEAR(ui.c->selectedMachining()->centre.x, 100, 1e-6);
    EXPECT_NEAR(ui.c->selectedMachining()->centre.y, 350, 1e-6);

    // On the middle line the copy would coincide.
    ASSERT_TRUE(ui.clickDistance(350)); // to the bottom edge
    ui.type("200");
    const auto rev = ui.s().revision();
    action(ui, "actionProjMirrorFeatureV")->trigger();
    settle();
    EXPECT_EQ(ui.s().revision(), rev);
    EXPECT_NE(ui.status().find("middle line"), std::string::npos) << ui.status();
    // Without a selected feature there is nothing to mirror.
    ui.key(Qt::Key_Escape);
    EXPECT_FALSE(action(ui, "actionProjMirrorFeatureV")->isEnabled());
    EXPECT_FALSE(bar->isVisible());
}

/// A free vertical side panel 18 thick, `height` x `depth`, with its lower front left corner at `x`.
std::string addSide(Ui& ui, double x, double height, double depth) {
    AddPanelRequest r;
    r.length = height;
    r.width = depth;
    r.orientation = furniture::PanelOrientation::VerticalSide;
    r.materialId = project::defaults::kParticleboard18;
    const auto id = applyAddPanel(ui.s(), r);
    EXPECT_TRUE(id.ok());
    EXPECT_TRUE(ui.s().execute(project::commands::setPlacement(id.value(), geometry::Transform::translation({x, 0, 0}))).ok());
    return id.value();
}
/// A hole into the face of the side `id` that looks to the right, `y` from the front, `z` up.
void drillRight(Ui& ui, const std::string& id, double y, double z) {
    const auto plan = addHoleCommand(ui.s().project(), *ui.s().resolved(), ProjectionView::Right, id, {y, z}, {6, 11, false});
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    ASSERT_TRUE(ui.s().execute(plan.value().command).ok());
}

TEST(ProjectionMachiningGui, CopyMachiningToTheOtherSide) {
    Ui ui;
    ui.s().newProject();
    const std::string left = addSide(ui, 0, 700, 400), right = addSide(ui, 782, 700, 400), third = addSide(ui, 1000, 700, 400);
    drillRight(ui, left, 37, 100);
    ui.frame(0.8, {500, 350});
    ui.s().selectItem(left);
    action(ui, "actionProjCopyMachining")->trigger();
    ui.c->setFocus();
    settle();
    ASSERT_EQ(ui.ctl().tool(), ProjectionTool::CopyMachining);
    EXPECT_TRUE(ui.ws->machiningOptionsBar()->copyMirrored()->isVisible());
    ui.ws->machiningOptionsBar()->copyMirrored()->setChecked(true);
    ui.move({791, 300});
    ASSERT_TRUE(ui.c->machiningCopy().has_value()); // shown before the click
    EXPECT_EQ(ui.c->machiningCopy()->features.size(), 1u);
    ui.click({791, 300});
    ASSERT_EQ(ops(ui, right).size(), 1u) << ui.status();
    // The inner face A of the right side, 100 up and 37 from the front.
    const auto hole = std::get<domain::Hole>(ops(ui, right)[0].shape);
    EXPECT_EQ(hole.face, domain::Face::A);
    EXPECT_NEAR(hole.u, 100, 1e-6);
    EXPECT_NEAR(hole.v, 37, 1e-6);
    EXPECT_EQ(ui.s().selection().itemId, left); // ready for the next panel
    ui.ws->machiningOptionsBar()->copyMirrored()->setChecked(false);
    ui.click({1009, 300});
    ASSERT_EQ(ops(ui, third).size(), 1u) << ui.status();
    EXPECT_EQ(std::get<domain::Hole>(ops(ui, third)[0].shape).face, domain::Face::B);
    const auto rev = ui.s().revision();
    ui.click({1009, 300}); // the same again adds nothing
    EXPECT_EQ(ui.s().revision(), rev);
    EXPECT_NE(ui.status().find("already"), std::string::npos) << ui.status();
    ui.undo();
    EXPECT_TRUE(ops(ui, third).empty());
    EXPECT_EQ(ops(ui, right).size(), 1u);
    ui.key(Qt::Key_Escape);
    EXPECT_EQ(ui.ctl().tool(), ProjectionTool::Select);
}

TEST(ProjectionMachiningGui, CopyMachiningConvertsTheTargetCabinetInOneStep) {
    Ui ui;
    ASSERT_TRUE(ui.s().newFromTemplate(TemplateKind::BaseCabinet, TemplateSize{800, 820, 560}).ok());
    const std::string cabinet = ui.s().project().items.front().id();
    ui.ctl().setConvertConfirmation([](const QString&) { return true; });
    std::string rightPart;
    Rect2 r;
    for (const auto& p : projectParts(ui.s(), ProjectionView::Front).parts)
        if (p.role == domain::PartRole::Side && p.rect.min.x > 700) rightPart = p.partId, r = p.rect;
    ASSERT_FALSE(rightPart.empty());
    const auto count = [&] { return ui.s().findPart(rightPart)->operations.size(); };
    const std::size_t before = count();
    const std::string side = addSide(ui, -300, 700, 500);
    drillRight(ui, side, 250, 400);
    ui.frame(0.7, {300, 410});
    ui.s().selectItem(side);
    ui.ctl().setTool(ProjectionTool::CopyMachining);
    ui.ctl().setToolValues({});
    settle();
    // The doors stand in front of the side: the board seen edge-on like the source is meant.
    ui.click({r.center().x, r.center().y});
    EXPECT_FALSE(project::canExplode(ui.s().project(), cabinet)) << ui.status();
    EXPECT_EQ(count(), before + 1);
    ui.undo();
    EXPECT_TRUE(project::canExplode(ui.s().project(), cabinet));
    EXPECT_EQ(count(), before);
}

TEST(ProjectionMachiningGui, SelectedFeatureButtonsFit1366) {
    for (const bool ukrainian : {false, true}) {
        QTranslator translator;
        if (ukrainian) {
            ASSERT_TRUE(loadUkrainian(translator));
            QCoreApplication::installTranslator(&translator);
        }
        Ui ui(QSize(1366, 768));
        ui.s().newProject();
        drawFront(ui, {{0, 0}, {600, 400}});
        ui.frame();
        ui.key(Qt::Key_D);
        ui.click({100, 50});
        ui.key(Qt::Key_Escape);
        settle(60);
        QToolBar* bar = ui.ws->toolBar();
        EXPECT_LE(bar->sizeHint().width() + 16, bar->width()) << (ukrainian ? "uk" : "en");
        int shown = 0;
        for (QToolButton* b : bar->findChild<QWidget*>(QStringLiteral("projectionFeatureBar"))->findChildren<QToolButton*>())
            shown += b->isVisible() ? 1 : 0;
        EXPECT_EQ(shown, 3);
        QCoreApplication::removeTranslator(&translator);
    }
}

void shot(QWidget* w, const QString& dir, const char* name) {
    settle(150);
    const QImage img = w->grab().toImage();
    ASSERT_FALSE(img.isNull());
    img.save(QDir(dir).filePath(QStringLiteral("w2-%1.png").arg(QString::fromLatin1(name))));
}

TEST(ProjectionMachiningGui, Screenshots) {
    const QString dir = qEnvironmentVariable("FOS_PROJECTION_SHOTS");
    if (dir.isEmpty()) GTEST_SKIP() << "FOS_PROJECTION_SHOTS not set";
    QDir().mkpath(dir);
    QTranslator translator;
    if (qEnvironmentVariableIsSet("FOS_PROJECTION_QM_DIR") && loadUkrainian(translator))
        QCoreApplication::installTranslator(&translator);
    Ui ui(QSize(1366, 768));
    ui.ctl().setConvertConfirmation([](const QString&) { return true; });

    // Machining of a cabinet: front view, then the side.
    ASSERT_TRUE(ui.s().newFromTemplate(TemplateKind::BaseCabinet, TemplateSize{800, 820, 560}).ok());
    settle(200);
    ui.ws->fit();
    ui.c->setFocus();
    shot(&ui.w, dir, "cabinet-front");
    ui.ws->setView(ProjectionView::Left);
    ui.ws->fit();
    shot(&ui.w, dir, "cabinet-left");
    ui.ws->setThreeViews(true);
    settle(200);
    shot(&ui.w, dir, "cabinet-three-views");
    ui.ws->setView(ProjectionView::Front);

    // A panel with every kind of machining.
    ui.s().newProject();
    drawFront(ui, {{0, 0}, {600, 400}});
    drawFront(ui, {{640, 0}, {658, 400}});
    ui.frame(0.95, {330, 200});
    ui.key(Qt::Key_D, Qt::ShiftModifier);
    ui.click({60, 37});
    ui.click({300, 37});
    ui.key(Qt::Key_J);
    ui.click({20, 370});
    ui.click({580, 370});
    ui.key(Qt::Key_J, Qt::ShiftModifier);
    ui.drag({380, 120}, {500, 200});
    ui.key(Qt::Key_D);
    ui.click({200, 200});
    ui.click({649, 100});
    ui.move({120, 260});
    shot(&ui.w, dir, "hole-placing");
    ui.key(Qt::Key_D, Qt::ShiftModifier);
    ui.click({60, 100});
    ui.move({260, 104});
    shot(&ui.w, dir, "hole-row-placing");
    ui.key(Qt::Key_Escape);
    ui.key(Qt::Key_Escape);
    ui.click({200, 200});
    shot(&ui.w, dir, "hole-selected");
    ui.click({649, 100});
    shot(&ui.w, dir, "edge-hole-selected");
    QTest::mouseDClick(ui.c, Qt::LeftButton, Qt::NoModifier, px(ui.c, {60, 37}));
    settle();
    shot(&ui.w, dir, "hole-row-edit");
    ui.key(Qt::Key_Escape);

    // Shape tools.
    ui.key(Qt::Key_W);
    ui.click({597, 3});
    QTest::keyClicks(ui.c, QStringLiteral("80"));
    shot(&ui.w, dir, "round-corner");
    ui.key(Qt::Key_Return);
    ui.key(Qt::Key_N, Qt::ShiftModifier);
    const QPoint from = px(ui.c, {90, 230}), to = px(ui.c, {330, 330});
    QTest::mousePress(ui.c, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(ui.c, from + QPoint(20, -20));
    QTest::mouseMove(ui.c, to);
    shot(&ui.w, dir, "opening-rectangle");
    QTest::mouseRelease(ui.c, Qt::LeftButton, Qt::NoModifier, to);
    ui.key(Qt::Key_L);
    ui.ctl().setOsnapEnabled(true);
    ui.click({200, 200});
    ui.click({598, 398});
    ui.move({620, 300});
    shot(&ui.w, dir, "measure");
    ui.key(Qt::Key_S);
    ui.key(Qt::Key_S);
    ui.click({649, 300});
    ui.key(Qt::Key_H);
    ui.click({200, 280});
    shot(&ui.w, dir, "opening-selected-hidden");
    if (auto* m = ui.ws->toolBar()->findChild<QToolButton*>(QStringLiteral("projectionMachiningGroup"))) {
        m->menu()->popup(m->mapToGlobal(QPoint(0, m->height())));
        settle(150);
        m->menu()->grab().save(QDir(dir).filePath(QStringLiteral("w2-machining-menu.png")));
        m->menu()->hide();
    }
}

TEST(ProjectionMachiningGui, ScreenshotsOfOpeningsAndCopies) {
    const QString dir = qEnvironmentVariable("FOS_PROJECTION_SHOTS");
    if (dir.isEmpty()) GTEST_SKIP() << "FOS_PROJECTION_SHOTS not set";
    QDir().mkpath(dir);
    QTranslator translator;
    if (qEnvironmentVariableIsSet("FOS_PROJECTION_QM_DIR") && loadUkrainian(translator))
        QCoreApplication::installTranslator(&translator);
    Ui ui(QSize(1366, 768));
    const auto save = [&](const char* name) {
        settle(150);
        ui.w.grab().save(QDir(dir).filePath(QStringLiteral("w3-%1.png").arg(QString::fromLatin1(name))));
    };
    ui.s().newProject();
    drawFront(ui, {{0, 0}, {600, 400}});
    ui.frame(1.1, {300, 200});
    ui.ctl().setTool(ProjectionTool::OpeningRect);
    ui.drag({180, 120}, {420, 260});
    ui.key(Qt::Key_S);
    ui.click({300, 200});
    ui.move({300, 200});
    save("opening-selected");
    ui.undo();
    ui.ctl().setTool(ProjectionTool::HoleRow);
    ui.click({100, 37});
    ui.click({300, 37});
    ui.ctl().setTool(ProjectionTool::Pocket);
    ui.drag({60, 120}, {140, 180});
    ui.key(Qt::Key_S);
    ui.click({100, 150});
    ui.ctl().mirrorSelectedFeature(ProjectionView::Front, ViewMirror::LeftRight);
    ui.click({100, 37});
    ui.ctl().mirrorSelectedFeature(ProjectionView::Front, ViewMirror::TopBottom);
    save("mirrored-machining");

    ui.s().newProject();
    const std::string left = addSide(ui, 0, 700, 400);
    addSide(ui, 782, 700, 400);
    for (const double z : {100.0, 300.0, 332.0, 364.0, 600.0}) drillRight(ui, left, 37, z);
    ui.frame(0.75, {400, 350});
    ui.s().selectItem(left);
    ui.ctl().setTool(ProjectionTool::CopyMachining);
    ui.move({791, 300});
    save("copy-machining-to");
    if (auto* m = ui.ws->toolBar()->findChild<QToolButton*>(QStringLiteral("projectionMachiningGroup"))) {
        m->menu()->popup(m->mapToGlobal(QPoint(0, m->height())));
        settle(150);
        m->menu()->grab().save(QDir(dir).filePath(QStringLiteral("w3-machining-menu.png")));
        m->menu()->hide();
    }
}

} // namespace
} // namespace fos::app::gui
