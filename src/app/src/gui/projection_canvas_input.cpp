// SPDX-License-Identifier: AGPL-3.0-only
// Projection view: mouse and keyboard interaction (painting: projection_canvas.cpp).
#include "projection_canvas.hpp"

#include "fos/app/engine_text.hpp"
#include "fos/app/session.hpp"

#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace fos::app::gui {
namespace {

constexpr double kDragPixels = 4.0;

bool isEdgeHit(const ProjectionHit& h) { return (h.kind == HitKind::Edge || h.kind == HitKind::Corner) && h.edge; }

double coordinate(const ProjectionEdge& e, geometry::Vec2 p) { return isVertical(e.side) ? p.x : p.y; }

ProjectionEdgeKey keyOf(const ProjectionEdge& e) { return {e.view, e.itemId, e.partId, e.side}; }

/// Keys the canvas uses itself while it has the focus (they must not trigger the window's
/// single-key shortcuts such as Home = fit 3D view, S = section, R = rotate tool).
/// `typing`: the value box is open; `coordinates`: a point is expected (typed coordinates).
bool canvasKey(const QKeyEvent* k, bool typing, bool coordinates) {
    const int key = k->key();
    // Ctrl+Shift+R: rotate the selection 90° clockwise in the view.
    if (key == Qt::Key_R && (k->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier)) ==
                                (Qt::ControlModifier | Qt::ShiftModifier) &&
        !(k->modifiers() & (Qt::AltModifier | Qt::MetaModifier)))
        return true;
    if (k->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) return false;
    if (key >= Qt::Key_0 && key <= Qt::Key_9) return true;
    switch (key) {
    case Qt::Key_At: case Qt::Key_ParenLeft: case Qt::Key_ParenRight: case Qt::Key_Less: case Qt::Key_Slash:
        return coordinates; // typed coordinates: @dx,dy  @dist<angle  (1200-36)/3
    case Qt::Key_Asterisk: case Qt::Key_Semicolon: return typing || coordinates; // separators
    case Qt::Key_X: return typing; // size separator
    case Qt::Key_Period: case Qt::Key_Comma: case Qt::Key_Minus: case Qt::Key_Plus: case Qt::Key_Backspace: case Qt::Key_Return: case Qt::Key_Enter:
    case Qt::Key_Tab: case Qt::Key_Backtab: case Qt::Key_Escape: case Qt::Key_Home: case Qt::Key_Delete:
    case Qt::Key_Left: case Qt::Key_Right: case Qt::Key_Up: case Qt::Key_Down: case Qt::Key_S: case Qt::Key_R:
    case Qt::Key_M: case Qt::Key_K: case Qt::Key_E: case Qt::Key_I: case Qt::Key_V: case Qt::Key_C: case Qt::Key_A:
    case Qt::Key_D: case Qt::Key_J: case Qt::Key_L: case Qt::Key_N: case Qt::Key_W:
        return true;
    default: return false;
    }
}

} // namespace

