// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// One orthographic view of the Projections workspace. Every generated part is drawn as its
/// rectangle (true contour for shaped parts seen face-on) filled by role or material colour;
/// hover highlights the part and the edge under the cursor, the selected part shows its four
/// edges as grab handles. Dragging an edge resizes (snapping to the other parts' edges and the
/// grid, live dimension, typed value), dragging a part moves it (Ctrl: copy), arrow keys nudge,
/// and the Draw panel / Mirror / Scale tools of the shared ProjectionController work here.
/// Middle or right drag pans, the wheel zooms about the cursor, Home fits.
///
/// Coordinates: view (u, v) in mm as fos/app/projection_edit.hpp (+v up on screen); the shared
/// ProjectionCamera maps them to pixels. The canvas never changes the project itself: every
/// edit is a core command run by the controller (one undo step).
#include "fos/app/projection_edit.hpp"
#include "fos/app/tools3d_entry.hpp"
#include "projection_controller.hpp"

#include <QPointF>
#include <QRectF>
#include <QString>
#include <QWidget>

#include <functional>
#include <optional>
#include <string>
#include <vector>

class QPainter;

namespace fos::app::gui {

/// A live dimension painted on the canvas; clicking its label opens the value box for it.
struct ProjectionDimension {
    QString caption;        ///< Value-box caption ("Width", "Distance", "Gap").
    double value = 0;       ///< Current value, mm.
    QPointF from, to;       ///< Dimension line, pixels.
    QRectF label;           ///< Clickable label rectangle, pixels.
    bool editable = true;
    std::function<core::Result<project::Command>(const project::Project&, double)> command;
};

/// The rectangle of `edge`'s part with that edge moved to `position` (drag preview), view mm.
geometry::Rect2 movedEdgeRect(const ProjectionEdge& edge, double position);

class ProjectionCanvas : public QWidget {
    Q_OBJECT
public:
    /// Pick and snap distance on screen, pixels.
    static constexpr double kSnapPixels = 8.0;
    static constexpr double kPickPixels = 6.0;

    ProjectionCanvas(ProjectionController& controller, ProjectionView view, QWidget* parent = nullptr);

    ProjectionView view() const noexcept { return view_; }
    void setView(ProjectionView view);
    /// Fresh projection of the session (recomputed after every project change).
    const Projection& projection() const;

    /// Pixel position of view point `uv` and the inverse.
    QPointF toScreen(geometry::Vec2 uv) const;
    geometry::Vec2 toView(QPointF pixel) const;
    double pixelsPerMm() const;

    /// Zooms by `factor` keeping the view point under `pixel` fixed.
    void zoomAt(QPointF pixel, double factor);

    /// What the cursor is over (last mouse move).
    const ProjectionHit& hover() const noexcept { return hover_; }
    /// The selected edge as found in the current projection.
    std::optional<ProjectionEdge> selectedEdge() const;
    /// Live dimensions of the last paint (selection sizes, distances, gaps).
    const std::vector<ProjectionDimension>& dimensions() const noexcept { return dims_; }
    /// The value box is open (typing a size / distance / factor).
    bool entryOpen() const noexcept { return entryOpen_; }
    const ValueFields& entryFields() const noexcept { return fields_; }
    /// Opens the value box for dimension `index` of dimensions() (as a click on its label).
    bool editDimension(std::size_t index);
    /// Paints the view into `painter` (also used for screenshots / tests).
    void render(QPainter& painter);

signals:
    /// Home: fit the model into the views (the workspace fits every visible view).
    void fitRequested();

protected:
    bool event(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    enum class Drag { None, Pending, Pan, RightPending, Edge, Move, Draw };
    using Commit = std::function<void(const std::vector<std::optional<double>>& typed)>;

    // projection_canvas.cpp: painting
    void paintParts(QPainter& p) const;
    void paintSelection(QPainter& p);
    void paintDimensions(QPainter& p);
    void paintToolOverlay(QPainter& p) const;
    void addDimension(QPainter& p, ProjectionDimension dim, double offsetPx);
    QColor fillColour(const ProjectedPart& part) const;
    bool isSelected(const ProjectedPart& part) const;

    // projection_canvas_input.cpp: interaction
    ProjectionTool tool() const noexcept { return controller_.tool(); }
    HitPreference preference() const;
    ProjectionHit hitAt(QPointF pixel) const;
    void updateHover(QPointF pixel);
    void selectFromHit(const ProjectionHit& hit, bool additive);
    void beginEdgeDrag(const ProjectionEdge& edge);
    void updateEdgeDrag(QPointF pixel, bool noSnap);
    void finishEdgeDrag(std::optional<double> typedSize);
    void updateMoveDrag(QPointF pixel, bool noSnap);
    void finishMoveDrag(bool copy, std::optional<geometry::Vec2> typed);
    void updateDraw(QPointF pixel, bool noSnap);
    void finishDraw(std::optional<std::pair<double, double>> typedSize);
    void clickTool(QPointF pixel, Qt::KeyboardModifiers mods);
    geometry::Vec2 snapPoint(geometry::Vec2 raw, bool noSnap, std::optional<double>* guideU = nullptr,
                             std::optional<double>* guideV = nullptr) const;
    void openEntry(const QString& caption, std::vector<ValueField> fields, Commit commit);
    void closeEntry();
    bool feedEntry(QKeyEvent* event);
    void cancelInteraction();
    void openEdgeEntry(const ProjectionEdge& edge);

    ProjectionController& controller_;
    ProjectionView view_;
    mutable Projection projection_;
    mutable bool stale_ = true;

    ProjectionHit hover_;
    QPointF mouse_{-1, -1};
    Drag drag_ = Drag::None;
    QPointF pressPos_;
    QPointF lastPos_;
    Qt::KeyboardModifiers pressMods_;
    ProjectionHit pressHit_;

    std::optional<ProjectionEdge> dragEdge_;
    double edgePos_ = 0;
    std::optional<double> edgeGuide_;

    std::vector<std::string> moveItems_;
    geometry::Vec2 moveStart_;
    ViewSnap moveSnap_;
    bool moveCopy_ = false;

    geometry::Vec2 drawStart_, drawEnd_;
    std::optional<double> guideU_, guideV_;

    geometry::Vec2 toolPoint_;        ///< Mirror line point / scale base preview (snapped).
    bool mirrorHorizontal_ = false;
    std::optional<geometry::Vec2> scaleBase_;

    ValueFields fields_;
    QString caption_;
    Commit commit_;
    bool entryOpen_ = false;
    QPointF entryAnchor_;

    std::vector<ProjectionDimension> dims_;
};

} // namespace fos::app::gui
