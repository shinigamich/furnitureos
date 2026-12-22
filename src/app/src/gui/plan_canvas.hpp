// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// The drawing surface of the Plan workspace: top-down footprints (project XY, mm; +Y up on
/// screen), names, sizes, X gaps, overall dimensions and the optional room. Zoom (wheel, about
/// the cursor), pan (middle or right button drag), select (left click) and drag-to-move with
/// snapping (fos::app::snapPlanMove). The canvas never edits the project: it emits
/// itemClicked / moveRequested and the workspace turns them into commands.
/// The room is drawn with its wall thickness (rectangular or polygon outline), openings (windows:
/// double line, doors: leaf and swing arc) and dashed hidden walls. Openings are selected by a
/// click and dragged along their wall; in "add opening" mode a click on a wall emits wallClicked.
/// A click on a wall selects it; dragging it moves it perpendicular to itself (movedRoomWall:
/// 10 mm steps and snapping to furniture sides, Alt: free; Esc cancels). A selected wall shows its
/// length, a selected opening its distances to both wall ends and its width; a click on such a
/// dimension (or typing a digit while a wall is selected) opens a field for an exact value.
#include "fos/app/plan_view.hpp"
#include "fos/app/room_edit.hpp"

#include <QPainterPath>
#include <QPointF>
#include <QString>
#include <QWidget>

#include <optional>
#include <string>
#include <vector>

class QLineEdit;
class QPainter;

namespace fos::app::gui {

/// One clickable dimension of the selected wall or opening, in widget coordinates.
struct PlanDimension {
    enum class Kind { WallLength, OpeningStart, OpeningEnd, OpeningWidth };
    Kind kind = Kind::WallLength;
    double value = 0.0;  ///< mm.
    QPointF from, to;    ///< Dimension line.
    QRectF label;        ///< Text box; a click opens the value field.
};

class PlanCanvas : public QWidget {
    Q_OBJECT
public:
    /// Snap distance on screen, pixels.
    static constexpr double kSnapPixels = 8.0;

    explicit PlanCanvas(QWidget* parent = nullptr);

    void setFootprints(std::vector<PlanFootprint> footprints);
    void setRoom(std::optional<project::RoomSettings> room);
    void setSelectedItem(const std::string& itemId);
    /// Armed mode: the next left click on a wall emits wallClicked (crosshair cursor); nullopt = off.
    void setAddOpeningMode(std::optional<project::RoomOpening::Kind> kind);
    std::optional<project::RoomOpening::Kind> addOpeningMode() const noexcept { return addKind_; }
    void setSelectedOpening(const std::string& openingId);
    const std::string& selectedOpening() const noexcept { return selectedOpening_; }
    /// Selected wall (index into the room's walls), -1 = none.
    int selectedWall() const noexcept { return selectedWall_; }
    void setSelectedWall(int wall);
    /// Dimensions of the selected wall / opening as they are drawn now (empty when nothing is selected).
    std::vector<PlanDimension> dimensions() const;
    /// The open value field, or nullptr.
    QLineEdit* dimensionEditor() const noexcept { return editor_; }
    /// Opens the value field on the dimension of this kind; `typed` replaces the current value.
    void openDimensionEditor(PlanDimension::Kind kind, const QString& typed = {});
    /// Further selected items of a multi-selection (highlighted and dragged together).
    void setExtraSelectedItems(std::vector<std::string> itemIds);
    const std::vector<PlanFootprint>& footprints() const noexcept { return footprints_; }
    const std::optional<project::RoomSettings>& room() const noexcept { return room_; }

    /// Fits the items and the room (walls included) into the widget.
    void fitToView();
    void zoomBy(double factor);
    double pixelsPerMm() const noexcept { return scale_; }
    /// Widget position of a project point (mm); +Y is up on screen.
    QPointF toScreen(geometry::Vec2 p) const { return {origin_.x() + p.x * scale_, origin_.y() - p.y * scale_}; }