bool ProjectionCanvas::event(QEvent* event) {
    // While a coordinate is typed every plain key goes into it.
    if (event->type() == QEvent::ShortcutOverride && coordinateInputOpen() &&
        !(static_cast<QKeyEvent*>(event)->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
        event->accept();
        return true;
    }
    if (event->type() == QEvent::ShortcutOverride &&
        canvasKey(static_cast<QKeyEvent*>(event), entryOpen_, coordinateInputOpen() || isPointTool(tool()))) {
        event->accept();
        return true;
    }
    // Tab / Shift+Tab switch the value-box fields instead of moving the focus.
    if (event->type() == QEvent::KeyPress && entryOpen_) {
        auto* k = static_cast<QKeyEvent*>(event);
        if (k->key() == Qt::Key_Tab || k->key() == Qt::Key_Backtab) {
            keyPressEvent(k);
            return true;
        }
    }
    return QWidget::event(event);
}

HitPreference ProjectionCanvas::preference() const {
    const Selection& sel = controller_.session().selection();
    HitPreference pref;
    if (sel.itemId.empty() || !sel.extraItemIds.empty()) return pref;
    pref.itemId = sel.itemId;
    if (sel.partIds.size() == 1) {
        pref.partId = sel.partIds.front();
    } else if (sel.partIds.empty()) {
        for (const auto& part : projection().parts)
            if (part.itemId == sel.itemId && !part.cabinetPart) pref.partId = part.partId;
    }
    return pref;
}

ProjectionHit ProjectionCanvas::hitAt(QPointF pixel) const {
    const double tol = kPickPixels / std::max(pixelsPerMm(), 1e-6);
    const ProjectionHit hit = hitTest(projection(), toView(pixel), tol, preference());
    // A selected cabinet's outline wins only at its edges: a click inside picks the part there.
    if (hit.kind == HitKind::Outline) {
        ProjectionHit plain = hitTest(projection(), toView(pixel), tol);
        if (plain.kind != HitKind::None) return plain;
    }
    return hit;
}

geometry::Vec2 ProjectionCanvas::snapPoint(geometry::Vec2 raw, bool noSnap, std::optional<double>* guideU,
                                           std::optional<double>* guideV) const {
    const auto* r = controller_.visibleResolved();
    osnap_.reset();
    if (noSnap || !r) {
        if (guideU) guideU->reset();
        if (guideV) guideV->reset();
        return raw;
    }
    // Object snaps (corners, midpoints, intersections, ...) first, then edge lines and the grid.
    if (controller_.osnapEnabled() && isPointTool(tool())) {
        const double tolerance = controller_.osnapTolerance(pixelsPerMm());
        auto os = objectSnap(projection(), raw, tolerance, controller_.osnapModes(), osnapExclude(), osnapAnchor());
        // Hole and opening centres and the corners of outlines, when nearer than what was found.
        if (osnapExclude().empty()) {
            const bool point = os && os->kind != OsnapKind::Nearest && os->kind != OsnapKind::Tracking &&
                               os->kind != OsnapKind::Perpendicular;
            double best = point ? os->distance : tolerance;
            for (const bool centres : {false, true}) {
                if (!controller_.osnapModes().has(centres ? OsnapMode::Centre : OsnapMode::Corner)) continue;
                for (const geometry::Vec2& q : detailPoints(centres))
                    if (const double d = geometry::length(q - raw); d < best - 1e-9) {
                        best = d;
                        os = ObjectSnap{q, centres ? OsnapKind::Centre : OsnapKind::Corner, d, {}, {}};
                    }
            }
        }
        if (os) {
            if (guideU) guideU->reset();
            if (guideV) guideV->reset();
            osnap_ = std::move(os);
            return osnap_->point;
        }
    }
    const ViewSnap s = snapPointInView(*r, view_, raw, controller_.snapSettings(pixelsPerMm()));
    if (guideU) *guideU = s.guideU;
    if (guideV) *guideV = s.guideV;
    return s.value;
}

void ProjectionCanvas::updateHover(QPointF pixel) {
    const ProjectionHit before = hover_;
    hover_ = (tool() == ProjectionTool::Select) ? hitAt(pixel) : ProjectionHit{};
    toolPoint_ = snapPoint(toView(pixel), (QGuiApplication::keyboardModifiers() & Qt::AltModifier) != 0);
    featureHover_ = tool() == ProjectionTool::Select ? featureAt(pixel, hover_) : std::nullopt;
    if (tool() == ProjectionTool::Fill) updateFillHover(toView(pixel));
    updateToolHover(pixel);
    updateHint();
    Qt::CursorShape cursor = Qt::ArrowCursor;
    if (tool() != ProjectionTool::Select) {
        cursor = Qt::CrossCursor;
    } else if (featureHover_) {
        const bool movable = featureHover_ == controller_.selectedFeature();
        cursor = movable ? Qt::SizeAllCursor : Qt::PointingHandCursor;
    } else if (isEdgeHit(hover_)) {
        const ProjectionEdge& e = *hover_.edge;
        if (!e.mapping.editable()) cursor = Qt::ForbiddenCursor;
        else if (hover_.kind == HitKind::Corner) cursor = Qt::SizeAllCursor;
        else cursor = isVertical(e.side) ? Qt::SizeHorCursor : Qt::SizeVerCursor;
        const bool explain = !e.mapping.editable() || e.mapping.kind == EdgeEditKind::ConvertCabinet;
        if (explain && (!before.edge || before.edge->side != e.side || before.edge->partId != e.partId))
            controller_.report(QString::fromStdString(e.mapping.reason));
    } else if (hover_.kind == HitKind::Part || hover_.kind == HitKind::Outline) {
        cursor = Qt::OpenHandCursor;
    }
    setCursor(cursor);
    update();
}

void ProjectionCanvas::selectFromHit(const ProjectionHit& hit, bool additive) {
    Session& session = controller_.session();
    if (hit.kind == HitKind::None) {
        if (!additive) {
            session.setSelection({});
            controller_.setSelectedEdge(std::nullopt);
        }
        return;
    }
    const Selection& cur = session.selection();
    if (hit.partId.empty()) { // cabinet outline (or its edge)
        if (additive && !cur.itemId.empty() && cur.itemId != hit.itemId) session.toggleItemSelected(hit.itemId);
        else session.selectItem(hit.itemId);
    } else {
        const std::string& pid = hit.partId;
        const bool already = std::find(cur.partIds.begin(), cur.partIds.end(), pid) != cur.partIds.end();
        if (isEdgeHit(hit) && already && !additive) {
            // Clicking an edge of a selected part keeps the part selection.
        } else if (additive && !cur.itemId.empty() &&
                   (session.itemOfPart(pid) != cur.itemId || !cur.extraItemIds.empty())) {
            session.toggleItemSelected(session.itemOfPart(pid));
        } else {
            Selection sel = additive ? cur : Selection{};
            auto it = std::find(sel.partIds.begin(), sel.partIds.end(), pid);
            if (it != sel.partIds.end()) sel.partIds.erase(it);
            else sel.partIds.push_back(pid);
            if (!additive || session.itemOfPart(pid) != sel.itemId) sel.itemId.clear();
            session.setSelection(sel);
        }
    }
    if (isEdgeHit(hit)) controller_.setSelectedEdge(keyOf(*hit.edge));
    else controller_.setSelectedEdge(std::nullopt);
}

// --- value box ------------------------------------------------------------------------------

void ProjectionCanvas::openEntry(const QString& caption, std::vector<ValueField> fields, Commit commit) {
    caption_ = caption;
    fields_.define(std::move(fields));
    commit_ = std::move(commit);
    entryOpen_ = true;
    entryAnchor_ = mouse_.x() >= 0 ? mouse_ : QPointF(width() / 2.0, height() / 2.0);
    update();
}

void ProjectionCanvas::closeEntry() {
    entryOpen_ = false;
    commit_ = nullptr;
    caption_.clear();
    fields_.define({});
    update();
}

bool ProjectionCanvas::feedEntry(QKeyEvent* event) {
    switch (event->key()) {
    case Qt::Key_Backspace: fields_.backspace(); break;
    case Qt::Key_Tab: fields_.next(); break;
    case Qt::Key_Backtab: fields_.previous(); break;
    case Qt::Key_Return:
    case Qt::Key_Enter: {
        const auto typed = fields_.typedValues();
        if (!typed) {
            controller_.report(engineText(typed.error().message), true);
            return true;
        }
        Commit commit = std::move(commit_);
        const auto values = typed.value();
        closeEntry();
        if (commit) commit(values);
        return true;
    }
    default: {
        const QString text = event->text();
        if (text.size() != 1 || !fields_.feed(text.front(), true)) return false;
    }
    }
    update();
    return true;
}

void ProjectionCanvas::openEdgeEntry(const ProjectionEdge& edge) {
    if (!edge.mapping.editable()) {
        controller_.report(QString::fromStdString(edge.mapping.reason));
        return;
    }
    const double size = std::fabs(edge.position - edge.opposite);
    openEntry(tr("Edge"), {{tr("Size"), ValueKind::Length, size, {}}, {tr("Grow by"), ValueKind::Length, 0.0, {}}},
              [this, edge](const std::vector<std::optional<double>>& typed) {
                  const project::Project& prj = controller_.session().project();
                  if (typed.size() > 0 && typed[0]) controller_.run(tr("Resize"), setEdgeSizeCommand(prj, edge, *typed[0]));
                  else if (typed.size() > 1 && typed[1])
                      controller_.run(tr("Resize"), moveEdgeByCommand(prj, edge, outwardSign(edge.side) * *typed[1]));
              });
}

bool ProjectionCanvas::editDimension(std::size_t index) {
    if (index >= dims_.size() || !dims_[index].editable || (!dims_[index].command && !dims_[index].apply)) return false;
    const ProjectionDimension dim = dims_[index];
    mouse_ = dim.label.center();
    openEntry(dim.caption, {{dim.caption, ValueKind::Length, dim.value, {}}},
              [this, dim](const std::vector<std::optional<double>>& typed) {
                  if (typed.empty() || !typed[0]) return;
                  if (dim.apply) return dim.apply(*typed[0]);
                  controller_.run(dim.caption, dim.command(controller_.session().project(), *typed[0]));
              });
    return true;
}

void ProjectionCanvas::cancelInteraction() {
    drag_ = Drag::None;
    dragEdge_.reset();
    edgeGuide_.reset();
    moveItems_.clear();
    moveSnap_ = {};
    guideU_.reset();
    guideV_.reset();
    scaleBase_.reset();
    dragFeature_.reset();
    dragOpening_.reset();
    featureCopy_ = false;
    copyTarget_.reset();
    copyPlan_.reset();
    copyError_.clear();
    copyKey_.clear();
    pressFeature_.reset();
    featureHover_.reset();
    target_.reset();
    corner_.reset();
    measure_.reset();
    if (entryOpen_) closeEntry();
    resetPicks();
    closeCoordinateInput();
    opening_.reset();
    openingError_.clear();
    osnap_.reset();
    inputError_.clear();
    unsetCursor();
    updateHint();
    update();
}

// --- edge drag ------------------------------------------------------------------------------

void ProjectionCanvas::beginEdgeDrag(const ProjectionEdge& edge) {
    if (!edge.mapping.editable()) {
        controller_.report(QString::fromStdString(edge.mapping.reason));
        drag_ = Drag::None;
        return;
    }
    ProjectionHit hit;
    hit.kind = HitKind::Edge;
    hit.itemId = edge.itemId;
    hit.partId = edge.partId;
    hit.edge = edge;
    selectFromHit(hit, false);
    dragEdge_ = edge;
    edgePos_ = edge.position;
    drag_ = Drag::Edge;
    openEntry(tr("Size"), {{tr("Size"), ValueKind::Length, std::fabs(edge.position - edge.opposite), {}}},
              [this](const std::vector<std::optional<double>>& typed) {
                  finishEdgeDrag(typed.empty() ? std::nullopt : typed[0]);
              });
}

void ProjectionCanvas::updateEdgeDrag(QPointF pixel, bool noSnap) {
    if (!dragEdge_) return;
    const double raw = coordinate(*dragEdge_, toView(pixel));
    if (noSnap) {
        edgePos_ = raw;
        edgeGuide_.reset();
    } else {
        const EdgeSnap s = snapEdgePosition(projection(), *dragEdge_, raw, controller_.snapSettings(pixelsPerMm()));
        edgePos_ = s.position;
        edgeGuide_ = s.guide;
    }
    fields_.setLive(0, std::fabs(edgePos_ - dragEdge_->opposite));
    entryAnchor_ = pixel;
    update();
}

void ProjectionCanvas::finishEdgeDrag(std::optional<double> typedSize) {
    if (!dragEdge_) return;
    const ProjectionEdge edge = *dragEdge_;
    const double position = edgePos_;
    if (entryOpen_) closeEntry();
    drag_ = Drag::None;
    dragEdge_.reset();
    edgeGuide_.reset();
    update();
    const project::Project& prj = controller_.session().project();
    if (typedSize) controller_.run(tr("Resize"), setEdgeSizeCommand(prj, edge, *typedSize));
    else if (std::fabs(position - edge.position) > 1e-9) controller_.run(tr("Resize"), moveEdgeCommand(prj, edge, position));
}

// --- move drag ------------------------------------------------------------------------------

void ProjectionCanvas::updateMoveDrag(QPointF pixel, bool noSnap) {
    const geometry::Vec2 raw = toView(pixel) - moveStart_;
    const auto* r = controller_.visibleResolved();
    if (noSnap || !r) {
        moveSnap_ = {};
        moveSnap_.value = raw;
    } else {
        moveSnap_ = snapMoveInView(*r, view_, moveItems_, raw, controller_.snapSettings(pixelsPerMm()));
    }
    fields_.setLive(0, moveSnap_.value.x);
    fields_.setLive(1, moveSnap_.value.y);
    entryAnchor_ = pixel;
    update();
}

void ProjectionCanvas::finishMoveDrag(bool copy, std::optional<geometry::Vec2> typed) {
    const geometry::Vec2 delta = typed ? *typed : moveSnap_.value;
    if (entryOpen_) closeEntry();
    drag_ = Drag::None;
    moveItems_.clear();
    moveSnap_ = {};
    update();
    if (std::fabs(delta.x) < 1e-9 && std::fabs(delta.y) < 1e-9) return;
    controller_.moveSelection(view_, delta, copy);
}

// --- draw panel -------------------------------------------------------------------------------

void ProjectionCanvas::updateDraw(QPointF pixel, bool noSnap) {
    drawEnd_ = snapPoint(toView(pixel), noSnap, &guideU_, &guideV_);
    fields_.setLive(0, std::fabs(drawEnd_.x - drawStart_.x));
    fields_.setLive(1, std::fabs(drawEnd_.y - drawStart_.y));
    entryAnchor_ = pixel;
    update();
}

void ProjectionCanvas::finishDraw(std::optional<std::pair<double, double>> typedSize) {
    geometry::Vec2 end = drawEnd_;
    if (typedSize) {
        const double su = drawEnd_.x < drawStart_.x ? -1.0 : 1.0, sv = drawEnd_.y < drawStart_.y ? -1.0 : 1.0;
        end = {drawStart_.x + su * typedSize->first, drawStart_.y + sv * typedSize->second};
    }
    if (entryOpen_) closeEntry();
    drag_ = Drag::None;
    guideU_.reset();
    guideV_.reset();
    update();
    const geometry::Rect2 rect = geometry::Rect2::fromCorners(drawStart_, end);
    if (rect.width() < 1 || rect.height() < 1) {
        controller_.report(tool() == ProjectionTool::DrawPanel
                               ? tr("Drag a rectangle (or type its size, e.g. 600x400 Enter) to draw a panel.")
                               : tr("Drag a rectangle or type its size, e.g. 100x50 Enter."));
        return;
    }
    if (tool() != ProjectionTool::DrawPanel) {
        finishRectangle(rect);
        updateHint();
        return;
    }
    DrawPanelRequest req;
    req.view = view_;
    req.rect = rect;
    req.materialId = controller_.newPanelMaterial();
    // Depth: inside a cabinet the panel spans the cabinet's depth (a shelf, partition or back);
    // elsewhere it starts at depth 0 and is 500 mm deep when seen edge-on.
    const Projection& pr = projection();
    const geometry::Vec2 c = rect.center();
    for (auto it = pr.outlines.rbegin(); it != pr.outlines.rend(); ++it) {
        const auto& o = *it;
        if (c.x >= o.rect.min.x && c.x <= o.rect.max.x && c.y >= o.rect.min.y && c.y <= o.rect.max.y) {
            req.depth = o.depthFar;
            req.depthSize = std::max(1.0, o.depthNear - o.depthFar);
            break;
        }
    }
    if (req.materialId.empty()) {
        controller_.report(tr("Draw panel refused: the project has no material for new panels."), true);
        return;
    }
    const auto plan = drawPanelRectCommand(controller_.session().project(), req);
    if (!plan) {
        controller_.report(tr("Draw panel refused: %1").arg(engineText(plan.error().message)), true);
        return;
    }
    const std::string id = plan.value().newItemId;
    if (controller_.run(tr("Draw panel"), plan.value().command)) controller_.session().selectItem(id);
}

// --- mirror / scale ---------------------------------------------------------------------------

void ProjectionCanvas::startDraw(geometry::Vec2 point) {
    drawStart_ = drawEnd_ = point;
    lastPoint_ = point;
    drag_ = Drag::Draw;
    const QString caption = tool() == ProjectionTool::Notch         ? tr("Notch")
                            : tool() == ProjectionTool::OpeningRect ? tr("Opening")
                            : tool() == ProjectionTool::Pocket      ? tr("Pocket")
                                                                    : tr("Panel");
    openEntry(caption, {{tr("W"), ValueKind::Length, 0.0, {}}, {tr("H"), ValueKind::Length, 0.0, {}}},
              [this](const std::vector<std::optional<double>>& typed) {
                  if (typed.size() == 2 && typed[0] && typed[1]) finishDraw(std::make_pair(*typed[0], *typed[1]));
                  else finishDraw(std::nullopt);
              });
    updateHint();
}

void ProjectionCanvas::clickTool(geometry::Vec2 point, Qt::KeyboardModifiers mods) {
    const auto items = controller_.selectedItems();
    const auto* r = controller_.session().resolved();
    lastPoint_ = point;
    if (items.empty() || !r) {
        controller_.report(tr("Select the parts first (Select tool), then pick the point."));
        return;
    }
    if (tool() == ProjectionTool::Mirror) {
        MirrorLine line;
        line.vertical = !(mods & Qt::ShiftModifier);
        line.position = line.vertical ? point.x : point.y;
        const bool keep = !(mods & Qt::ControlModifier);
        controller_.runCopy(tr("Mirror"),
                            mirrorInViewCommand(controller_.session().project(), *r, items, view_, line, keep), true);
        return;
    }
    if (tool() == ProjectionTool::Scale) {
        // Base point picked: type the new width and / or height of the selection (factor = new / old).
        geometry::Rect2 box;
        for (const auto& part : projection().parts)
            if (std::find(items.begin(), items.end(), part.itemId) != items.end()) box.expand(part.rect);
        if (box.empty()) return;
        scaleBase_ = point;
        const double w = box.width(), h = box.height();
        openEntry(tr("Scale to"), {{tr("W"), ValueKind::Length, w, {}}, {tr("H"), ValueKind::Length, h, {}}},
                  [this, items, w, h](const std::vector<std::optional<double>>& typed) {
                      const auto* res = controller_.session().resolved();
                      const geometry::Vec2 base = scaleBase_.value_or(toolPoint_);
                      scaleBase_.reset();
                      if (!res || typed.size() < 2 || (!typed[0] && !typed[1])) return;
                      const double fu = typed[0] ? *typed[0] / std::max(w, 1e-9) : *typed[1] / std::max(h, 1e-9);
                      const double fv = typed[1] ? *typed[1] / std::max(h, 1e-9) : fu;
                      controller_.run(tr("Scale"), scaleInViewCommand(controller_.session().project(), *res, items,
                                                                       view_, base, fu, fv));
                  });
        controller_.report(tr("Type the new width and / or height (Tab switches), Enter scales about the point."));
    }
}

// --- Qt events --------------------------------------------------------------------------------

void ProjectionCanvas::mousePressEvent(QMouseEvent* event) {
    setFocus(Qt::MouseFocusReason);
    pressPos_ = lastPos_ = mouse_ = event->position();
    pressMods_ = event->modifiers();
    if (event->button() == Qt::MiddleButton) {
        drag_ = Drag::Pan;
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (event->button() == Qt::RightButton) {
        drag_ = Drag::RightPending;
        return;
    }
    if (event->button() != Qt::LeftButton) return;
    if (entryOpen_ && drag_ == Drag::None && tool() != ProjectionTool::Scale && tool() != ProjectionTool::OpeningCircle)
        closeEntry();
    switch (tool()) {
    case ProjectionTool::Select:
        for (std::size_t i = 0; i < dims_.size(); ++i)
            if (dims_[i].label.contains(event->position()) && editDimension(i)) return;
        pressHit_ = hitAt(event->position());
        pressFeature_ = featureAt(event->position(), pressHit_);
        drag_ = Drag::Pending;
        break;
    case ProjectionTool::RoundCorner:
    case ProjectionTool::Chamfer: pickCorner(toView(event->position())); break;
    case ProjectionTool::CopyMachining: clickCopyTarget(toView(event->position())); break;
    case ProjectionTool::DrawPanel:
    case ProjectionTool::Notch:
    case ProjectionTool::OpeningRect:
    case ProjectionTool::Pocket:
        if (drag_ == Drag::Draw) { // second click of click-click drawing
            updateDraw(event->position(), (event->modifiers() & Qt::AltModifier) != 0);
            finishDraw(std::nullopt);
            return;
        }
        closeCoordinateInput();
        startDraw(snapPoint(toView(event->position()), (event->modifiers() & Qt::AltModifier) != 0, &guideU_, &guideV_));
        break;
    case ProjectionTool::Mirror:
    case ProjectionTool::Scale:
        closeCoordinateInput();
        clickTool(snapPoint(toView(event->position()), (event->modifiers() & Qt::AltModifier) != 0), event->modifiers());
        break;
    case ProjectionTool::Stretch:
    case ProjectionTool::Fill:
    case ProjectionTool::Move:
    case ProjectionTool::Copy:
    case ProjectionTool::OpeningCircle:
    case ProjectionTool::Hole:
    case ProjectionTool::HoleRow:
    case ProjectionTool::Groove:
    case ProjectionTool::Measure:
    case ProjectionTool::ArrayBetween: toolPress(event->position(), event->modifiers()); break;
    }
}

void ProjectionCanvas::mouseMoveEvent(QMouseEvent* event) {
    const QPointF pos = event->position();
    const QPointF d = pos - lastPos_;
    mouse_ = pos;
    const bool noSnap = (event->modifiers() & Qt::AltModifier) != 0;
    const bool past = std::hypot(pos.x() - pressPos_.x(), pos.y() - pressPos_.y()) >= kDragPixels;
    switch (drag_) {
    case Drag::RightPending:
        if (!past) break;
        drag_ = Drag::Pan;
        setCursor(Qt::ClosedHandCursor);
        [[fallthrough]];
    case Drag::Pan: {
        ProjectionCamera& cam = controller_.camera();
        const geometry::Vec2 c = fos::app::toView(view_, cam.centre());
        const double s = pixelsPerMm();
        cam.setCentre(fromView(view_, {c.x - d.x() / s, c.y + d.y() / s}, viewDepth(view_, cam.centre())));
        break;
    }
    case Drag::Pending:
        if (!past) break;
        if (pressFeature_ && pressFeature_ == controller_.selectedFeature()) {
            // Only a selected hole moves: dragging a board full of holes must not move one by accident.
            const auto m = findMachining(*pressFeature_);
            const ProjectedOpening* opening = m ? nullptr : findOpening(*pressFeature_);
            if (m || opening) {
                featureCopy_ = (event->modifiers() & Qt::ControlModifier) != 0;
                if (m) beginFeatureDrag(*m);
                else beginOpeningDrag(*opening);
                updateFeatureDrag(pos, noSnap);
                break;
            }
        }
        if (isEdgeHit(pressHit_) && !pressFeature_ && pressHit_.edge->mapping.editable()) {
            beginEdgeDrag(*pressHit_.edge);
            if (drag_ == Drag::Edge) updateEdgeDrag(pos, noSnap);
        } else if (pressHit_.kind != HitKind::None) {
            // Moving an unselected part selects it first; a part of the selection moves the selection.
            const auto items = controller_.selectedItems();
            if (std::find(items.begin(), items.end(), pressHit_.itemId) == items.end()) {
                ProjectionHit plain = pressHit_;
                plain.kind = pressHit_.partId.empty() ? HitKind::Outline : HitKind::Part;
                plain.edge.reset();
                selectFromHit(plain, false);
            }
            moveItems_ = controller_.selectedItems();
            moveStart_ = toView(pressPos_);
            drag_ = Drag::Move;
            setCursor(Qt::ClosedHandCursor);
            openEntry(tr("Move"), {{tr("→"), ValueKind::Length, 0.0, {}}, {tr("↑"), ValueKind::Length, 0.0, {}}},
                      [this](const std::vector<std::optional<double>>& typed) {
                          geometry::Vec2 v = moveSnap_.value;
                          if (typed.size() == 2) {
                              if (typed[0]) v.x = *typed[0];
                              if (typed[1]) v.y = *typed[1];
                          }
                          finishMoveDrag(moveCopy_, v);
                      });
            updateMoveDrag(pos, noSnap);
        } else {
            // Empty space: box selection (left to right = window, right to left = crossing).
            drag_ = Drag::Box;
            boxStart_ = pressPos_;
            boxEnd_ = pos;
            updateHint();
            update();
        }
        break;
    case Drag::Box:
        boxEnd_ = pos;
        if (tool() == ProjectionTool::Stretch) toolPoint_ = snapPoint(toView(pos), noSnap);
        updateHint();
        update();
        break;
    case Drag::Edge: updateEdgeDrag(pos, noSnap); break;
    case Drag::Feature:
        featureCopy_ = (event->modifiers() & Qt::ControlModifier) != 0; // as for whole parts
        updateFeatureDrag(pos, noSnap);
        break;
    case Drag::Move:
        moveCopy_ = (event->modifiers() & Qt::ControlModifier) != 0;
        caption_ = moveCopy_ ? tr("Copy") : tr("Move");
        updateMoveDrag(pos, noSnap);
        break;
    case Drag::Draw: updateDraw(pos, noSnap); break;
    case Drag::None:
        mirrorHorizontal_ = (event->modifiers() & Qt::ShiftModifier) != 0;
        updateHover(pos);
        break;
    }
    lastPos_ = pos;
}

void ProjectionCanvas::mouseReleaseEvent(QMouseEvent* event) {
    const bool ctrl = (event->modifiers() & Qt::ControlModifier) != 0;
    switch (drag_) {
    case Drag::Pending:
        drag_ = Drag::None;
        if (pressFeature_ && !ctrl) selectFeature(pressHit_, *pressFeature_);
        else selectFromHit(pressHit_, ctrl);
        break;
    case Drag::RightPending: {
        drag_ = Drag::None;
        const ProjectionHit hit = hitAt(event->position());
        controller_.showContextMenu(this, mapToGlobal(event->position().toPoint()), hit.partId);
        break;
    }
    case Drag::Pan: drag_ = Drag::None; break;
    case Drag::Box:
        if (tool() == ProjectionTool::Select) finishBoxSelection(event->modifiers());
        else toolRelease(event->position(), event->modifiers());
        break;
    case Drag::Edge: {
        std::optional<double> typed;
        if (const auto t = fields_.typedValues(); t && !t.value().empty()) typed = t.value()[0];
        finishEdgeDrag(typed);
        break;
    }
    case Drag::Feature: {
        featureCopy_ = ctrl;
        geometry::Vec2 delta = featureDelta_;
        if (const auto t = fields_.typedValues(); t && t.value().size() == 2)
            delta = {t.value()[0].value_or(delta.x), t.value()[1].value_or(delta.y)};
        finishFeatureDrag(delta);
        break;
    }
    case Drag::Move: {
        std::optional<geometry::Vec2> typed;
        if (const auto t = fields_.typedValues(); t && t.value().size() == 2 && (t.value()[0] || t.value()[1]))
            typed = geometry::Vec2{t.value()[0].value_or(moveSnap_.value.x), t.value()[1].value_or(moveSnap_.value.y)};
        finishMoveDrag(ctrl, typed);
        break;
    }
    case Drag::Draw: {
        // A click without dragging keeps the start point: the size can be typed (600x400 Enter).
        if (std::hypot(event->position().x() - pressPos_.x(), event->position().y() - pressPos_.y()) < kDragPixels) {
            drag_ = Drag::Draw;
            return;
        }
        std::optional<std::pair<double, double>> typed;
        if (const auto t = fields_.typedValues(); t && t.value().size() == 2 && t.value()[0] && t.value()[1])
            typed = std::make_pair(*t.value()[0], *t.value()[1]);
        finishDraw(typed);
        break;
    }
    case Drag::None: break;
    }
    updateHover(event->position());
}

void ProjectionCanvas::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || tool() != ProjectionTool::Select) return;
    const ProjectionHit hit = hitAt(event->position());
    if (const auto feature = featureAt(event->position(), hit)) {
        drag_ = Drag::None;
        selectFeature(hit, *feature);
        if (const auto m = findMachining(*feature)) openFeatureEntry(*m);
        else openOpeningEntry(*feature);
        updateHint();
        return;
    }
    if (!isEdgeHit(hit)) return;
    drag_ = Drag::None;
    selectFromHit(hit, false);
    openEdgeEntry(*hit.edge);
}

