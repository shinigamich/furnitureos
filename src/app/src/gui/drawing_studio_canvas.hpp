// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Drawing Studio canvas: shows one rendered drafting sheet (layer colours on screen), and
/// implements the 2D drafting tools with object snapping. It never changes the project itself:
/// every finished operation hands a complete new DraftDocument to the `commit` callback, which
/// the studio executes as ONE project command (so undo / redo is the project's).
#include "fos/app/drawing_studio.hpp"
#include "fos/app/tools3d_entry.hpp"
#include "fos/drawings/drafting_modify.hpp"

#include <QColor>
#include <QWidget>

#include <functional>
#include <optional>
#include <string>
#include <vector>

class QPainter;

namespace fos::app::gui {

class DraftCanvas : public QWidget {
    Q_OBJECT
public:
    enum class Tool {
        Select,
        Line,
        Polyline,
        Rectangle,
        Circle,
        Arc,
        Text,
        Leader,
        Hatch,
        DimHorizontal,
        DimVertical,
        DimAligned,
        DimChain,
        DimBaseline,
        DimRadius,
        DimDiameter,
        DimAngular,
        PlaceView,
        // Modify tools (fos/drawings/drafting_modify.hpp) and ESKD coordinate / level marks.
        Offset,
        Trim,
        Extend,
        Fillet,
        Chamfer,
        DimOrdinateX,
        DimOrdinateY,
        Level
    };
    Q_ENUM(Tool)

    explicit DraftCanvas(QWidget* parent = nullptr);

    /// Document and render of the sheet shown (owned by the caller; valid until the next call).
    void setSheet(const drawings::DraftDocument* doc, std::size_t sheetIndex, const drawings::DraftSheetRender* render);
    void setTool(Tool tool);
    Tool tool() const noexcept { return tool_; }
    drawings::SnapOptions& snapOptions() noexcept { return snap_; }
    void setDefaultStyle(const drawings::DraftStyle& style) { style_ = style; }
    const drawings::DraftStyle& defaultStyle() const noexcept { return style_; }

    const std::vector<std::string>& selection() const noexcept { return selection_; }
    void setSelection(std::vector<std::string> ids);
    const std::string& selectedView() const noexcept { return selectedView_; }
    void selectView(const std::string& viewId);

    void zoomToFit();
    /// Paper mm per screen pixel inverse (pixels per paper mm).
    double pixelsPerMm() const noexcept { return scale_; }
    /// Widget position of paper point `p` (mm, y up), e.g. for tests clicking a model corner.
    QPointF paperToWidget(geometry::Vec2 p) const { return toWidget(p); }
    const drawings::DraftSheetRender* render() const noexcept { return render_; }

    /// Same as a left click (snapping applied) at paper point `p` with the current tool; for
    /// the select tool `p2` (if given) is the release point of a drag. Used by tests too.
    void clickPaper(geometry::Vec2 p, std::optional<geometry::Vec2> dragTo = std::nullopt);
    /// Finishes a polyline / hatch (Enter, double click) or a chain / baseline run.
    void finishTool();
    void cancelTool();
    void deleteSelection();
    void copySelection();
    void paste();

    /// Explodes the selected polylines into lines (ONE commit); the status line says why when
    /// nothing is selected that can be exploded.
    void explodeSelection();

    /// Remembered values of the modify tools (paper mm; also shown and typed in the value box).
    double offsetDistance() const noexcept { return offsetDistance_; }
    double filletRadius() const noexcept { return filletRadius_; }
    double chamferDistanceA() const noexcept { return chamferA_; }
    double chamferDistanceB() const noexcept { return chamferB_; }
    /// The value box of the current tool (empty for tools without typed values).
    const ValueFields& toolValues() const noexcept { return values_; }
    /// Unit of new level marks. Setting it also converts the selected level marks (ONE commit).
    void setLevelUnit(drawings::DraftLevelUnit unit);
    drawings::DraftLevelUnit levelUnit() const noexcept { return levelUnit_; }
    /// The first pick of a two-step modify tool (offset object, first fillet / chamfer line)
    /// or the base of an ordinate / level run; empty / nullopt when none.
    const std::string& pendingEntity() const noexcept { return modifyEntity_; }
    bool hasBase() const noexcept { return base_.has_value(); }
    /// The last message of a modify / ordinate / level tool (an engine error, a missed pick);
    /// it stays in the status line until the next operation or tool change. Empty when none.
    const QString& message() const noexcept { return message_; }

