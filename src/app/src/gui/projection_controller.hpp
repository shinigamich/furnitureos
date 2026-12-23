// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Shared state of the Projections workspace (bCAD-style 2D projection editor): the camera all
/// views share (one scale and one 3D centre, so the views of the 3-view layout stay aligned like
/// a technical drawing), the active tool, the selected edge, snapping and display options, and
/// the execution of the core commands (fos/app/projection_edit.hpp). Every edit is ONE core
/// command = one undo step; a refused command leaves the project unchanged and its message is
/// reported through message() (the main window shows it in the status bar).
#include "fos/app/projection_edit.hpp"
#include "fos/app/projection_fill.hpp"
#include "fos/app/projection_machining.hpp"
#include "fos/app/projection_osnap.hpp"
#include "fos/app/projection_shape.hpp"
#include "fos/app/projection_transform.hpp"

#include <QObject>
#include <QPoint>
#include <QString>

#include <functional>
#include <optional>
#include <string>
#include <vector>

class QWidget;

namespace fos::app {
class Session;
}

namespace fos::app::gui {

class ProjectionCanvas;

/// Scale (pixels per mm) and centre (project frame, mm) shared by every projection view.
/// A view shows the centre's (u, v) in the middle of its widget.
class ProjectionCamera : public QObject {
    Q_OBJECT
public:
    static constexpr double kMinScale = 0.005;
    static constexpr double kMaxScale = 50.0;

    using QObject::QObject;
    double scale() const noexcept { return scale_; }
    geometry::Vec3 centre() const noexcept { return centre_; }
    /// Sets both (scale clamped to kMinScale..kMaxScale); emits changed() when different.
    void set(double scale, geometry::Vec3 centre);
    void setCentre(geometry::Vec3 centre) { set(scale_, centre); }

signals:
    void changed();

private:
    double scale_ = 0.25;
    geometry::Vec3 centre_{0, 0, 0};
};

/// The interactive tools of the projection views (the order is the toolbar's).
/// Select: click / box selection, edge and part drags. DrawPanel: rectangle panel. Mirror /
/// Scale: about a picked point. Stretch: crossing box, base point, target point. Fill: click an
/// opening between panels to fill it. Move / Copy: base point -> target point (Copy repeats
/// until Esc). ArrayBetween: base point, position of the last copy, number of copies.
/// Shape tools (projection_shape.hpp): RoundCorner / Chamfer: click a corner, type the size;
/// Notch / OpeningRect: a rectangle; OpeningCircle: centre and diameter. Machining tools
/// (projection_machining.hpp): Hole: click; HoleRow / Groove: two points along a panel edge;
/// Pocket: a rectangle. Measure: two points, changes nothing. CopyMachining: click the panel that
/// gets the machining of the selected one.
enum class ProjectionTool {
    Select, DrawPanel, Mirror, Scale, Stretch, Fill, Move, Copy, ArrayBetween,
    RoundCorner, Chamfer, Notch, OpeningRect, OpeningCircle, Hole, HoleRow, Groove, Pocket, Measure,
    CopyMachining
};
inline constexpr std::size_t kProjectionToolCount = static_cast<std::size_t>(ProjectionTool::CopyMachining) + 1;

/// True for the tools that ask for points (object snaps and typed coordinates apply).
bool isPointTool(ProjectionTool tool) noexcept;
/// Tools that draw a rectangle (drag, two clicks or a typed size).
bool isRectangleTool(ProjectionTool tool) noexcept;
/// Round corner and Chamfer.
bool isCornerTool(ProjectionTool tool) noexcept;
/// Hole, Hole row, Groove and Pocket.
bool isMachiningTool(ProjectionTool tool) noexcept;

/// Values of the shape and machining tools, remembered for the whole application session.
struct ProjectionToolValues {
    HoleOptions hole{5.0, 13.0, false, true};  ///< Hole and Hole row; centred in the thickness by default.
    double pitch = 32.0;
    int count = 5;
    GrooveOptions groove;
    PocketOptions pocket;
    double openingRadius = 0.0;                ///< Corner radius of Opening rectangle.
    double cornerRadius = 50.0;                ///< Round corner.
    double chamferA = 20.0, chamferB = 20.0;   ///< Chamfer along the horizontal / vertical side.
    double openingDiameter = 60.0;             ///< Opening circle.
    bool copyMirrored = true;                  ///< Copy machining to: the panels are a mirrored pair.
};

/// Fill colours of the parts.
enum class ProjectionColouring { Role, Material };

/// Identity of the selected edge (re-found in each fresh projection after a change).
struct ProjectionEdgeKey {
    ProjectionView view = ProjectionView::Front;
    std::string itemId;
    std::string partId; ///< Empty: an edge of the cabinet outline.
    ViewSide side = ViewSide::Left;
    bool matches(const ProjectionEdge& edge) const {
        return edge.view == view && edge.itemId == itemId && edge.partId == partId && edge.side == side;
    }
};

/// Identity of the selected machining feature or opening of a part.
struct ProjectionFeatureKey {
    std::string itemId;
    std::string partId;
    std::string operationId;  ///< domain::Operation id; empty for an opening.
    int cutout = -1;          ///< Index of the opening in the part's contour; -1 for machining.
    bool operator==(const ProjectionFeatureKey&) const = default;
};

class ProjectionController : public QObject {
    Q_OBJECT
public:
    explicit ProjectionController(Session& session, QObject* parent = nullptr);

