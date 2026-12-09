// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/domain/model.hpp"
#include "fos/viewport/gl_support.hpp"
#include "fos/viewport/manipulator.hpp"
#include "fos/viewport/room_display.hpp"
#include "fos/viewport/section.hpp"
#include "fos/viewport/snap.hpp"
#include "fos/viewport/view_options.hpp"

#include <QOpenGLWidget>

#include <QColor>
#include <QStringList>

#include <memory>
#include <string>
#include <vector>

/// 3D viewport of a resolved engineering model (Qt 6 Widgets + OpenGL).
///
/// CONTRACT between module `viewport` (owns the implementation) and module `app`
/// (uses it). Fixed by the integration lead; extend only by adding members.
///
/// * The widget only DISPLAYS a domain::Model; it never modifies it and never defines
///   authoritative geometry (ARCHITECTURE.md §3). Parts are drawn from Part size +
///   Part::placement + Assembly::placement (project frame, Z up, mm).
/// * Selection is identified by part id strings (domain::PartId::str()). The widget
///   emits requests; the application owns the selection state and pushes it back with
///   setSelection().
class QPainter;

namespace fos::viewport {

class Camera;
class ViewportTool;

enum class ViewPreset { Front, Back, Left, Right, Top, Bottom, Isometric };
enum class Projection { Perspective, Orthographic };
/// Realistic (phase 20): material colour with procedural wood grain along Part::grain for
/// materials with `hasGrain`, Material::texture images when readable, edge-band colours on
/// banded edges and a particleboard-like core colour on raw edges; no feature lines.
/// HiddenLine: faces filled with the background colour, only visible feature edges drawn.
enum class DisplayMode { Shaded, ShadedWithEdges, Wireframe, Realistic, HiddenLine };

class ViewportWidget : public QOpenGLWidget {
    Q_OBJECT
public:
    explicit ViewportWidget(QWidget* parent = nullptr);
    ~ViewportWidget() override;

    /// Replace the displayed model (copied). Keeps the camera unless `fit` is true.
    void setModel(const domain::Model& model, bool fit = false);
    /// Highlight exactly these parts (others unselected).
    void setSelection(const std::vector<std::string>& partIds);
    /// Parts not drawn (and not pickable).
    void setHiddenParts(const std::vector<std::string>& partIds);
    /// When non-empty, only these parts are drawn ("isolate"); empty = all.
    void setIsolatedParts(const std::vector<std::string>& partIds);

    /// Shows the room (floor, walls, ceiling ...) around the parts; empty = none. Display only:
    /// room solids are not picked. With `hideFacingWalls`, walls whose outer side faces the camera
    /// are not drawn so that the furniture stays visible (re-evaluated every frame).
    void setRoom(std::vector<RoomDisplaySolid> solids, bool hideFacingWalls = true);

    void setViewPreset(ViewPreset preset);
    void setProjection(Projection projection);
    Projection projection() const;
    void setDisplayMode(DisplayMode mode);
    DisplayMode displayMode() const;
    /// Frame all visible parts.
    void fitAll();

    /// Part id under the widget-local pixel position, empty if none (CPU ray picking on
    /// the part boxes; independent of the GL state, usable in tests).
    std::string partAt(const QPoint& position) const;

    // --- Additions by module `viewport` (not part of the original contract) ---------------
    /// Current camera (Qt-free math, see fos/viewport/camera.hpp), viewport size synced to
    /// the widget's logical size. Useful for tests and for saving/restoring views.
    const Camera& camera() const;
    /// Replace the camera (orientation, target, distance, projection).
    void setCamera(const Camera& camera);

    // --- Measurement tool (phase 15; display only, never changes the model) ---------------
    /// In measure mode the cursor snaps (fos/viewport/snap.hpp) and two left clicks give a
    /// distance; clicks then never emit partClicked. Dragging still orbits/pans. Esc clears the
    /// current points, a second Esc leaves measure mode (measureModeChanged(false)). A third
    /// click starts a new measurement. Leaving the mode clears the points.
    void setMeasureMode(bool on);
    bool measureMode() const;
    /// Clears the measured points (stays in measure mode).
    void cancelMeasurement();
    /// Picked points (0, 1 or 2), project frame, mm.
    std::vector<SnapPoint> measurePoints() const;
    /// The completed measurement (two points), else nullopt.
    std::optional<Measurement> measurement() const;
    /// Snap point under the cursor in measure mode (nullopt over empty space / not measuring).
    std::optional<SnapPoint> hoverSnap() const;
    /// Simulates the cursor at widget-local `position` in measure mode: updates hoverSnap()
    /// exactly as a mouse move does (also used by tests without a GL context).
    void updateHoverSnap(const QPoint& position);
    /// Unit suffix of the in-view distance label (default " mm"; the app passes a translation).
    void setLengthSuffix(const QString& suffix);

