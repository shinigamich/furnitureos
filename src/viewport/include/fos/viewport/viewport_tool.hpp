// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/geometry/ray.hpp"
#include "fos/geometry/vec.hpp"
#include "fos/viewport/camera.hpp"
#include "fos/viewport/scene.hpp"
#include "fos/viewport/snap.hpp"

#include <QCursor>
#include <QPointF>
#include <Qt>

#include <optional>
#include <string>
#include <vector>

class QKeyEvent;
class QPainter;

/// Extension point for interactive 3D tools (move, draw, ...) on top of ViewportWidget.
///
/// A tool is installed with ViewportWidget::setActiveTool(tool*) (non-owning; nullptr = no
/// tool). While a tool is active:
/// * navigation keeps working and is handled by the widget BEFORE the tool sees the event:
///   middle drag = pan, right drag = orbit (Shift + right = pan), wheel = zoom to cursor,
///   view keys (F / Home / number keys bound by the app);
/// * every LEFT button press / move / release / double click and every hover move (mouse
///   tracking is on) goes to the tool first; a handler returning true consumes the event,
///   false lets the widget do its default (left drag orbits, left click emits partClicked);
/// * keyPress goes to the tool first; an Esc the tool does not consume deactivates the tool
///   (setActiveTool(nullptr), activeToolChanged() is emitted);
/// * after every GL frame the widget calls paintOverlay() with a QPainter on the widget
///   (logical pixels, origin top-left), on top of the measure / handle overlays.
/// Tools never get direct access to the GL state and must not modify the domain model; they
/// emit their own requests (commands) to the application.
namespace fos::viewport {

class ViewportWidget;

/// What a tool may query while handling an event. Valid only during the callback. Pixel
/// positions are widget-local logical pixels (QMouseEvent::position()); world = project
/// frame, mm, Z up.
class ToolContext {
public:
    ToolContext(ViewportWidget& widget, const Camera& camera, const Scene& scene) noexcept
        : widget_(widget), camera_(camera), scene_(scene) {}

    ViewportWidget& widget() const noexcept { return widget_; }
    /// Camera synced to the widget size (same matrices as the frame being drawn).
    const Camera& camera() const noexcept { return camera_; }
    /// Display scene: parts (ScenePart: id, size, world transform), visibility, meshes.
    const Scene& scene() const noexcept { return scene_; }

    /// World ray through a pixel position (unit direction; see Camera::rayThroughPixel).
    geometry::Ray3 ray(QPointF pos) const noexcept;
    /// Nearest visible part surface (or section cap) under the cursor.
    std::optional<Scene::PickHit> pick(QPointF pos) const;
    /// Part id (domain::PartId::str()) of a Scene part index; empty when out of range.
    std::string partId(std::size_t index) const;
    /// Snapped point under the cursor (corners, edge midpoints, face centres, else the surface
    /// point), same rules as the measure tool (fos/viewport/snap.hpp).
    std::optional<SnapPoint> snap(QPointF pos, double radiusPx = kSnapRadiusPx) const;
    /// Snap candidates of one part (project frame).
    std::vector<SnapPoint> snapCandidates(std::size_t partIndex) const;
    /// Point where the cursor ray meets the plane through `origin` with normal `normal`
    /// (need not be unit); nullopt when the ray is parallel to the plane or the plane is
    /// behind the ray origin.
    std::optional<geometry::Vec3> intersectPlane(QPointF pos, geometry::Vec3 origin, geometry::Vec3 normal) const noexcept;
    /// Cursor ray on the floor plane z = 0 (convenience for drawing tools).
    std::optional<geometry::Vec3> floorPoint(QPointF pos) const noexcept {
        return intersectPlane(pos, geometry::Vec3{0, 0, 0}, geometry::Vec3{0, 0, 1});
    }
    /// Pixel position of a world point (nullopt when behind the eye in perspective).
    std::optional<QPointF> toScreen(geometry::Vec3 world) const noexcept;
    /// Schedules a repaint (overlay change).
    void update() const;

private:
    ViewportWidget& widget_;
    const Camera& camera_;
    const Scene& scene_;
};

/// Mouse event as seen by a tool.
struct ToolMouseEvent {
    QPointF pos;                                   ///< Widget-local logical pixels.
    Qt::MouseButton button = Qt::NoButton;         ///< Button that changed (press/release/double click).
    Qt::MouseButtons buttons = Qt::NoButton;       ///< Buttons held now.
    Qt::KeyboardModifiers modifiers = Qt::NoModifier;
    geometry::Ray3 ray;                            ///< World ray through `pos`.
};

class ViewportTool {
public:
    virtual ~ViewportTool() = default;

    /// Called by setActiveTool() when the tool becomes / stops being active.
    virtual void activated(ToolContext&) {}
    virtual void deactivated(ToolContext&) {}

    /// Left button handlers (and hover for mouseMove with no button held). Return true when the
    /// event is consumed (no orbit / no partClicked).
    virtual bool mousePress(ToolContext&, const ToolMouseEvent&) { return false; }
    virtual bool mouseMove(ToolContext&, const ToolMouseEvent&) { return false; }
    virtual bool mouseRelease(ToolContext&, const ToolMouseEvent&) { return false; }
    virtual bool mouseDoubleClick(ToolContext&, const ToolMouseEvent&) { return false; }
    /// Cursor left the widget (clear hover feedback).
    virtual void hoverLeft(ToolContext&) {}
    /// Key press (Esc, Enter, typed lengths, ...). Return true when consumed.
    virtual bool keyPress(ToolContext&, QKeyEvent&) { return false; }

    /// Overlay painted after each frame (logical pixels). Use ctx.toScreen() for world points.
    virtual void paintOverlay(ToolContext&, QPainter&) {}
    /// Cursor shown over the viewport while the tool is active.
    virtual QCursor cursor() const { return QCursor(Qt::CrossCursor); }
};

} // namespace fos::viewport