    Session& session() noexcept { return session_; }
    const Session& session() const noexcept { return session_; }
    ProjectionCamera& camera() noexcept { return camera_; }

    ProjectionTool tool() const noexcept { return tool_; }
    void setTool(ProjectionTool tool);

    /// The selected edge (cleared when the selection no longer contains its item).
    const std::optional<ProjectionEdgeKey>& selectedEdge() const noexcept { return edge_; }
    void setSelectedEdge(std::optional<ProjectionEdgeKey> edge);
    /// The selected hole, groove, pocket or opening (an edge and a feature exclude each other).
    const std::optional<ProjectionFeatureKey>& selectedFeature() const noexcept { return feature_; }
    void setSelectedFeature(std::optional<ProjectionFeatureKey> feature);

    /// Hide / isolate state shared with the 3D view (view_visibility.hpp): sorted part ids. Parts
    /// it hides are not drawn, picked, snapped to or box-selected; while the workspace is shown they
    /// also leave the selection.
    void setVisibility(std::vector<std::string> hidden, std::vector<std::string> isolated, bool deselect);
    bool partVisible(const std::string& partId) const;
    /// Number of parts of the model that are not shown.
    int hiddenPartCount() const;
    /// projectParts() without the hidden parts (a cabinet without visible parts has no outline).
    Projection visibleProjection(ProjectionView view) const;
    /// The session's resolved model without the hidden parts (cached; null when unresolved).
    const project::Resolved* visibleResolved() const;

    /// Snap tolerance in mm for a canvas at `pixelsPerMm` (kSnapPixels on screen), grid in mm.
    SnapSettings snapSettings(double pixelsPerMm) const;
    bool snapping() const noexcept { return snapping_; }
    void setSnapping(bool on);
    double grid() const noexcept { return grid_; }
    void setGrid(double mm);
    bool showHidden() const noexcept { return showHidden_; }
    void setShowHidden(bool on);
    ProjectionColouring colouring() const noexcept { return colouring_; }
    void setColouring(ProjectionColouring colouring);
    /// Holes, grooves and pockets are drawn (and can be picked).
    bool showMachining() const noexcept { return showMachining_; }
    void setShowMachining(bool on);

    /// Object snaps (F3 toggles them) and the enabled snap kinds; used by every point-picking tool.
    bool osnapEnabled() const noexcept { return osnap_; }
    void setOsnapEnabled(bool on);
    OsnapModes osnapModes() const noexcept { return osnapModes_; }
    void setOsnapModes(OsnapModes modes);
    /// Object snap distance in mm for a canvas at `pixelsPerMm` (kOsnapPixels on screen).
    double osnapTolerance(double pixelsPerMm) const;
    static constexpr double kOsnapPixels = 10.0;