    // --- Section view (phase 15; display only) ----------------------------------------------
    /// Axis-aligned clipping plane (nullopt = off). Geometry on the removed side is clipped in
    /// the shader (gl_ClipDistance); cut faces get a flat cap colour (stencil caps) when the
    /// framebuffer has a stencil buffer, otherwise the clipped geometry is drawn open with
    /// back faces visible. Picking (partAt, clicks) and snapping ignore removed geometry.
    void setSectionPlane(const std::optional<SectionPlane>& plane);
    std::optional<SectionPlane> sectionPlane() const;
    /// Bounds of all parts (project frame, mm; empty without parts), e.g. for the slider range.
    geometry::Aabb modelBounds() const;

    // --- Realistic material display (phase 20; display only) --------------------------------
    /// Folder for relative Material::texture paths (normally the project file's folder; empty =
    /// the working directory). Absolute paths are used as they are. Missing or unreadable images
    /// log one warning each and fall back to the procedural grain.
    void setTextureDirectory(const QString& directory);

    // --- Resize handles (phase 15 direct modelling; the widget never changes the model) -------
    /// Shows drag handles at the face centres of `target` (nullopt = none). Dragging a handle
    /// moves along its axis (closest point of the mouse ray to the handle axis), shows a ghost
    /// box and "W 912 mm" snapped to resizeStep() (Shift held: resizeCoarseStep()); releasing
    /// emits resizeRequested() when the value changed. Esc cancels a drag. Handles are hidden and
    /// inactive in measure mode. Replacing the target cancels a running drag.
    void setResizeTarget(const std::optional<ResizeTarget>& target);
    std::optional<ResizeTarget> resizeTarget() const;
    /// Snap steps in mm (defaults 1 and 10); values <= 0 mean no snapping.
    void setResizeSteps(double step, double coarseStep);
    double resizeStep() const;
    double resizeCoarseStep() const;
    /// Index into resizeTarget()->handles of the visible handle under the widget-local pixel
    /// position (nullopt when none, no target or in measure mode). No GL context needed.
    std::optional<std::size_t> handleAt(const QPoint& position) const;
    /// Handle being dragged and its current snapped value (nullopt when no drag runs).
    std::optional<std::pair<std::size_t, double>> resizeDrag() const;
    /// Cancels a running handle drag (no signal); also done by Esc.
    void cancelResizeDrag();
    /// Dimension lines drawn with the handles (same visibility: no tool, not measuring), e.g.
    /// gap dimensions of the selected panel. Replaces the previous lines.
    void setDimensionLines(const std::vector<DimensionLine>& lines);
    std::vector<DimensionLine> dimensionLines() const;
    /// Index of the dimension line whose label is under the widget-local pixel position
    /// (nullopt when none, hidden or in measure mode / with a tool). No GL context needed.
    std::optional<std::size_t> dimensionAt(const QPoint& position) const;


    // --- Navigation and display (camera/navigation phase; display only) -------------------
    /// Interactive tool (fos/viewport/viewport_tool.hpp); non-owning, nullptr = none. The old
    /// tool gets deactivated(), the new one activated(); activeToolChanged() is emitted.
    /// Navigation (middle/right drag, wheel) keeps working while a tool is active.
    void setActiveTool(ViewportTool* tool);
    ViewportTool* activeTool() const;
    /// Display scene (parts, ids, visibility, meshes) for tools and tests.
    const Scene& scene() const;

    /// Animated camera transition to `target` (duration animationDuration(); 0 = instant).
    void animateTo(const Camera& target);
    /// Standard view with a smooth transition, framing the visible parts.
    void animateViewPreset(ViewPreset preset);
    /// Looks along -towardViewer (e.g. a view-cube corner (1,-1,1)), framing the visible
    /// parts, animated. A zero vector is ignored.
    void animateViewDirection(geometry::Vec3 towardViewer);
    /// Zoom extents (Home): frames all visible parts, animated.
    void zoomExtents();
    /// Zoom to selection (F): frames the selected visible parts; zoomExtents() without one.
    void zoomToSelection();
    /// Transition length in ms (default 250; 0 = instant). Also used by the view cube.
    void setAnimationDuration(int ms);
    int animationDuration() const;
    /// True while an animated transition runs.
    bool isAnimating() const;