    /// The new document + label of every finished operation.
    std::function<void(drawings::DraftDocument, project::CommandLabel)> commit;
    /// Place-view tool clicked at a paper point.
    std::function<void(geometry::Vec2)> placeViewAt;
    /// Asks for a text (title, initial text); empty optional = cancelled.
    std::function<std::optional<QString>(const QString& title, const QString& initial)> askText;

signals:
    void selectionChanged();
    void statusChanged(const QString& text);
    /// The tool changed (also by a canvas key or Esc), so tool buttons can follow.
    void toolChanged(fos::app::gui::DraftCanvas::Tool tool);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    bool event(QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    QPointF toWidget(geometry::Vec2 p) const;
    geometry::Vec2 toPaper(QPointF q) const;
    double tolerance() const;
    drawings::DraftPoint pick(geometry::Vec2 raw);
    void updateSnap(geometry::Vec2 raw);
    void rebuildLayers();
    void toolClick(geometry::Vec2 raw);
    void selectPress(geometry::Vec2 p, bool add);
    void selectRelease(geometry::Vec2 p);
    void addEntity(drawings::DraftShape shape, std::optional<drawings::DraftStyle> style = std::nullopt);
    void addDimension(drawings::DraftDimensionKind kind, std::vector<drawings::DraftPoint> points, double offset);
    std::string viewOf(const drawings::DraftPoint& p) const;
    void pickCircleDimension(geometry::Vec2 raw, bool diameter);
    QString toolHint() const;
    // Modify tools, ordinates and level marks (drawing_studio_modify.cpp).
    bool modifyClick(geometry::Vec2 raw);
    bool isModifyTool() const noexcept;
    bool hasValueBox() const noexcept;
    void defineValues();
    bool applyTypedValues();
    bool modifyKey(QKeyEvent* event);
    void resetModify();
    void finishModify(drawings::DraftDocument doc, const drawings::ModifyResult& result, const char* label);
    std::string pickEntity(geometry::Vec2 raw, bool linesOnly, bool modifiable) const;
    void updatePreview();
    void paintModify(QPainter& painter);
    void addShapes(std::vector<drawings::DraftShape> shapes, const char* label);
    void report(const QString& message);
    bool isOwnTool() const noexcept;
    drawings::DraftDimension ordinateAt(const drawings::DraftPoint& p) const;

    const drawings::DraftDocument* doc_ = nullptr;
    const drawings::DraftSheetRender* render_ = nullptr;
    std::size_t sheet_ = 0;
    struct LayerGroup {
        QColor color;
        drawings::Sheet sheet;
    };
    std::vector<LayerGroup> groups_;

    Tool tool_ = Tool::Select;
    drawings::SnapOptions snap_;
    drawings::DraftStyle style_;
    std::vector<drawings::DraftPoint> points_;
    std::optional<drawings::SnapResult> snapHit_;
    geometry::Vec2 cursor_{};
    // Chain / baseline runs: measured axis, dimension-line coordinate, base point.
    struct Run {
        drawings::DraftDimensionKind kind = drawings::DraftDimensionKind::Horizontal;
        double line = 0;  ///< dot(point, normal) of the dimension line.
        double step = 0;  ///< Baseline: added to `line` per new dimension.
        drawings::DraftPoint base;
        drawings::DraftPoint last;
    };
    std::optional<Run> run_;
    // Modify tools: remembered values, the value box, the first pick, hover and offset preview.
    double offsetDistance_ = 10;
    double filletRadius_ = 5;
    double chamferA_ = 5;
    double chamferB_ = 5;
    ValueFields values_;
    std::string modifyEntity_;
    geometry::Vec2 modifyPick_{};
    std::string hoverEntity_;
    std::vector<drawings::DraftEntity> preview_;
    // Ordinate and level runs: the base point (the zero) and the leader line of the ordinates.
    std::optional<drawings::DraftPoint> base_;
    std::optional<double> ordinateOffset_;
    std::optional<drawings::DraftPoint> levelPoint_; ///< Level tool: the point being marked.
    QString message_;
    drawings::DraftLevelUnit levelUnit_ = drawings::DraftLevelUnit::Metres;

    std::vector<std::string> selection_;
    std::string selectedView_;
    // Select-tool drag state.
    enum class Drag { None, Entities, View, Band, Pan };
    Drag drag_ = Drag::None;
    geometry::Vec2 dragStart_{};
    QPointF panStart_;
    QPointF panOffsetStart_;

    double scale_ = 2.0;  ///< Pixels per paper mm.
    QPointF offset_{20, 20};
    bool fitted_ = false;
};

} // namespace fos::app::gui