void ProjectionCanvas::wheelEvent(QWheelEvent* event) {
    const double steps = event->angleDelta().y() / 120.0;
    if (steps != 0) zoomAt(event->position(), std::pow(1.2, steps));
    event->accept();
}

void ProjectionCanvas::leaveEvent(QEvent* event) {
    QWidget::leaveEvent(event);
    if (drag_ == Drag::None) {
        hover_ = {};
        opening_.reset();
        featureHover_.reset();
        if (picks_.empty()) target_.reset();
        if (!entryOpen_) corner_.reset();
        if (picks_.empty()) osnap_.reset();
        update();
    }
}

void ProjectionCanvas::keyPressEvent(QKeyEvent* event) {
    const int key = event->key();
    if (coordinateInputOpen() && feedCoordinateInput(event)) {
        event->accept();
        return;
    }
    if (key == Qt::Key_Escape) {
        if (drag_ != Drag::None || entryOpen_ || scaleBase_ || !picks_.empty() || !inputError_.isEmpty() ||
            measure_)
            cancelInteraction();
        else if (controller_.selectedEdge()) controller_.setSelectedEdge(std::nullopt);
        else if (tool() != ProjectionTool::Select) controller_.setTool(ProjectionTool::Select);
        else if (controller_.selectedFeature()) controller_.setSelectedFeature(std::nullopt);
        else controller_.session().setSelection({});
        event->accept();
        return;
    }
    if (entryOpen_ && feedEntry(event)) {
        event->accept();
        return;
    }
    if (toolKey(event)) {
        event->accept();
        return;
    }
    const auto edge = selectedEdge();
    // Typing a number with a selected edge opens its value box (size, Tab: grow by).
    if (!entryOpen_ && drag_ == Drag::None && edge && event->text().size() == 1 &&
        (event->text().front().isDigit() || event->text().front() == QLatin1Char('.'))) {
        openEdgeEntry(*edge);
        if (entryOpen_) feedEntry(event);
        event->accept();
        return;
    }
    const double step = (event->modifiers() & Qt::ShiftModifier) ? 10.0 : 1.0;
    geometry::Vec2 nudge{0, 0};
    switch (key) {
    case Qt::Key_Left: nudge = {-step, 0}; break;
    case Qt::Key_Right: nudge = {step, 0}; break;
    case Qt::Key_Up: nudge = {0, step}; break;
    case Qt::Key_Down: nudge = {0, -step}; break;
    case Qt::Key_Home: emit fitRequested(); break;
    case Qt::Key_Delete: controller_.deleteSelection(); break;
    case Qt::Key_S: controller_.setTool(ProjectionTool::Select); break;
    case Qt::Key_R: controller_.setTool(ProjectionTool::DrawPanel); break;
    case Qt::Key_M: controller_.setTool(ProjectionTool::Mirror); break;
    case Qt::Key_K: controller_.setTool(ProjectionTool::Scale); break;
    default: QWidget::keyPressEvent(event); return;
    }
    if (nudge.x != 0 || nudge.y != 0) {
        // With a selected editable edge, arrows across it move that edge; otherwise they move the selection.
        if (controller_.selectedFeature()) {
            nudgeFeature(nudge);
        } else if (edge && edge->mapping.editable() && (isVertical(edge->side) ? nudge.x != 0 : nudge.y != 0)) {
            const double d = isVertical(edge->side) ? nudge.x : nudge.y;
            controller_.run(tr("Resize"), moveEdgeByCommand(controller_.session().project(), *edge, d));
        } else if (!controller_.selectedItems().empty()) {
            controller_.moveSelection(view_, nudge, false);
        }
    }
    event->accept();
}

} // namespace fos::app::gui