    /// Writes the plan as SVG (1 SVG user unit = 1 mm). Returns false when the file cannot be written.
    bool exportSvg(const QString& path, const QString& title) const;

    /// Paints the plan with `scale` px per mm; project point (0,0) at device `origin` (+Y up).
    /// `textPixels` is the label font size in device pixels.
    void render(QPainter& painter, double scale, QPointF origin, double textPixels, bool interactive) const;

signals:
    /// Left click: the item under the cursor, or empty for empty space.
    void itemClicked(const QString& itemId);
    /// A drag ended with a non-zero (snapped) translation, mm.
    void moveRequested(const QString& itemId, double dx, double dy);
    /// Ctrl+click on an item: add it to / remove it from the selection.
    void itemToggled(const QString& itemId);
    /// Armed mode click on a wall: wall index and distance along it from its start corner, mm.
    void wallClicked(int wall, double offset);
    /// Left click on an opening (empty = a click elsewhere cleared the opening selection).
    void openingSelected(const QString& openingId);
    /// An opening drag ended: new offset along its wall (already clamped), mm.
    void openingMoveRequested(const QString& openingId, double offset);
    void openingDoubleClicked(const QString& openingId);
    /// A wall was selected (-1: the wall selection was cleared).
    void wallSelected(int wall);
    /// A wall drag ended: movement along its outward normal, mm (positive = the room grows).
    void wallMoveRequested(int wall, double distance);
    /// An exact value was typed into a dimension. `wall` / `openingId` name what it belongs to.
    void dimensionEntered(fos::app::gui::PlanDimension::Kind kind, int wall, const QString& openingId, double value);
    /// The typed text is not a length.
    void dimensionRejected(const QString& text);
    /// Arrow key: move the selection by (dx, dy) mm (1 mm, with Shift 10 mm).
    void nudgeRequested(double dx, double dy);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool event(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    geometry::Vec2 toProject(QPointF screen) const;
    geometry::Rect2 contentRect() const;

    std::vector<PlanFootprint> footprints_;
    std::vector<QPainterPath> paths_;  ///< Union of each footprint's outlines (project mm).
    std::optional<project::RoomSettings> room_;
    std::string selected_;
    std::vector<std::string> extraSelected_;
    bool isSelected(const std::string& itemId) const;
    double scale_ = 0.2;               ///< px per mm.
    QPointF origin_{40, 400};          ///< Screen position of project (0,0).
    bool fitted_ = false;

    std::optional<project::RoomOpening::Kind> addKind_;
    std::string selectedOpening_;
    std::string dragOpening_;
    double dragOpeningGrab_ = 0.0;   ///< Distance from the opening's near edge to the press point along the wall.
    double dragOpeningOffset_ = 0.0; ///< Current (clamped) offset while dragging.

    double labelPixels() const;
    void updateWallDrag(QPointF pos, Qt::KeyboardModifiers modifiers);
    void cancelWallDrag();
    void closeDimensionEditor();
    void commitDimension();
    void paintRoomEdits(QPainter& painter) const;
    void updateHoverCursor(QPointF pos);

    int selectedWall_ = -1;
    double dragWallDistance_ = 0.0;  ///< Current movement of the dragged wall, mm outwards.
    bool dragWallStarted_ = false;
    std::optional<project::RoomSettings> dragRoom_;  ///< Preview while dragging (empty = refused position).
    QString dragNote_;                               ///< Text next to the dragged wall.
    QLineEdit* editor_ = nullptr;
    PlanDimension::Kind editKind_ = PlanDimension::Kind::WallLength;

    enum class Drag { None, Pan, Move, Opening, Wall };
    Drag drag_ = Drag::None;
    QPointF pressPos_;
    QPointF lastPos_;
    std::string dragItem_;
    std::optional<PlanSnap> snap_;
};

} // namespace fos::app::gui