    /// Options of the Fill opening tool (remembered for the whole application session).
    FillOptions fillOptions() const;
    void setFillOptions(const FillOptions& options);
    /// Last number of array copies typed (remembered for the whole application session).
    int arrayCount() const;
    void setArrayCount(int count);
    /// Values of the shape and machining tools (remembered for the whole application session).
    const ProjectionToolValues& toolValues() const;
    void setToolValues(const ProjectionToolValues& values);

    /// What the active tool expects next (shown under the views); `error` = a refused input.
    const QString& hint() const noexcept { return hint_; }
    bool hintError() const noexcept { return hintError_; }
    void setHint(const QString& text, bool error = false);
    /// Name of the item or cabinet part with this part id.
    QString partName(const std::string& partId) const;

    /// Union of the view rectangles of the selected items in `view` (empty: nothing selected).
    geometry::Rect2 selectionRect(ProjectionView view) const;
    /// Rotates the selection by `quarterTurns` x 90 degrees (positive = counter-clockwise as seen
    /// in `view`) about the centre of its view rectangle.
    bool rotateSelection(ProjectionView view, int quarterTurns);
    /// Aligns the selection to its first item (>= 2 items).
    bool alignSelection(ProjectionView view, ViewAlign edge);
    /// Equal gaps between >= 3 selected items along u (horizontal) or v (vertical).
    bool distributeSelection(ProjectionView view, bool alongU);
    /// `count` copies of the selection, copy k shifted by k * step (view mm); copies selected.
    bool arraySelection(ProjectionView view, int count, geometry::Vec2 step);
    /// `count` copies spread over `total` (the last copy lies `total` away); copies selected.
    bool arraySelectionBetween(ProjectionView view, geometry::Vec2 total, int count);

    /// Material chosen for the 3D tools' new panels (empty: none chosen).
    std::string chosenMaterial() const { return materialProvider_ ? materialProvider_() : std::string{}; }
    /// Material of new drawn panels: the provider's (the 3D tools' "new panel" material) or the
    /// first material of the generated model. Empty when the project has none.
    std::string newPanelMaterial() const;
    void setMaterialProvider(std::function<std::string()> provider) { materialProvider_ = std::move(provider); }

    /// Right-click menu (the application's context menu) at `global` for `partId` (may be empty).
    void setContextMenuProvider(std::function<void(QWidget*, const QPoint&, const std::string&)> provider) {
        contextMenu_ = std::move(provider);
    }
    void showContextMenu(QWidget* parent, const QPoint& global, const std::string& partId);

    /// All selected items (primary first).
    std::vector<std::string> selectedItems() const;

