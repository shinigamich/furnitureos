// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Common base of the interactive 3D modelling tools (Move, Rotate, Draw panel, Panel between,
/// Push/pull): typed numeric entry, snap tolerance in mm at the cursor depth, overlay painting
/// helpers and status-bar hints. The tools only build commands with fos::app (tools3d_edit.hpp)
/// and execute them on the Session (one undo step per action); the viewport only displays.
#include "fos/app/tools3d_entry.hpp"
#include "fos/app/tools3d_pick.hpp"
#include "fos/app/tools3d_snap.hpp"
#include "fos/viewport/viewport_tool.hpp"

#include <QObject>
#include <QPointF>
#include <QString>

#include <optional>

#include <string>
#include <vector>

namespace fos::app {
class Session;
}

namespace fos::app::gui {

/// Settings shared by all tools (toolbar "3D tools").
struct ToolSettings {
    std::string materialId;  ///< Material of new panels (thickness from the library).
    double grid = 10;        ///< Grid step, mm (0 = off).
    bool snap = true;        ///< Snap to parts (Alt held while dragging = off for that drag).
};

class ModelingTool : public QObject, public viewport::ViewportTool {
    Q_OBJECT
public:
    ModelingTool(Session& session, ToolSettings& settings, QObject* parent = nullptr);

    /// Status-bar hint for the current state of the tool.
    virtual QString hint() const = 0;
    /// Drops any half-finished operation (also called on deactivation and project changes).
    virtual void reset() = 0;

    void deactivated(viewport::ToolContext&) override { reset(); }

signals:
    /// The hint changed (state change).
    void hintChanged();
    /// A result or refusal for the status bar.
    void message(const QString& text);

protected:
    /// Items the tool acts on: the selected items, else the items of the selected parts.
    std::vector<std::string> selectedItems() const;
    /// Item of a scene part index (empty when unknown).
    std::string itemOfPart(viewport::ToolContext& ctx, std::size_t index) const;
    /// Size of one logical pixel in mm at world point `at` (perspective: at its view depth).
    static double mmPerPixel(const viewport::ToolContext& ctx, geometry::Vec3 at);
    /// Snap settings for a drag near `at` (tolerance = 12 px in mm; none with Alt / snap off).
    SnapSettings snapSettings(const viewport::ToolContext& ctx, geometry::Vec3 at, Qt::KeyboardModifiers mods) const;
    /// Feeds a key into the value box (values_): characters into the active field, Backspace,
    /// Tab / Shift+Tab to the next / previous field. `allowSize`: a size separator ('x')
    /// after a digit moves to the next field. True when consumed.
    bool feedEntry(QKeyEvent& event, bool allowSize);
    /// Screen tolerance (logical pixels) within which a narrow edge face of a panel is picked.
    static constexpr double kEdgePickPx = 6;
    /// Axis-aligned face under the cursor (and the point on it): the surface hit by the cursor ray,
    /// except that an edge face of a part seen within kEdgePickPx of the cursor wins
    /// (pickWithEdgeTolerance, tools3d_pick.hpp). nullopt over empty space / without a model.
    std::optional<FacePick> pickFace(const viewport::ToolContext& ctx, QPointF pos) const;
    /// Remembers the cursor position (the value box floats next to it).
    void noteCursor(QPointF pos) { cursor_ = pos; }
    /// Reports a refusal / result.
    void report(const QString& text) { emit message(text); }
    void reportError(const core::Error& error);

    // --- overlay painting (logical pixels) ---
    static void paintSnapMarker(QPainter& p, QPointF at, SnapType type);
    static void paintLabel(QPainter& p, QPointF at, const QString& text);
    /// Box edges of `box` projected (wireframe preview).
    static void paintBox(QPainter& p, const viewport::ToolContext& ctx, const geometry::Aabb& box);
    /// Hover highlight of a face before clicking: translucent fill and a solid outline.
    static void paintFaceHighlight(QPainter& p, const viewport::ToolContext& ctx, const PickedFace& face,
                                   const QColor& color = QColor(0, 140, 255));
    /// Closed polygon through world points.
    static void paintPolygon(QPainter& p, const viewport::ToolContext& ctx, const std::vector<geometry::Vec3>& points);
    /// The on-canvas value box (value_box.hpp) next to the last cursor position (bottom centre
    /// before the cursor was seen).
    void paintValues(QPainter& p, const viewport::ToolContext& ctx, const QString& caption) const;

    Session& session_;
    ToolSettings& settings_;
    ValueFields values_;
    std::optional<QPointF> cursor_;
};

/// Point on the line (origin, axis) closest to `ray` (for dragging along an axis); nullopt when
/// the ray is parallel to the line.
std::optional<geometry::Vec3> closestPointOnLine(const geometry::Ray3& ray, geometry::Vec3 origin, geometry::Vec3 axis);

/// "600.0" with one decimal, locale-independent (as the measure tool).
QString mmText(double v);

} // namespace fos::app::gui
