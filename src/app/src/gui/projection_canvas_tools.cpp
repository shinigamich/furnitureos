// SPDX-License-Identifier: AGPL-3.0-only
// Projection view: the bCAD-style 2D modelling tools — box selection, Stretch, Fill opening,
// Move / Copy / Array by base point -> target point, typed coordinates, tool keys and the step
// hints (painting: projection_canvas_overlay.cpp, other input: projection_canvas_input.cpp).
#include "projection_canvas.hpp"

#include "fos/app/projection_select.hpp"
#include "fos/app/session.hpp"
#include "fos/core/units.hpp"

#include <QCoreApplication>
#include <QKeyEvent>
#include <QLineEdit>

#include <algorithm>
#include <cmath>

namespace fos::app::gui {
namespace {

constexpr double kToolDragPixels = 4.0;

// Labels of the commands built by the projection core (projection_select.cpp,
// projection_fill.cpp, projection_edit_ops.cpp), listed so that lupdate extracts them (context "fos::app::CommandText").
[[maybe_unused]] const char* const kProjectionCommandLabels[] = {
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Stretch {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Stretch {0} items"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Fill opening with {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Fill opening with {0} panels"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Convert {0} to panels and resize {1}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Convert {0} to panels and change {1}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Resize {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Set thickness of {0} to {1}"),
};

bool contains(const std::vector<std::string>& ids, const std::string& id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

/// `inner` lies completely inside `outer`.
bool insideRect(const geometry::Rect2& outer, const geometry::Rect2& inner) {
    return inner.min.x >= outer.min.x && inner.max.x <= outer.max.x && inner.min.y >= outer.min.y &&
           inner.max.y <= outer.max.y;
}

QString orientationText(FillOrientation o, int count) {
    switch (o) {
    case FillOrientation::Horizontal:
        return count == 1 ? ProjectionCanvas::tr("1 shelf") : ProjectionCanvas::tr("%1 shelves").arg(count);
    case FillOrientation::Vertical:
        return count == 1 ? ProjectionCanvas::tr("1 partition") : ProjectionCanvas::tr("%1 partitions").arg(count);
    case FillOrientation::Frontal:
        return count == 1 ? ProjectionCanvas::tr("1 frontal panel")
                          : ProjectionCanvas::tr("%1 frontal panels").arg(count);
    }
    return {};
}

} // namespace

// --- points -----------------------------------------------------------------------------------

geometry::Vec2 ProjectionCanvas::lastPoint() const {
    if (!picks_.empty()) return picks_.back();
    if (drag_ == Drag::Draw) return drawStart_;
    return lastPoint_;
}

std::vector<std::string> ProjectionCanvas::osnapExclude() const {
    const ProjectionTool t = tool();
    if ((t == ProjectionTool::Move || t == ProjectionTool::Copy || t == ProjectionTool::ArrayBetween) &&
        !picks_.empty())
        return toolItems_; // the target point never snaps to the items that follow the cursor
    return {};
}

std::optional<geometry::Vec2> ProjectionCanvas::osnapAnchor() const {
    if (!picks_.empty()) {
        if (tool() == ProjectionTool::Stretch && picks_.size() == 2) return std::nullopt; // base point: free
        return picks_.back();
    }
    if (drag_ == Drag::Draw) return drawStart_;
    return std::nullopt;
}

void ProjectionCanvas::resetPicks() {
    picks_.clear();
    toolItems_.clear();
}

void ProjectionCanvas::pickPoint(geometry::Vec2 uv, Qt::KeyboardModifiers mods) {
    if (!std::isfinite(uv.x) || !std::isfinite(uv.y)) return;
    inputError_.clear();
    switch (tool()) {
    case ProjectionTool::Select: break;
    case ProjectionTool::Fill: fillAt(uv); break;
    case ProjectionTool::RoundCorner:
    case ProjectionTool::Chamfer: pickCorner(uv); break;
    case ProjectionTool::OpeningCircle:
    case ProjectionTool::Hole:
    case ProjectionTool::HoleRow:
    case ProjectionTool::Groove:
    case ProjectionTool::Measure: pickShapePoint(uv); break;
    case ProjectionTool::DrawPanel:
    case ProjectionTool::Notch:
    case ProjectionTool::OpeningRect:
    case ProjectionTool::Pocket:
        if (drag_ != Drag::Draw) {
            startDraw(uv);
        } else {
            drawEnd_ = uv;
            finishDraw(std::nullopt);
        }
        break;
    case ProjectionTool::Mirror:
    case ProjectionTool::Scale: clickTool(uv, mods); break;
    case ProjectionTool::Stretch:
        picks_.push_back(uv);
        if (picks_.size() == 2) {
            const geometry::Rect2 box = geometry::Rect2::fromCorners(picks_[0], picks_[1]);
            if (box.width() < 1e-6 || box.height() < 1e-6) {
                controller_.report(tr("Stretch: the box has no area; pick two opposite corners."), true);
                picks_.clear();
            }
        } else if (picks_.size() == 4) {
            const geometry::Rect2 box = geometry::Rect2::fromCorners(picks_[0], picks_[1]);
            const geometry::Vec2 delta = picks_[3] - picks_[2];
            picks_.clear();
            runStretch(box, delta);
        }
        break;
    case ProjectionTool::Move:
    case ProjectionTool::Copy:
    case ProjectionTool::ArrayBetween: {
        if (picks_.empty()) {
            toolItems_ = controller_.selectedItems();
            if (toolItems_.empty()) {
                controller_.report(tr("Select the items first: click a part, or box-select with the Select tool."));
                break;
            }
        }
        picks_.push_back(uv);
        if (picks_.size() < 2) break;
        const geometry::Vec2 base = picks_[0], target = picks_[1];
        if (tool() == ProjectionTool::ArrayBetween) {
            picks_.clear();
            const geometry::Vec2 total = target - base;
            openEntry(tr("Array"), {{tr("Copies"), ValueKind::Count, double(controller_.arrayCount()), {}}},
                      [this, total](const std::vector<std::optional<double>>& typed) {
                          const double n = typed.empty() || !typed[0] ? controller_.arrayCount() : *typed[0];
                          if (!std::isfinite(n) || std::round(n) < 1 || std::fabs(n - std::round(n)) > 1e-9) {
                              controller_.report(tr("Array refused: the number of copies must be a whole number of "
                                                    "at least 1."),
                                                 true);
                              return;
                          }
                          controller_.arraySelectionBetween(view_, total, static_cast<int>(std::lround(n)));
                          updateHint();
                      });
        } else {
            if (tool() == ProjectionTool::Copy) picks_.resize(1); // the base point stays: copy again
            else picks_.clear();
            runMoveCopy(base, target);
        }
        break;
    }
    }
    lastPoint_ = uv;
    updateHint();
    update();
}

void ProjectionCanvas::runStretch(geometry::Rect2 box, geometry::Vec2 delta) {
    const auto* r = controller_.visibleResolved(); // hidden parts are not crossed by the box
    if (!r) return;
    const auto plan = stretchInViewCommand(controller_.session().project(), *r, view_, box, delta);
    if (!plan) {
        controller_.report(tr("Stretch refused: %1").arg(QString::fromStdString(plan.error().message)), true);
        return;
    }
    const auto moved = plan.value().movedItemIds.size(), stretched = plan.value().stretchedItemIds.size();
    if (controller_.run(tr("Stretch"), plan.value().command))
        controller_.report(tr("Stretched %1 item(s), moved %2 item(s).").arg(stretched).arg(moved));
}

void ProjectionCanvas::runMoveCopy(geometry::Vec2 base, geometry::Vec2 target) {
    const bool copy = tool() == ProjectionTool::Copy;
    const std::vector<std::string> items = toolItems_;
    controller_.runCopy(copy ? tr("Copy") : tr("Move"),
                        moveByPointsCommand(controller_.session().project(), view_, items, base, target, copy), copy);
    // Repeated copies are made from the same originals and base point (bCAD / AutoCAD "multiple").
    if (copy) controller_.session().selectItems(items);
}

// --- mouse --------------------------------------------------------------------------------------

void ProjectionCanvas::toolPress(QPointF pixel, Qt::KeyboardModifiers mods) {
    const bool noSnap = (mods & Qt::AltModifier) != 0;
    closeCoordinateInput();
    switch (tool()) {
    case ProjectionTool::Fill: fillAt(toView(pixel)); return;
    case ProjectionTool::Stretch:
        if (picks_.empty()) {
            // First corner: drag the box, or click twice.
            pickPoint(snapPoint(toView(pixel), noSnap), mods);
            if (picks_.size() == 1) {
                drag_ = Drag::Box;
                boxStart_ = toScreen(picks_.front());
                boxEnd_ = pixel;
            }
            return;
        }
        pickPoint(snapPoint(toView(pixel), noSnap), mods);
        return;
    case ProjectionTool::Move:
    case ProjectionTool::Copy:
    case ProjectionTool::ArrayBetween:
        if (picks_.empty() && controller_.selectedItems().empty()) {
            // Nothing selected yet: the click selects the item under the cursor.
            ProjectionHit hit = hitAt(pixel);
            if (hit.kind == HitKind::None) {
                controller_.report(tr("Select the items first: click a part, or box-select with the Select tool."));
                return;
            }
            hit.kind = hit.partId.empty() ? HitKind::Outline : HitKind::Part;
            hit.edge.reset();
            selectFromHit(hit, false);
            updateHint();
            return;
        }
        pickPoint(snapPoint(toView(pixel), noSnap), mods);
        return;
    case ProjectionTool::Hole:
    case ProjectionTool::HoleRow:
    case ProjectionTool::Groove:
        // The panel under the cursor, not one that only shares the snapped point.
        if (picks_.empty()) target_ = targetAt(toView(pixel));
        [[fallthrough]];
    case ProjectionTool::OpeningCircle:
    case ProjectionTool::Measure: pickPoint(snapPoint(toView(pixel), noSnap), mods); return;
    default: return;
    }
}

void ProjectionCanvas::toolRelease(QPointF pixel, Qt::KeyboardModifiers mods) {
    drag_ = Drag::None;
    if (tool() != ProjectionTool::Stretch || picks_.size() != 1) return;
    if (std::hypot(pixel.x() - pressPos_.x(), pixel.y() - pressPos_.y()) < kToolDragPixels) return; // click-click
    pickPoint(snapPoint(toView(pixel), (mods & Qt::AltModifier) != 0), mods);
}

void ProjectionCanvas::finishBoxSelection(Qt::KeyboardModifiers mods) {
    drag_ = Drag::None;
    const geometry::Rect2 box = geometry::Rect2::fromCorners(toView(boxStart_), toView(boxEnd_));
    applyBoxSelection(box, boxEnd_.x() < boxStart_.x(), mods);
    updateHint();
    update();
}

void ProjectionCanvas::applyBoxSelection(geometry::Rect2 box, bool crossing, Qt::KeyboardModifiers mods) {
    const ProjectionBoxHits hits = selectInWindow(projection(), box, crossing);
    Session& session = controller_.session();
    const bool add = (mods & Qt::ShiftModifier) != 0, toggle = (mods & Qt::ControlModifier) != 0;
    controller_.setSelectedEdge(std::nullopt);
    if (!add && !toggle) {
        if (hits.itemIds.empty()) {
            session.setSelection({});
            return;
        }
        // Parts of ONE cabinet, the cabinet itself not inside the box: those parts.
        if (hits.itemIds.size() == 1 && !hits.partIds.empty())
            if (const ProjectedOutline* o = projection().findOutline(hits.itemIds.front());
                o && !insideRect(box, o->rect)) {
                Selection sel;
                sel.itemId = hits.itemIds.front();
                sel.partIds = hits.partIds;
                session.setSelection(sel);
                return;
            }
        session.selectItems(hits.itemIds);
        return;
    }
    std::vector<std::string> items = session.selection().allItems();
    for (const std::string& id : hits.itemIds) {
        const auto it = std::find(items.begin(), items.end(), id);
        if (it == items.end()) items.push_back(id);
        else if (toggle) items.erase(it);
    }
    session.selectItems(items);
}

// --- fill opening -------------------------------------------------------------------------------

void ProjectionCanvas::updateFillHover(geometry::Vec2 point) {
    const auto o = openingAt(projection(), point);
    if (o) {
        opening_ = o.value();
        openingError_.clear();
    } else {
        opening_.reset();
        openingError_ = QString::fromStdString(o.error().message);
    }
}

void ProjectionCanvas::fillAt(geometry::Vec2 point) {
    const auto* r = controller_.visibleResolved(); // the opening between the parts that are seen
    if (!r) return;
    lastPoint_ = point;
    FillOptions options = controller_.fillOptions();
    options.materialId = controller_.chosenMaterial(); // empty: the material of the bounding parts
    const auto plan = fillOpeningCommand(controller_.session().project(), *r, view_, point, options);
    if (!plan) {
        controller_.report(tr("Fill opening refused: %1").arg(QString::fromStdString(plan.error().message)), true);
        return;
    }
    const std::vector<std::string> ids = plan.value().newItemIds;
    if (controller_.run(tr("Fill opening"), plan.value().command)) controller_.session().selectItems(ids);
    updateFillHover(point);
    update();
}

// --- array --------------------------------------------------------------------------------------

void ProjectionCanvas::openArrayEntry() {
    const auto items = controller_.selectedItems();
    if (items.empty()) {
        controller_.report(tr("Select the items to array first."));
        return;
    }
    const geometry::Rect2 box = controller_.selectionRect(view_);
    const double stepU = box.empty() ? 100.0 : box.width();
    openEntry(tr("Array"),
              {{tr("Copies"), ValueKind::Count, double(controller_.arrayCount()), {}},
               {tr("→"), ValueKind::Length, stepU, {}},
               {tr("↑"), ValueKind::Length, 0.0, {}}},
              [this, stepU](const std::vector<std::optional<double>>& typed) {
                  const double n = typed.size() > 0 && typed[0] ? *typed[0] : controller_.arrayCount();
                  if (!std::isfinite(n) || std::round(n) < 1 || std::fabs(n - std::round(n)) > 1e-9) {
                      controller_.report(
                          tr("Array refused: the number of copies must be a whole number of at least 1."), true);
                      return;
                  }
                  const geometry::Vec2 step{typed.size() > 1 && typed[1] ? *typed[1] : stepU,
                                            typed.size() > 2 && typed[2] ? *typed[2] : 0.0};
                  controller_.arraySelection(view_, static_cast<int>(std::lround(n)), step);
                  updateHint();
              });
    controller_.report(tr("Array: number of copies, Tab, step to the right, Tab, step up; Enter makes the copies."));
}

// --- typed coordinates --------------------------------------------------------------------------

bool ProjectionCanvas::coordinateInputOpen() const { return coordLine_ && !coordLine_->isHidden(); }

bool ProjectionCanvas::openCoordinateInput(const QString& text) {
    if (!isPointTool(tool())) return false;
    if (!coordLine_) {
        coordLine_ = new QLineEdit(this);
        coordLine_->setObjectName(QStringLiteral("projectionCoordinateInput"));
        coordLine_->setPlaceholderText(tr("x,y   @dx,dy   @dist<angle"));
        coordLine_->setToolTip(tr("Point: x,y absolute · @dx,dy relative to the last point · @dist<angle polar · a "
                                  "single distance along the cursor direction. Enter applies, Esc cancels."));
        coordLine_->hide();
    }
    const int h = coordLine_->sizeHint().height();
    coordLine_->setGeometry(8, height() - h - 8, std::min(300, std::max(120, width() - 16)), h);
    coordLine_->setText(text);
    coordLine_->show();
    coordLine_->raise();
    coordLine_->setFocus(Qt::OtherFocusReason);
    inputError_.clear();
    updateHint();
    update();
    return true;
}

void ProjectionCanvas::closeCoordinateInput() {
    if (!coordinateInputOpen()) return;
    const bool focused = coordLine_->hasFocus();
    coordLine_->hide();
    coordLine_->clear();
    if (focused) setFocus(Qt::OtherFocusReason);
    update();
}

bool ProjectionCanvas::applyCoordinateInput() {
    if (!coordinateInputOpen()) return false;
    const QString text = coordLine_->text();
    const geometry::Vec2 from = lastPoint();
    std::optional<geometry::Vec2> direction;
    const geometry::Vec2 d = toolPoint_ - from;
    if (std::hypot(d.x, d.y) > 1e-9) direction = d;
    const auto parsed = parseCoordinateInput(text.toStdString(), from, direction);
    if (!parsed) {
        inputError_ = tr("Cannot use “%1”: %2").arg(text, QString::fromStdString(parsed.error().message));
        updateHint();
        return false;
    }
    closeCoordinateInput();
    if (picks_.empty()) target_.reset(); // the panel at the typed point, not under the cursor
    pickPoint(parsed.value().point);
    return true;
}

bool ProjectionCanvas::feedCoordinateInput(QKeyEvent* event) {
    switch (event->key()) {
    case Qt::Key_Escape:
        closeCoordinateInput();
        inputError_.clear();
        updateHint();
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter: applyCoordinateInput(); return true;
    case Qt::Key_Backspace: coordLine_->backspace(); return true;
    case Qt::Key_Left: coordLine_->cursorBackward(false); return true;
    case Qt::Key_Right: coordLine_->cursorForward(false); return true;
    default: break;
    }
    if (event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) return false;
    const QString text = event->text();
    if (text.isEmpty() || !text.front().isPrint()) return false;
    coordLine_->insert(text);
    return true;
}

// --- keys and hints -----------------------------------------------------------------------------

bool ProjectionCanvas::toolKey(QKeyEvent* event) {
    const int key = event->key();
    const auto mods = event->modifiers();
    const bool shift = (mods & Qt::ShiftModifier) != 0, ctrl = (mods & Qt::ControlModifier) != 0;
    if (key == Qt::Key_R && ctrl && shift) {
        controller_.rotateSelection(view_, -1);
        return true;
    }
    if (mods & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) return false;
    // Typing while a point is expected opens the coordinate line.
    const QString text = event->text();
    if (isPointTool(tool()) && text.size() == 1) {
        const QChar c = text.front();
        const bool starts = c.isDigit() || c == QLatin1Char('@') || c == QLatin1Char('-') || c == QLatin1Char('.') ||
                            c == QLatin1Char('(');
        // While drawing, digits type the panel size (value box); '@' types the opposite corner.
        if ((starts && !entryOpen_) || (c == QLatin1Char('@') && drag_ == Drag::Draw)) {
            if (entryOpen_) closeEntry();
            return openCoordinateInput(text);
        }
    }
    switch (key) {
    case Qt::Key_E: controller_.setTool(ProjectionTool::Stretch); return true;
    case Qt::Key_I: controller_.setTool(ProjectionTool::Fill); return true;
    case Qt::Key_V: controller_.setTool(ProjectionTool::Move); return true;
    case Qt::Key_C: controller_.setTool(ProjectionTool::Copy); return true;
    case Qt::Key_D: controller_.setTool(shift ? ProjectionTool::HoleRow : ProjectionTool::Hole); return true;
    case Qt::Key_J: controller_.setTool(shift ? ProjectionTool::Pocket : ProjectionTool::Groove); return true;
    case Qt::Key_W: controller_.setTool(shift ? ProjectionTool::Chamfer : ProjectionTool::RoundCorner); return true;
    case Qt::Key_N: controller_.setTool(shift ? ProjectionTool::OpeningRect : ProjectionTool::Notch); return true;
    case Qt::Key_L: controller_.setTool(ProjectionTool::Measure); return true;
    case Qt::Key_A:
        if (shift) controller_.setTool(ProjectionTool::ArrayBetween);
        else openArrayEntry();
        return true;
    case Qt::Key_R:
        if (!shift) return false; // R: Draw panel (projection_canvas_input.cpp)
        controller_.rotateSelection(view_, 1);
        return true;
    default: return false;
    }
}

QString ProjectionCanvas::stepHint() const {
    const QString esc = tr("Esc cancels");
    const bool selected = !controller_.selectedItems().empty();
    auto join = [&esc](const QString& text) { return text + QStringLiteral(" · ") + esc; };
    if (coordinateInputOpen())
        return join(tr("Type the point: x,y · @dx,dy from the last point · @dist<angle · a distance along the "
                       "cursor; Enter applies"));
    switch (tool()) {
    case ProjectionTool::Select:
        if (entryOpen_ && controller_.selectedFeature())
            return tr("Type the value (Tab: next field), Enter applies · Esc cancels");
        if (const auto key = drag_ == Drag::Box ? std::nullopt
                              : featureHover_    ? featureHover_
                                                 : controller_.selectedFeature()) {
            const QString text = featureText(*key);
            if (!text.isEmpty() && key->cutout >= 0)
                return key == controller_.selectedFeature() ? text + tr(" · Del deletes it")
                                                            : text + tr(" · click selects it");
            if (!text.isEmpty())
                return key == controller_.selectedFeature()
                           ? text + tr(" · drag moves it, click a distance to type it, double-click edits the values, "
                                       "Del deletes it")
                           : text + tr(" · click selects it, double-click edits the values");
        }
        if (drag_ == Drag::Box)
            return boxEnd_.x() < boxStart_.x()
                       ? tr("Crossing: selects everything the box touches (Shift adds, Ctrl toggles)")
                       : tr("Window: selects what lies completely inside the box (Shift adds, Ctrl toggles)");
        return tr("Select: click a part (Ctrl adds), drag on empty space to box-select (left to right: inside only, "
                  "right to left: touching too); drag edges to resize, parts to move");
    case ProjectionTool::RoundCorner:
    case ProjectionTool::Chamfer:
    case ProjectionTool::Notch:
    case ProjectionTool::OpeningRect:
    case ProjectionTool::OpeningCircle:
    case ProjectionTool::Hole:
    case ProjectionTool::HoleRow:
    case ProjectionTool::Groove:
    case ProjectionTool::Pocket:
    case ProjectionTool::Measure: return featureStepHint();
    case ProjectionTool::DrawPanel:
        if (drag_ == Drag::Draw)
            return join(tr("Draw panel: click the opposite corner, type the size (600x400 Enter) or @dx,dy"));
        return join(tr("Draw panel: click the first corner or type x,y"));
    case ProjectionTool::Mirror:
        return join(selected ? tr("Mirror: click a point of the mirror line (Shift: horizontal line, Ctrl: no copy)")
                             : tr("Mirror: select the items first"));
    case ProjectionTool::Scale:
        if (scaleBase_) return join(tr("Scale: type the new width and / or height, Enter"));
        return join(selected ? tr("Scale: click the base point") : tr("Scale: select the items first"));
    case ProjectionTool::Stretch:
        switch (picks_.size()) {
        case 0: return join(tr("Stretch: drag a crossing box (or click its first corner) over the edges to move"));
        case 1: return join(tr("Stretch: click the opposite corner of the crossing box"));
        case 2: return join(tr("Stretch: click the base point or type x,y"));
        default:
            return join(tr("Stretch: click the target point or type @dx,dy · parts crossing the box stretch, parts "
                           "inside move"));
        }
    case ProjectionTool::Fill: {
        const FillOptions o = controller_.fillOptions();
        if (opening_)
            return join(tr("Fill opening %1 × %2 mm (depth %3): click to add %4")
                            .arg(QString::fromStdString(core::formatLength(opening_->rect.width())),
                                 QString::fromStdString(core::formatLength(opening_->rect.height())),
                                 QString::fromStdString(core::formatLength(opening_->depthMax - opening_->depthMin)),
                                 orientationText(o.orientation, o.count)));
        return join(tr("Fill opening: point into a gap between panels, click to add %1 (options in the toolbar)")
                        .arg(orientationText(o.orientation, o.count)));
    }
    case ProjectionTool::Move:
    case ProjectionTool::Copy:
    case ProjectionTool::ArrayBetween: {
        const bool copy = tool() == ProjectionTool::Copy, array = tool() == ProjectionTool::ArrayBetween;
        if (entryOpen_ && array) return join(tr("Array: type the number of copies, Enter"));
        if (picks_.empty() && !selected)
            return join(array ? tr("Array between points: click the items to copy first")
                        : copy ? tr("Copy: click the items to copy first")
                               : tr("Move: click the items to move first"));
        if (picks_.empty())
            return join(array ? tr("Array between points: click the base point")
                        : copy ? tr("Copy: click the base point")
                               : tr("Move: click the base point"));
        if (array) return join(tr("Array between points: click where the last copy goes, or type @dx,dy"));
        return copy ? tr("Copy: click the target point or type @dx,dy; copies repeat until Esc")
                    : join(tr("Move: click the target point or type @dx,dy"));
    }
    }
    return {};
}

void ProjectionCanvas::updateHint() {
    if (!inputError_.isEmpty()) controller_.setHint(inputError_, true);
    else controller_.setHint(stepHint(), false);
}

// --- previews -----------------------------------------------------------------------------------

GapsAround ProjectionCanvas::movingGaps(const std::vector<std::string>& items, geometry::Vec2 delta) const {
    static const std::string kMoving = "\x01moving";
    Projection moved = projection();
    bool any = false;
    for (ProjectedPart& part : moved.parts) {
        if (!contains(items, part.itemId)) continue;
        part.rect.min = part.rect.min + delta;
        part.rect.max = part.rect.max + delta;
        part.itemId = kMoving; // the moving items are one block: never their own neighbours
        any = true;
    }
    if (!any) return {};
    const auto gaps = gapsAround(moved, kMoving);
    return gaps ? gaps.value() : GapsAround{};
}

std::vector<geometry::Rect2> ProjectionCanvas::stretchPreview(geometry::Rect2 box, geometry::Vec2 delta) const {
    std::vector<geometry::Rect2> out;
    auto stretch = [&](geometry::Rect2 r) -> std::optional<geometry::Rect2> {
        if (r.max.x < box.min.x || r.min.x > box.max.x || r.max.y < box.min.y || r.min.y > box.max.y)
            return std::nullopt;
        const auto in = [](double c, double a, double b) { return c >= a && c <= b; };
        const bool l = in(r.min.x, box.min.x, box.max.x), rt = in(r.max.x, box.min.x, box.max.x);
        const bool b = in(r.min.y, box.min.y, box.max.y), t = in(r.max.y, box.min.y, box.max.y);
        if (!l && !rt && !b && !t) return std::nullopt;
        if (l) r.min.x += delta.x;
        if (rt) r.max.x += delta.x;
        if (b) r.min.y += delta.y;
        if (t) r.max.y += delta.y;
        return geometry::Rect2::fromCorners(r.min, r.max);
    };
    const Projection& pr = projection();
    for (const ProjectedOutline& o : pr.outlines) // cabinets are judged by their outline
        if (auto r = stretch(o.rect)) out.push_back(*r);
    for (const ProjectedPart& part : pr.parts)
        if (!part.cabinetPart)
            if (auto r = stretch(part.rect)) out.push_back(*r);
    return out;
}

} // namespace fos::app::gui