    /// Executes a command (one undo step). On error: message(<what>: <core message>, true).
    /// A command that converts a cabinet to panels to resize one of its parts
    /// or change it (kConvertAndResizeLabel, kConvertAndEditLabel) is confirmed first, once per
    /// program session.
    bool run(const QString& what, const core::Result<project::Command>& command);
    /// Replaces the conversion question (default: a message box); returns true to go ahead.
    /// Tests use it; `text` is the question shown.
    void setConvertConfirmation(std::function<bool(const QString& text)> confirm) { confirmConvert_ = std::move(confirm); }
    /// Executes a copy plan; with `selectCopies` the copies become the selection.
    bool runCopy(const QString& what, const core::Result<CopyPlan>& plan, bool selectCopies);
    /// Edits the panel of `partId`: a free panel directly, a cabinet part by converting the cabinet
    /// first (convertAndEditCommand). One undo step; the part becomes the selection.
    bool editPart(const QString& what, const std::string& itemId, const std::string& partId, const PanelEdit& edit);
    using FeatureEdit = std::function<core::Result<project::Command>(
        const project::Project&, const project::Resolved&, const ProjectedMachining&)>;
    /// Edits `feature` (seen in `view`) in the same way and keeps it selected.
    bool editFeature(const QString& what, ProjectionView view, const ProjectedMachining& feature,
                     const FeatureEdit& edit);
    using FeaturePlan = std::function<core::Result<MachiningPlan>(
        const project::Project&, const project::Resolved&, const ProjectedMachining&)>;
    /// Adds the machining that `plan` makes from `feature` in the same way and selects it.
    bool addFeature(const QString& what, ProjectionView view, const ProjectedMachining& feature, const FeaturePlan& plan);
    using OpeningEdit = std::function<core::Result<project::Command>(
        const project::Project&, const project::Resolved&, const ShapeCutout&)>;
    /// Edits the opening `key` in the same way and keeps it selected.
    bool editOpening(const QString& what, const ProjectionFeatureKey& key, const OpeningEdit& edit);
    using OpeningPlan = std::function<core::Result<CutoutPlan>(
        const project::Project&, const project::Resolved&, const ShapeCutout&)>;
    /// Adds the opening that `plan` makes from the opening `key` and selects it.
    bool addOpening(const QString& what, const ProjectionFeatureKey& key, const OpeningPlan& plan);
    /// Adds the mirrored copy of the selected feature or opening about the middle of its panel as
    /// seen in `view`; the copy becomes the selection.
    bool mirrorSelectedFeature(ProjectionView view, ViewMirror mirror);
    /// The part Copy machining to takes the machining from: the only selected one (else empty).
    std::string selectedPart() const;
    /// Copies the machining of `sourcePart` to the part `targetPart` (planMachiningCopy). The source
    /// stays selected, so that the next panel can follow.
    bool copyMachining(ProjectionView view, const std::string& sourcePart, const std::string& targetPart, bool mirrored);
    /// Deletes the selected machining feature or opening.
    bool deleteSelectedFeature();
    /// Removes the corners, notches and openings of the selected panel.
    bool resetShape();
    /// Moves (or copies) the selected items by a view delta.
    bool moveSelection(ProjectionView view, geometry::Vec2 delta, bool copy);
    /// Deletes the selected feature, or else the selected items.
    bool deleteSelection();
    /// Reports a refused operation / hint.
    void report(const QString& text, bool error = false) { emit message(text, error); }

    /// Fits every part into the visible canvases (shared scale, centre of the model box).
    /// False when there is nothing to fit (no parts, or no canvas has a size yet).
    bool fit(const std::vector<ProjectionCanvas*>& canvases);

signals:
    /// Tool, edge, options or anything painted changed: repaint every view.
    void changed();
    void toolChanged();
    /// Hidden or isolated parts changed: projections are out of date.
    void visibilityChanged();
    /// Object snap switched on / off or its modes changed.
    void osnapChanged();
    /// hint() changed.
    void hintChanged(const QString& text, bool error);
    /// Status-bar text (error = a refused command).
    void message(const QString& text, bool error);

private:
    Session& session_;
    ProjectionCamera camera_;
    ProjectionTool tool_ = ProjectionTool::Select;
    std::optional<ProjectionEdgeKey> edge_;
    std::optional<ProjectionFeatureKey> feature_;
    std::vector<std::string> hidden_, isolated_;
    mutable std::optional<project::Resolved> visible_; ///< Cache of visibleResolved().
    bool snapping_ = true;
    double grid_ = 10;
    bool showHidden_ = false;
    bool showMachining_ = true;
    ProjectionColouring colouring_ = ProjectionColouring::Role;
    bool osnap_ = true;
    OsnapModes osnapModes_;
    QString hint_;
    bool hintError_ = false;
    std::function<std::string()> materialProvider_;
    std::function<bool(const QString&)> confirmConvert_;
    bool convertConfirmed_ = false; ///< The user agreed to convert cabinets while editing edges.
    std::function<void(QWidget*, const QPoint&, const std::string&)> contextMenu_;
};

/// Translated name of a view ("Front", …).
QString projectionViewName(ProjectionView view);

} // namespace fos::app::gui
