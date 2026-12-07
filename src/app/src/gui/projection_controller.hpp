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

/// The interactive tools of the projection views.
enum class ProjectionTool { Select, DrawPanel, Mirror, Scale };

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
    bool run(const QString& what, const core::Result<project::Command>& command);
    /// Executes a copy plan; with `selectCopies` the copies become the selection.
    bool runCopy(const QString& what, const core::Result<CopyPlan>& plan, bool selectCopies);
    /// Moves (or copies) the selected items by a view delta.
    bool moveSelection(ProjectionView view, geometry::Vec2 delta, bool copy);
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
    /// Status-bar text (error = a refused command).
    void message(const QString& text, bool error);

private:
    Session& session_;
    ProjectionCamera camera_;
    ProjectionTool tool_ = ProjectionTool::Select;
    std::optional<ProjectionEdgeKey> edge_;
    bool snapping_ = true;
    double grid_ = 10;
    bool showHidden_ = false;
    ProjectionColouring colouring_ = ProjectionColouring::Role;
    std::function<std::string()> materialProvider_;
    std::function<void(QWidget*, const QPoint&, const std::string&)> contextMenu_;
};

/// Translated name of a view ("Front", …).
QString projectionViewName(ProjectionView view);

} // namespace fos::app::gui
