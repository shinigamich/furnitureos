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
/// bCAD-style 2D modelling (projection_canvas_tools.cpp, painted by projection_canvas_overlay.cpp):
/// box selection in the Select tool (left to right = window, right to left = crossing; Shift
/// adds, Ctrl toggles), Stretch (crossing box, base point, target point), Fill opening (hover
/// shows the opening and its size, click fills it), Move / Copy by base point -> target point
/// (Copy repeats until Esc), Array between two points, object snaps with markers on every picked
/// point, a typed coordinate line (x,y / @dx,dy / @dist<angle / distance, opened by typing while
/// a point is expected) and live gaps to the neighbours while moving.
///
/// Coordinates: view (u, v) in mm as fos/app/projection_edit.hpp (+v up on screen); the shared
/// ProjectionCamera maps them to pixels. The canvas never changes the project itself: every
/// edit is a core command run by the controller (one undo step).
#include "fos/app/projection_edit.hpp"
#include "fos/app/projection_fill.hpp"
#include "fos/app/projection_osnap.hpp"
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

class QLineEdit;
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

    /// Gives the active point-picking tool the point `uv` (view mm), as a click there with the
    /// object snap already applied, or as a typed coordinate.
    void pickPoint(geometry::Vec2 uv, Qt::KeyboardModifiers mods = Qt::NoModifier);
    /// Points picked so far in the current Stretch / Move / Copy / Array step sequence.
    const std::vector<geometry::Vec2>& pickedPoints() const noexcept { return picks_; }
    /// The point typed coordinates are relative to (@dx,dy): the last picked point (origin at first).
    geometry::Vec2 lastPoint() const;
    /// The coordinate input line (shown while typing a point).
    QLineEdit* coordinateInput() const noexcept { return coordLine_; }
    bool coordinateInputOpen() const;
    /// Opens the coordinate line with `text` (when the active tool expects a point).
    bool openCoordinateInput(const QString& text);
    /// Applies the coordinate line (parseCoordinateInput relative to lastPoint()); false and the
    /// error in the controller's hint when it cannot be read.
    bool applyCoordinateInput();
    /// The object snap of the last snapped point (the marker shown), if any.
    const std::optional<ObjectSnap>& objectSnapPoint() const noexcept { return osnap_; }
    /// The opening under the cursor in the Fill opening tool.
    const std::optional<Opening>& hoveredOpening() const noexcept { return opening_; }
    /// What the active tool expects next.
    QString stepHint() const;
    /// Opens the value box "Array": number of copies and step (→, ↑) for the selection.
    void openArrayEntry();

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
    enum class Drag { None, Pending, Pan, RightPending, Edge, Move, Draw, Box };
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
    void clickTool(geometry::Vec2 point, Qt::KeyboardModifiers mods);
    void startDraw(geometry::Vec2 point);
    geometry::Vec2 snapPoint(geometry::Vec2 raw, bool noSnap, std::optional<double>* guideU = nullptr,
                             std::optional<double>* guideV = nullptr) const;
    void openEntry(const QString& caption, std::vector<ValueField> fields, Commit commit);
    void closeEntry();
    bool feedEntry(QKeyEvent* event);
    void cancelInteraction();
    void openEdgeEntry(const ProjectionEdge& edge);

    // projection_canvas_tools.cpp: bCAD-style tools
    void toolPress(QPointF pixel, Qt::KeyboardModifiers mods);
    void toolRelease(QPointF pixel, Qt::KeyboardModifiers mods);
    void finishBoxSelection(Qt::KeyboardModifiers mods);
    void applyBoxSelection(geometry::Rect2 box, bool crossing, Qt::KeyboardModifiers mods);
    void runStretch(geometry::Rect2 box, geometry::Vec2 delta);
    void runMoveCopy(geometry::Vec2 base, geometry::Vec2 target);
    void fillAt(geometry::Vec2 point);
    void updateFillHover(geometry::Vec2 point);
    void resetPicks();
    void closeCoordinateInput();
    bool feedCoordinateInput(QKeyEvent* event);
    bool toolKey(QKeyEvent* event);
    void updateHint();
    std::vector<std::string> osnapExclude() const;
    std::optional<geometry::Vec2> osnapAnchor() const;
    /// Gaps of the parts of `items` shifted by `delta` to their (unmoved) neighbours.
    GapsAround movingGaps(const std::vector<std::string>& items, geometry::Vec2 delta) const;
    /// Approximate result of a stretch of `box` by `delta` (rectangles to preview).
    std::vector<geometry::Rect2> stretchPreview(geometry::Rect2 box, geometry::Vec2 delta) const;

    // projection_canvas_overlay.cpp: painting of the tools above
    void paintToolsOverlay(QPainter& p);
    void paintBox(QPainter& p, QRectF box, bool crossing) const;
    void paintOsnap(QPainter& p) const;
    void paintOpening(QPainter& p) const;
    void paintGaps(QPainter& p, const std::vector<std::string>& items, geometry::Vec2 delta);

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

    // bCAD-style tools
    QPointF boxStart_, boxEnd_;           ///< Box selection / stretch box corners, pixels.
    std::vector<geometry::Vec2> picks_;   ///< Picked points of the current tool sequence (view mm).
    geometry::Vec2 lastPoint_{0, 0};      ///< Last picked point of any tool (typed @dx,dy base).
    std::vector<std::string> toolItems_;  ///< Items the Move / Copy / Array tool works on.
    mutable std::optional<ObjectSnap> osnap_;
    std::optional<Opening> opening_;
    QString openingError_;
    QString inputError_;                  ///< Refused typed coordinate (shown as the hint).
    QLineEdit* coordLine_ = nullptr;
};

} // namespace fos::app::gui