    /// Navigation behaviour (orbit pivot, wheel factor, ...), see view_options.hpp.
    void setNavigationOptions(const NavigationOptions& options);
    NavigationOptions navigationOptions() const;
    /// Overlays and render options (grid, view cube, X-ray, shadow, colours).
    void setDisplayOptions(const DisplayOptions& options);
    DisplayOptions displayOptions() const;
    /// Background / grid colours. Until set explicitly they follow the widget palette (dark
    /// palettes give a dark background); an invalid QColor returns to the palette colour.
    void setBackgroundColor(const QColor& color);
    void setGridColors(const QColor& minor, const QColor& major);
    /// Vertical background gradient (top edge -> bottom edge). Invalid colours, or a call with
    /// two invalid colours, return to the flat backgroundColor(). Hidden-line fill and the grid
    /// contrast use the mean of both colours.
    void setBackgroundGradient(const QColor& top, const QColor& bottom);
    QColor backgroundColor() const;
    /// Face labels of the view cube in the order Front, Back, Left, Right, Top, Bottom
    /// (the app passes translations; default English).
    void setViewCubeLabels(const QStringList& labels);
    /// Grid spacing used in the last frame (adaptive to the zoom), mm.
    GridSpacing gridSpacing() const;

    /// Part under the cursor highlighted on hover (empty = none). Hover highlight is active
    /// when DisplayOptions::hoverHighlight is on and no drag runs.
    std::string hoveredPart() const;
    /// Simulates a hover at `position` (as a mouse move without buttons; for tests).
    void updateHover(const QPoint& position);
    /// View-cube region under `position` (nullopt when outside the cube or the cube is off).
    std::optional<ViewCubeRegion> viewCubeAt(const QPoint& position) const;

    /// OpenGL of the widget's context, read when it was initialised (contextCreated = false
    /// before the widget was first shown, and when no context could be created).
    GlInfo glInfo() const;
    /// Empty while the 3D view can render; otherwise why it cannot (English). The widget then
    /// shows a message (headline, this reason, advice) instead of an empty area; picking,
    /// tools' state and every other function keep working.
    QString glError() const;
    /// Headline and advice of that message (the application passes translations and names its
    /// own settings; defaults are English).
    void setGlUnavailableTexts(const QString& title, const QString& advice);

signals:
    /// Left click on a part (empty id = click on empty space). `additive` = Ctrl/Shift held.
    void partClicked(const QString& partId, bool additive);
    /// Double click on a part (application typically isolates or edits it).
    void partDoubleClicked(const QString& partId);
    /// Measure mode: points or the hover snap changed.
    void measurementChanged();
    /// Measure mode switched (also when Esc leaves it).
    void measureModeChanged(bool on);
    /// A handle drag ended with a new dimension (mm, snapped) for handle `axis`/`negative` of the
    /// target's item. The application decides (e.g. runs an undoable parameter command).
    void resizeRequested(const QString& itemId, fos::viewport::HandleAxis axis, bool negative, double newValue);
    /// A handle was clicked without dragging (the application may offer a typed value);
    /// `value` is the handle's current dimension, mm.
    void handleClicked(const QString& itemId, fos::viewport::HandleAxis axis, bool negative, double value);
    /// The label of dimensionLines()[index] was clicked.
    void dimensionClicked(int index);

    /// The active tool changed (also when Esc deactivates it).
    void activeToolChanged(fos::viewport::ViewportTool* tool);
    /// The part under the cursor changed (hover highlight; empty = none).
    void hoveredPartChanged(const QString& partId);
    /// Right click without dragging (a right DRAG orbits): `partId` under the cursor (empty =
    /// empty space) at widget-local `position`. The application shows its context menu.
    void contextMenuRequested(const QString& partId, const QPoint& position);
    /// OpenGL initialisation finished: `ready` = the 3D view renders; otherwise glError() says why.
    void glStatusChanged(bool ready);

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void changeEvent(QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void initNavigation();
    void restoreCursor();
    void updateGrid();
    void paintNavigationOverlays(QPainter& painter);
    void stopAnimation();
    std::optional<geometry::Vec3> orbitPivotAt(QPointF position) const;
    void hoverMove(QMouseEvent* event);
    void setHoveredPart(std::optional<std::size_t> index);
    void setGlFailure(const QString& reason);
    void layoutGlMessage();

    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace fos::viewport
