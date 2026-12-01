// SPDX-License-Identifier: AGPL-3.0-only
// ViewportTool extension point, navigation while a tool is active, hover highlight, view cube
// clicks, zoom to selection and orbit pivots, without a GL context (the widget is never shown,
// so animated transitions complete at once).
#include "fos/viewport/camera.hpp"
#include "fos/viewport/viewport_tool.hpp"
#include "fos/viewport/viewport_widget.hpp"

#include "fos/domain/fixtures.hpp"

#include <QCoreApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>

#include <gtest/gtest.h>

#include <cmath>

using namespace fos;
using geometry::Vec3;
using viewport::ToolContext;
using viewport::ToolMouseEvent;
using viewport::ViewportWidget;
using viewport::ViewPreset;

namespace {
struct Fixture {
    ViewportWidget w;
    Fixture() {
        w.resize(800, 600);
        w.setModel(domain::fixtures::basicCabinet());
    }
};
QPoint centre(const QWidget& w) { return {w.width() / 2, w.height() / 2}; }

void sendMouse(QWidget& w, QEvent::Type type, QPoint p, Qt::MouseButton b, Qt::KeyboardModifiers m = {}) {
    const Qt::MouseButtons held = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::MouseButtons(b);
    QMouseEvent e(type, QPointF(p), w.mapToGlobal(QPointF(p)), type == QEvent::MouseMove ? Qt::NoButton : b, held, m);
    QCoreApplication::sendEvent(&w, &e);
}
void drag(QWidget& w, QPoint from, QPoint to, Qt::MouseButton b, Qt::KeyboardModifiers m = {}) {
    sendMouse(w, QEvent::MouseButtonPress, from, b, m);
    sendMouse(w, QEvent::MouseMove, (from + to) / 2, b, m);
    sendMouse(w, QEvent::MouseMove, to, b, m);
    sendMouse(w, QEvent::MouseButtonRelease, to, b, m);
}
void key(QWidget& w, int k) {
    QKeyEvent e(QEvent::KeyPress, k, Qt::NoModifier);
    QCoreApplication::sendEvent(&w, &e);
}

struct RecordingTool : viewport::ViewportTool {
    bool consume = true;
    int activations = 0, deactivations = 0, presses = 0, releases = 0, moves = 0, hovers = 0, keys = 0;
    std::string pickedId;
    std::optional<Vec3> floor;
    void activated(ToolContext&) override { ++activations; }
    void deactivated(ToolContext&) override { ++deactivations; }
    bool mousePress(ToolContext& ctx, const ToolMouseEvent& e) override {
        ++presses;
        if (const auto hit = ctx.pick(e.pos)) pickedId = ctx.partId(hit->index);
        floor = ctx.floorPoint(e.pos);
        return consume;
    }
    bool mouseMove(ToolContext&, const ToolMouseEvent& e) override {
        (e.buttons == Qt::NoButton ? hovers : moves)++;
        return consume;
    }
    bool mouseRelease(ToolContext&, const ToolMouseEvent&) override {
        ++releases;
        return consume;
    }
    bool keyPress(ToolContext&, QKeyEvent& e) override {
        ++keys;
        return consume && e.key() != Qt::Key_Escape;
    }
};
} // namespace

TEST(ViewportTool, ActivationAndLeftButtonGoToTheTool) {
    Fixture f;
    f.w.setViewPreset(ViewPreset::Front);
    RecordingTool tool;
    int changed = 0;
    QStringList clicked;
    QObject::connect(&f.w, &ViewportWidget::activeToolChanged, [&] { ++changed; });
    QObject::connect(&f.w, &ViewportWidget::partClicked, [&](const QString& id, bool) { clicked << id; });
    f.w.setActiveTool(&tool);
    EXPECT_EQ(f.w.activeTool(), &tool);
    EXPECT_EQ(tool.activations, 1);
    EXPECT_EQ(changed, 1);
    sendMouse(f.w, QEvent::MouseButtonPress, centre(f.w), Qt::LeftButton);
    sendMouse(f.w, QEvent::MouseButtonRelease, centre(f.w), Qt::LeftButton);
    EXPECT_EQ(tool.presses, 1);
    EXPECT_EQ(tool.releases, 1);
    EXPECT_EQ(tool.pickedId, "cab1/shelf.1"); // see picking_tests: front centre hits the shelf
    EXPECT_EQ(clicked.size(), 0);            // consumed
    // A hover reaches the tool as a move without buttons.
    sendMouse(f.w, QEvent::MouseMove, centre(f.w) + QPoint(5, 5), Qt::NoButton);
    EXPECT_EQ(tool.hovers, 1);
    // A non-consuming tool leaves the click to the widget.
    tool.consume = false;
    sendMouse(f.w, QEvent::MouseButtonPress, centre(f.w), Qt::LeftButton);
    sendMouse(f.w, QEvent::MouseButtonRelease, centre(f.w), Qt::LeftButton);
    ASSERT_EQ(clicked.size(), 1);
    EXPECT_EQ(clicked[0], QStringLiteral("cab1/shelf.1"));
    f.w.setActiveTool(nullptr);
    EXPECT_EQ(tool.deactivations, 1);
    EXPECT_EQ(changed, 2);
}

TEST(ViewportTool, NavigationStillWorksWhileAToolIsActive) {
    Fixture f;
    f.w.setViewPreset(ViewPreset::Front);
    RecordingTool tool;
    f.w.setActiveTool(&tool);
    // Middle drag pans: 40 px right moves the target 40 px worth of mm to the left (-X).
    const Vec3 t0 = f.w.camera().target();
    const double mmPerPx = 1.0 / f.w.camera().pixelsPerMm();
    drag(f.w, centre(f.w), centre(f.w) + QPoint(40, 0), Qt::MiddleButton);
    EXPECT_NEAR(f.w.camera().target().x, t0.x - 40 * mmPerPx, 1e-6);
    // Right drag orbits: yaw -= 40 * 0.4 = -16 degrees.
    const double yaw0 = f.w.camera().yaw();
    drag(f.w, {700, 500}, {740, 500}, Qt::RightButton);
    EXPECT_NEAR(f.w.camera().yaw(), yaw0 - 16.0, 1e-9);
    // Wheel zooms: one notch forward = distance * 0.85.
    const double d0 = f.w.camera().distance();
    QWheelEvent wheel(QPointF(centre(f.w)), f.w.mapToGlobal(QPointF(centre(f.w))), QPoint(), QPoint(0, 120), Qt::NoButton,
                      Qt::NoModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(&f.w, &wheel);
    EXPECT_NEAR(f.w.camera().distance(), d0 * 0.85, 1e-6);
    EXPECT_EQ(tool.presses, 0);
    EXPECT_EQ(tool.moves, 0);
}

TEST(ViewportTool, EscapeNotConsumedDeactivatesTheTool) {
    Fixture f;
    RecordingTool tool;
    f.w.setActiveTool(&tool);
    key(f.w, Qt::Key_A); // consumed by the tool
    EXPECT_EQ(f.w.activeTool(), &tool);
    key(f.w, Qt::Key_Escape);
    EXPECT_EQ(tool.keys, 2);
    EXPECT_EQ(f.w.activeTool(), nullptr);
    EXPECT_EQ(tool.deactivations, 1);
}

TEST(ViewportTool, ToolContextFloorPointAndPlane) {
    Fixture f;
    f.w.setProjection(viewport::Projection::Orthographic);
    f.w.setViewPreset(ViewPreset::Top);
    RecordingTool tool;
    f.w.setActiveTool(&tool);
    sendMouse(f.w, QEvent::MouseButtonPress, centre(f.w), Qt::LeftButton);
    sendMouse(f.w, QEvent::MouseButtonRelease, centre(f.w), Qt::LeftButton);
    // Top view fitted on the cabinet: the centre ray is vertical through the target (400, 281.5);
    // on the floor that is (400, 281.5, 0). Event positions are pixel corners, so allow 1 px.
    ASSERT_TRUE(tool.floor);
    const double px = 1.0 / f.w.camera().pixelsPerMm();
    EXPECT_NEAR(tool.floor->x, 400, px);
    EXPECT_NEAR(tool.floor->y, 281.5, px);
    EXPECT_NEAR(tool.floor->z, 0, 1e-9);
    EXPECT_EQ(tool.pickedId, "cab1/top");
}

TEST(Hover, PartUnderTheCursorIsHighlighted) {
    Fixture f;
    f.w.setViewPreset(ViewPreset::Front);
    int spy = 0;
    QObject::connect(&f.w, &ViewportWidget::hoveredPartChanged, [&] { ++spy; });
    f.w.updateHover(centre(f.w));
    EXPECT_EQ(f.w.hoveredPart(), "cab1/shelf.1");
    ASSERT_EQ(spy, 1);
    f.w.updateHover({2, 300}); // outside the cabinet silhouette
    EXPECT_EQ(f.w.hoveredPart(), "");
    auto opts = f.w.displayOptions();
    opts.hoverHighlight = false;
    f.w.setDisplayOptions(opts);
    f.w.updateHover(centre(f.w));
    EXPECT_EQ(f.w.hoveredPart(), "");
}

TEST(ViewCubeWidget, ClicksTurnTheView) {
    Fixture f;
    f.w.setViewPreset(ViewPreset::Front);
    // Cube centre: (800 - 10 - 55, 10 + 55) = (735, 65); half edge 55 / 1.8 = 30.6 px.
    const QPoint c(735, 65);
    EXPECT_EQ(f.w.viewCubeAt(c), (viewport::ViewCubeRegion{0, -1, 0}));
    // 0.9 half edges right of the centre: the front-right edge -> yaw 45, pitch 0.
    const QPoint edge(735 + 27, 65);
    ASSERT_EQ(f.w.viewCubeAt(edge), (viewport::ViewCubeRegion{1, -1, 0}));
    sendMouse(f.w, QEvent::MouseButtonPress, edge, Qt::LeftButton);
    sendMouse(f.w, QEvent::MouseButtonRelease, edge, Qt::LeftButton);
    EXPECT_NEAR(f.w.camera().yaw(), 45, 1e-9);
    EXPECT_NEAR(f.w.camera().pitch(), 0, 1e-9);
    EXPECT_FALSE(f.w.viewCubeAt({400, 300}));
    auto opts = f.w.displayOptions();
    opts.showViewCube = false;
    f.w.setDisplayOptions(opts);
    EXPECT_FALSE(f.w.viewCubeAt(c));
}

TEST(Zoom, ToSelectionAndExtents) {
    Fixture f;
    f.w.setViewPreset(ViewPreset::Front);
    // Shelf: x 18..782, y 20..560, z 351..369 -> centre (400, 290, 360).
    f.w.setSelection({"cab1/shelf.1"});
    f.w.zoomToSelection();
    EXPECT_NEAR(f.w.camera().target().x, 400, 1e-9);
    EXPECT_NEAR(f.w.camera().target().y, 290, 1e-9);
    EXPECT_NEAR(f.w.camera().target().z, 360, 1e-9);
    // Cabinet bounds x 0..800, y 0..563, z 0..720 -> centre (400, 281.5, 360).
    f.w.zoomExtents();
    EXPECT_NEAR(f.w.camera().target().y, 281.5, 1e-9);
    // No selection: zoom to selection frames everything.
    f.w.setSelection({});
    f.w.setCamera(viewport::Camera{});
    f.w.zoomToSelection();
    EXPECT_NEAR(f.w.camera().target().y, 281.5, 1e-9);
    f.w.animateViewPreset(ViewPreset::Right);
    EXPECT_NEAR(f.w.camera().yaw(), 90, 1e-9);
}

TEST(OrbitPivot, CursorPointStaysUnderTheCursor) {
    Fixture f;
    f.w.setViewPreset(ViewPreset::Front);
    const QPoint press(450, 280);
    const auto ray = f.w.camera().rayThroughPixel(press.x(), press.y());
    const auto hit = f.w.scene().pickHit(ray);
    ASSERT_TRUE(hit);
    drag(f.w, press, press + QPoint(60, 25), Qt::LeftButton);
    EXPECT_NE(f.w.camera().yaw(), 0.0);
    const auto px = f.w.camera().projectToPixel(hit->point);
    ASSERT_TRUE(px);
    EXPECT_NEAR(px->x, press.x(), 1e-6);
    EXPECT_NEAR(px->y, press.y(), 1e-6);
    // Target pivot: the target does not move.
    auto nav = f.w.navigationOptions();
    nav.pivot = viewport::OrbitPivot::Target;
    f.w.setNavigationOptions(nav);
    const Vec3 t = f.w.camera().target();
    drag(f.w, press, press + QPoint(-30, 10), Qt::LeftButton);
    EXPECT_NEAR(f.w.camera().target().x, t.x, 1e-9);
    EXPECT_NEAR(f.w.camera().target().z, t.z, 1e-9);
}
