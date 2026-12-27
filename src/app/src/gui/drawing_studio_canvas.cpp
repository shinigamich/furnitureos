// SPDX-License-Identifier: AGPL-3.0-only
#include "drawing_studio_canvas.hpp"

#include "fos/printing/paint.hpp"
#include "fos/app/engine_text.hpp"

#include <QApplication>
#include <QClipboard>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>

#include <cmath>

namespace fos::app::gui {
namespace {
using drawings::DraftDimensionKind;
using drawings::DraftPoint;
using geometry::Vec2;

constexpr double kSnapPixels = 9.0;

QColor rgb(std::uint32_t c) { return QColor::fromRgb((c >> 16) & 0xff, (c >> 8) & 0xff, c & 0xff); }

Vec2 normalOf(DraftDimensionKind kind, Vec2 p1, Vec2 p2) {
    if (kind == DraftDimensionKind::Horizontal) return {0, 1};
    if (kind == DraftDimensionKind::Vertical) return {-1, 0};
    const double len = geometry::length(p2 - p1);
    if (len <= 1e-9) return {0, 1};
    const Vec2 d = (p2 - p1) * (1.0 / len);
    return {-d.y, d.x};
}
} // namespace

DraftCanvas::DraftCanvas(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("draftCanvas"));
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(200, 200);
    setAutoFillBackground(false);
    style_.weight = 0.35;
}

void DraftCanvas::setSheet(const drawings::DraftDocument* doc, std::size_t sheetIndex,
                           const drawings::DraftSheetRender* render) {
    const bool sheetChanged = sheetIndex != sheet_ || (render_ == nullptr) != (render == nullptr);
    doc_ = doc;
    sheet_ = sheetIndex;
    render_ = render;
    if (sheetChanged) {
        points_.clear();
        run_.reset();
        resetModify();
        fitted_ = false;
    }
    // Drop selected ids that no longer exist.
    if (render_ != nullptr) {
        std::vector<std::string> keep;
        for (const auto& id : selection_)
            if (render_->findEntity(id) != nullptr) keep.push_back(id);
        if (keep.size() != selection_.size()) {
            selection_ = std::move(keep);
            emit selectionChanged();
        }
        if (!selectedView_.empty() && render_->findView(selectedView_) == nullptr) {
            selectedView_.clear();
            emit selectionChanged();
        }
        if (!modifyEntity_.empty() && render_->findEntity(modifyEntity_) == nullptr) modifyEntity_.clear();
        if (!hoverEntity_.empty() && render_->findEntity(hoverEntity_) == nullptr) hoverEntity_.clear();
        preview_.clear();
    }
    rebuildLayers();
    if (!fitted_ && render_ != nullptr && width() > 0) zoomToFit();
    update();
}

void DraftCanvas::rebuildLayers() {
    groups_.clear();
    if (render_ == nullptr || doc_ == nullptr) return;
    // Group 0: sheet furniture and model views (black); then one group per layer colour.
    std::vector<std::string> keys{std::string()};
    groups_.push_back({Qt::black, {}});
    for (std::size_t i = 0; i < render_->sheet.primitives.size(); ++i) {
        const std::string& layer = i < render_->primitiveLayers.size() ? render_->primitiveLayers[i] : keys.front();
        std::size_t g = 0;
        for (; g < keys.size(); ++g)
            if (keys[g] == layer) break;
        if (g == keys.size()) {
            keys.push_back(layer);
            const drawings::DraftLayer* l = drawings::findLayer(*doc_, layer);
            groups_.push_back({l != nullptr ? rgb(l->color) : QColor(Qt::black), {}});
        }
        groups_[g].sheet.primitives.push_back(render_->sheet.primitives[i]);
    }
    for (LayerGroup& g : groups_) {
        g.sheet.width = render_->sheet.width;
        g.sheet.height = render_->sheet.height;
    }
}

void DraftCanvas::setTool(Tool tool) {
    tool_ = tool;
    points_.clear();
    run_.reset();
    resetModify();
    message_.clear();
    defineValues();
    // Offset starts with the selected object when exactly one that can be offset is selected.
    if (tool == Tool::Offset && selection_.size() == 1 && doc_ != nullptr && sheet_ < doc_->sheets.size())
        if (const auto* e = drawings::findEntity(doc_->sheets[sheet_], selection_.front());
            e != nullptr && (std::holds_alternative<drawings::DraftLine>(e->shape) ||
                             std::holds_alternative<drawings::DraftPolyline>(e->shape) ||
                             std::holds_alternative<drawings::DraftCircle>(e->shape) ||
                             std::holds_alternative<drawings::DraftArc>(e->shape)))
            modifyEntity_ = e->id;
    setCursor(tool == Tool::Select ? Qt::ArrowCursor : Qt::CrossCursor);
    emit toolChanged(tool);
    emit statusChanged(toolHint());
    update();
}

void DraftCanvas::setSelection(std::vector<std::string> ids) {
    selection_ = std::move(ids);
    if (!selection_.empty()) selectedView_.clear();
    emit selectionChanged();
    update();
}

void DraftCanvas::selectView(const std::string& viewId) {
    selectedView_ = viewId;
    selection_.clear();
    emit selectionChanged();
    update();
}

void DraftCanvas::zoomToFit() {
    if (render_ == nullptr || render_->sheet.width <= 0) return;
    const double sx = (width() - 20.0) / render_->sheet.width, sy = (height() - 20.0) / render_->sheet.height;
    scale_ = std::max(0.2, std::min(sx, sy));
    offset_ = {(width() - render_->sheet.width * scale_) / 2.0, (height() - render_->sheet.height * scale_) / 2.0};
    fitted_ = true;
    update();
}

QPointF DraftCanvas::toWidget(Vec2 p) const {
    const double h = render_ != nullptr ? render_->sheet.height : 0.0;
    return {offset_.x() + p.x * scale_, offset_.y() + (h - p.y) * scale_};
}

Vec2 DraftCanvas::toPaper(QPointF q) const {
    const double h = render_ != nullptr ? render_->sheet.height : 0.0;
    return {(q.x() - offset_.x()) / scale_, h - (q.y() - offset_.y()) / scale_};
}

double DraftCanvas::tolerance() const { return kSnapPixels / scale_; }

void DraftCanvas::updateSnap(Vec2 raw) {
    cursor_ = raw;
    snapHit_.reset();
    if (render_ == nullptr || tool_ == Tool::Select || tool_ == Tool::PlaceView || isModifyTool()) return;
    drawings::SnapOptions o = snap_;
    o.tolerance = tolerance();
    std::optional<Vec2> from;
    if (!points_.empty()) from = drawings::resolvedPoint(points_.back(), *render_);
    else if (run_) from = drawings::resolvedPoint(run_->last, *render_);
    snapHit_ = drawings::snapPoint(*render_, raw, o, from);
}

DraftPoint DraftCanvas::pick(Vec2 raw) {
    updateSnap(raw);
    if (snapHit_) return DraftPoint{snapHit_->point, snapHit_->anchor};
    return DraftPoint{raw, {}};
}

std::string DraftCanvas::viewOf(const DraftPoint& p) const {
    if (p.anchor) return p.anchor->viewId;
    return render_ != nullptr ? drawings::viewAt(*render_, p.paper) : std::string();
}

void DraftCanvas::addEntity(drawings::DraftShape shape, std::optional<drawings::DraftStyle> style) {
    if (doc_ == nullptr || sheet_ >= doc_->sheets.size() || !commit) return;
    drawings::DraftDocument doc = *doc_;
    drawings::DraftEntity e{drawings::nextId(doc, "e"), style.value_or(style_), std::move(shape)};
    const std::string id = e.id;
    doc.sheets[sheet_].entities.push_back(std::move(e));
    commit(std::move(doc), {"Add drawing object", {}});
    selection_ = {id};
    emit selectionChanged();
}

void DraftCanvas::addDimension(DraftDimensionKind kind, std::vector<DraftPoint> points, double offset) {
    drawings::DraftDimension d;
    d.kind = kind;
    d.viewId = points.empty() ? std::string() : viewOf(points.front());
    d.points = std::move(points);
    d.offset = offset;
    drawings::DraftStyle st = style_;
    st.weight = std::min(st.weight, 0.25);
    st.lineType = drawings::DraftLineType::Solid;
    addEntity(std::move(d), st);
}

void DraftCanvas::pickCircleDimension(Vec2 raw, bool diameter) {
    if (render_ == nullptr) return;
    const drawings::SnapCircle* best = nullptr;
    double bestD = tolerance();
    for (const drawings::SnapCircle& c : render_->circles) {
        const double d = std::fabs(geometry::length(raw - c.center) - c.radius);
        if (d <= bestD) {
            bestD = d;
            best = &c;
        }
    }
    if (best == nullptr) {
        emit statusChanged(tr("Click on a circle or an arc."));
        return;
    }
    const double len = geometry::length(raw - best->center);
    const Vec2 dir = len > 1e-9 ? (raw - best->center) * (1.0 / len) : Vec2{1, 0};
    const Vec2 rim = best->center + dir * best->radius;
    DraftPoint c{best->center, best->centerAnchor}, r{rim, {}};
    if (!best->viewId.empty() && !best->partId.empty())
        if (const auto* v = render_->findView(best->viewId)) {
            c.anchor = drawings::anchorAt(*v, best->partId, best->center);
            r.anchor = drawings::anchorAt(*v, best->partId, rim);
        }
    drawings::DraftDimension d;
    d.kind = diameter ? DraftDimensionKind::Diameter : DraftDimensionKind::Radius;
    d.viewId = best->viewId.empty() ? drawings::viewAt(*render_, best->center) : best->viewId;
    d.points = {c, r};
    d.offset = 8;
    drawings::DraftStyle st = style_;
    st.weight = std::min(st.weight, 0.25);
    st.lineType = drawings::DraftLineType::Solid;
    addEntity(std::move(d), st);
}

void DraftCanvas::toolClick(Vec2 raw) {
    using drawings::DraftDimension;
    if (tool_ == Tool::PlaceView) {
        if (placeViewAt) placeViewAt(raw);
        return;
    }
    if (tool_ == Tool::DimRadius || tool_ == Tool::DimDiameter) {
        pickCircleDimension(raw, tool_ == Tool::DimDiameter);
        return;
    }
    if (modifyClick(raw)) {
        update();
        return;
    }
    DraftPoint p = pick(raw);
    if (tool_ == Tool::Rectangle) p.anchor.reset();
    const Vec2 pp = p.paper;
    auto at = [&](std::size_t i) { return drawings::resolvedPoint(points_[i], *render_); };
    switch (tool_) {
    case Tool::Line:
        points_.push_back(p);
        if (points_.size() == 2) {
            addEntity(drawings::DraftLine{points_[0], points_[1]});
            points_ = {p}; // continue from the end point
        }
        break;
    case Tool::Polyline:
    case Tool::Hatch: points_.push_back(p); break;
    case Tool::Rectangle:
        points_.push_back(p);
        if (points_.size() == 2) {
            const Vec2 a = points_[0].paper, b = pp;
            addEntity(drawings::DraftPolyline{{{a, {}}, {{b.x, a.y}, {}}, {b, {}}, {{a.x, b.y}, {}}}, true});
            points_.clear();
        }
        break;
    case Tool::Circle:
        points_.push_back(p);
        if (points_.size() == 2) {
            const double r = geometry::length(pp - at(0));
            if (r > 1e-6) addEntity(drawings::DraftCircle{points_[0], r});
            points_.clear();
        }
        break;
    case Tool::Arc:
        points_.push_back(p);
        if (points_.size() == 3) {
            const Vec2 c = at(0);
            const double r = geometry::length(at(1) - c);
            if (r > 1e-6) {
                const double a0 = std::atan2(at(1).y - c.y, at(1).x - c.x) * 180.0 / core::kPi;
                const double a1 = std::atan2(pp.y - c.y, pp.x - c.x) * 180.0 / core::kPi;
                addEntity(drawings::DraftArc{points_[0], r, std::fmod(a0 + 360.0, 360.0), std::fmod(a1 + 360.0, 360.0)});
            }
            points_.clear();
        }
        break;
    case Tool::Text: {
        const auto text = askText ? askText(tr("Text"), QString()) : std::nullopt;
        if (text && !text->isEmpty()) addEntity(drawings::DraftText{p, text->toStdString(), 3.5, 0});
        break;
    }
    case Tool::Leader:
        points_.push_back(p);
        if (points_.size() == 2) {
            const auto text = askText ? askText(tr("Leader text"), QString()) : std::nullopt;
            if (text && !text->isEmpty()) addEntity(drawings::DraftLeader{points_[0], points_[1], text->toStdString(), 2.5});
            points_.clear();
        }
        break;
    case Tool::DimHorizontal:
    case Tool::DimVertical:
    case Tool::DimAligned: {
        points_.push_back(p);
        if (points_.size() == 3) {
            const auto kind = tool_ == Tool::DimHorizontal ? DraftDimensionKind::Horizontal
                              : tool_ == Tool::DimVertical ? DraftDimensionKind::Vertical
                                                           : DraftDimensionKind::Aligned;
            const Vec2 p1 = at(0), p2 = at(1);
            const double offset = geometry::dot(pp - p1, normalOf(kind, p1, p2));
            addDimension(kind, {points_[0], points_[1]}, offset);
            points_.clear();
        }
        break;
    }
    case Tool::DimChain:
    case Tool::DimBaseline: {
        if (run_) {
            const Vec2 n = normalOf(run_->kind, {}, {});
            const DraftPoint from = tool_ == Tool::DimChain ? run_->last : run_->base;
            if (tool_ == Tool::DimBaseline) run_->line += run_->step;
            const double offset = run_->line - geometry::dot(drawings::resolvedPoint(from, *render_), n);
            addDimension(run_->kind, {from, p}, offset);
            run_->last = p;
            break;
        }
        points_.push_back(p);
        if (points_.size() == 3) {
            const Vec2 p1 = at(0), p2 = at(1);
            const Vec2 d = p2 - p1;
            const auto kind = std::fabs(d.x) >= std::fabs(d.y) ? DraftDimensionKind::Horizontal : DraftDimensionKind::Vertical;
            const Vec2 n = normalOf(kind, p1, p2);
            const double offset = geometry::dot(pp - p1, n);
            addDimension(kind, {points_[0], points_[1]}, offset);
            Run r;
            r.kind = kind;
            r.line = geometry::dot(p1, n) + offset;
            r.step = offset >= 0 ? 7.0 : -7.0;
            r.base = points_[0];
            r.last = points_[1];
            run_ = r;
            points_.clear();
            emit statusChanged(tr("Click the next point; Enter or Esc ends the run."));
        }
        break;
    }
    case Tool::DimAngular:
        points_.push_back(p);
        if (points_.size() == 4) {
            const double radius = geometry::length(pp - at(0));
            addDimension(DraftDimensionKind::Angular, {points_[0], points_[1], points_[2]}, radius > 1 ? radius : 10);
            points_.clear();
        }
        break;
    default: break;
    }
    update();
}

void DraftCanvas::finishTool() {
    if ((tool_ == Tool::Polyline && points_.size() >= 2) || (tool_ == Tool::Hatch && points_.size() >= 3)) {
        if (tool_ == Tool::Polyline) addEntity(drawings::DraftPolyline{points_, false});
        else addEntity(drawings::DraftHatch{points_, 45, 3});
    }
    points_.clear();
    run_.reset();
    base_.reset();
    ordinateOffset_.reset();
    levelPoint_.reset();
    update();
}

void DraftCanvas::cancelTool() {
    if (points_.empty() && !run_ && modifyEntity_.empty() && !base_ && !levelPoint_) {
        selection_.clear();
        selectedView_.clear();
        emit selectionChanged();
    }
    points_.clear();
    run_.reset();
    resetModify();
    message_.clear();
    update();
}

void DraftCanvas::deleteSelection() {
    if (doc_ == nullptr || sheet_ >= doc_->sheets.size() || !commit) return;
    drawings::DraftDocument doc = *doc_;
    auto& sheet = doc.sheets[sheet_];
    if (!selection_.empty()) {
        std::erase_if(sheet.entities, [&](const drawings::DraftEntity& e) {
            return std::find(selection_.begin(), selection_.end(), e.id) != selection_.end();
        });
        selection_.clear();
        commit(std::move(doc), {"Delete drawing objects", {}});
    } else if (!selectedView_.empty()) {
        std::erase_if(sheet.views, [&](const drawings::SheetView& v) { return v.id == selectedView_; });
        selectedView_.clear();
        commit(std::move(doc), {"Delete drawing view", {}});
    }
    emit selectionChanged();
}

void DraftCanvas::copySelection() {
    if (doc_ == nullptr || render_ == nullptr || sheet_ >= doc_->sheets.size() || selection_.empty()) return;
    const std::string text = copyEntities(doc_->sheets[sheet_], *render_, selection_);
    if (!text.empty()) QApplication::clipboard()->setText(QString::fromStdString(text));
}

void DraftCanvas::paste() {
    if (doc_ == nullptr || sheet_ >= doc_->sheets.size() || !commit) return;
    drawings::DraftDocument doc = *doc_;
    auto ids = pasteEntities(doc, sheet_, QApplication::clipboard()->text().toStdString(), {10, -10});
    if (!ids) {
        emit statusChanged(engineText(ids.error().message));
        return;
    }
    commit(std::move(doc), {"Paste drawing objects", {}});
    selection_ = ids.value();
    emit selectionChanged();
}

void DraftCanvas::selectPress(Vec2 p, bool add) {
    dragStart_ = p;
    const std::string hit = drawings::entityAt(*render_, p, tolerance());
    if (!hit.empty()) {
        const bool already = std::find(selection_.begin(), selection_.end(), hit) != selection_.end();
        if (add && !already) selection_.push_back(hit);
        else if (!already) selection_ = {hit};
        selectedView_.clear();
        drag_ = Drag::Entities;
    } else if (const std::string v = drawings::viewAt(*render_, p); !v.empty()) {
        selection_.clear();
        selectedView_ = v;
        drag_ = Drag::View;
    } else {
        if (!add) selection_.clear();
        selectedView_.clear();
        drag_ = Drag::Band;
    }
    emit selectionChanged();
}

void DraftCanvas::selectRelease(Vec2 p) {
    const Vec2 delta = p - dragStart_;
    const bool moved = geometry::length(delta) * scale_ > 3.0;
    const Drag drag = drag_;
    drag_ = Drag::None;
    if (doc_ == nullptr || sheet_ >= doc_->sheets.size()) return;
    if (drag == Drag::Band && moved) {
        selection_ = drawings::entitiesInside(*render_, drawings::Rect2::fromCorners(dragStart_, p));
        emit selectionChanged();
    } else if (drag == Drag::Entities && moved && commit) {
        drawings::DraftDocument doc = *doc_;
        for (auto& e : doc.sheets[sheet_].entities)
            if (std::find(selection_.begin(), selection_.end(), e.id) != selection_.end())
                drawings::translateEntity(e, delta, *render_);
        commit(std::move(doc), {"Move drawing objects", {}});
    } else if (drag == Drag::View && moved && commit) {
        drawings::DraftDocument doc = *doc_;
        if (auto* v = drawings::findView(doc.sheets[sheet_], selectedView_)) {
            v->origin = v->origin + delta;
            commit(std::move(doc), {"Move drawing view", {}});
        }
    }
    update();
}

void DraftCanvas::clickPaper(Vec2 p, std::optional<Vec2> dragTo) {
    if (render_ == nullptr) return;
    if (tool_ == Tool::Select) {
        selectPress(p, false);
        selectRelease(dragTo.value_or(p));
    } else {
        toolClick(p);
    }
}

// --- events -----------------------------------------------------------------------------------

void DraftCanvas::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.fillRect(rect(), palette().color(QPalette::Mid));
    if (render_ == nullptr) {
        painter.drawText(rect(), Qt::AlignCenter, tr("No drawing sheet. Add a sheet to start drawing."));
        return;
    }
    const QRectF paper(toWidget({0, render_->sheet.height}), toWidget({render_->sheet.width, 0}));
    painter.fillRect(paper, Qt::white);
    painter.save();
    painter.translate(paper.topLeft());
    for (const LayerGroup& g : groups_) {
        printing::PaintOptions o;
        o.unitsPerMm = scale_;
        o.color = g.color;
        printing::paintSheet(painter, g.sheet, o);
    }
    painter.restore();
    painter.setRenderHint(QPainter::Antialiasing);
    // Selection.
    QPen sel(QColor(0, 120, 215));
    sel.setStyle(Qt::DashLine);
    painter.setPen(sel);
    painter.setBrush(Qt::NoBrush);
    auto box = [&](const drawings::Rect2& r) {
        if (r.empty()) return;
        painter.drawRect(QRectF(toWidget({r.min.x, r.max.y}), toWidget({r.max.x, r.min.y})).adjusted(-3, -3, 3, 3));
    };
    for (const auto& id : selection_)
        if (const auto* e = render_->findEntity(id)) box(e->bounds);
    if (const auto* v = render_->findView(selectedView_)) box(v->paperBounds);
    // Tool preview.
    QPen preview(QColor(0, 150, 60));
    preview.setWidthF(1.0);
    painter.setPen(preview);
    const Vec2 cur = snapHit_ ? snapHit_->point : cursor_;
    if (!points_.empty()) {
        std::vector<QPointF> pts;
        for (const auto& p : points_) pts.push_back(toWidget(drawings::resolvedPoint(p, *render_)));
        if (tool_ == Tool::Rectangle) {
            painter.drawRect(QRectF(pts.front(), toWidget(cur)));
        } else if (tool_ == Tool::Circle || tool_ == Tool::Arc) {
            const double r = std::hypot(toWidget(cur).x() - pts.front().x(), toWidget(cur).y() - pts.front().y());
            if (tool_ == Tool::Circle || pts.size() == 1) painter.drawEllipse(pts.front(), r, r);
            painter.drawLine(pts.front(), toWidget(cur));
        } else {
            for (std::size_t i = 0; i + 1 < pts.size(); ++i) painter.drawLine(pts[i], pts[i + 1]);
            painter.drawLine(pts.back(), toWidget(cur));
        }
    } else if (run_) {
        painter.drawLine(toWidget(drawings::resolvedPoint(tool_ == Tool::DimChain ? run_->last : run_->base, *render_)),
                         toWidget(cur));
    }
    paintModify(painter);
    painter.setPen(preview);
    if (drag_ == Drag::Band) {
        painter.setPen(sel);
        painter.drawRect(QRectF(toWidget(dragStart_), toWidget(cursor_)));
    } else if ((drag_ == Drag::Entities || drag_ == Drag::View) && !(cursor_ == dragStart_)) {
        painter.setPen(preview);
        painter.drawLine(toWidget(dragStart_), toWidget(cursor_));
    }
    // Snap marker.
    if (snapHit_) {
        const QPointF q = toWidget(snapHit_->point);
        QPen pen(snapHit_->anchor ? QColor(200, 0, 160) : QColor(230, 120, 0));
        pen.setWidthF(1.6);
        painter.setPen(pen);
        painter.drawRect(QRectF(q.x() - 5, q.y() - 5, 10, 10));
        painter.drawText(q + QPointF(8, -8), DrawingStudioText::snapName(snapHit_->kind));
    }
}

void DraftCanvas::mousePressEvent(QMouseEvent* event) {
    setFocus();
    if (render_ == nullptr) return;
    const Vec2 p = toPaper(event->position());
    if (event->button() == Qt::MiddleButton) {
        drag_ = Drag::Pan;
        panStart_ = event->position();
        panOffsetStart_ = offset_;
        return;
    }
    if (event->button() == Qt::RightButton) {
        if (tool_ == Tool::Polyline || tool_ == Tool::Hatch || run_) finishTool();
        else cancelTool();
        return;
    }
    if (event->button() != Qt::LeftButton) return;
    if (tool_ == Tool::Select) selectPress(p, event->modifiers() & Qt::ShiftModifier);
    else toolClick(p);
    update();
}

void DraftCanvas::mouseMoveEvent(QMouseEvent* event) {
    if (drag_ == Drag::Pan) {
        offset_ = panOffsetStart_ + (event->position() - panStart_);
        update();
        return;
    }
    if (render_ == nullptr) return;
    updateSnap(toPaper(event->position()));
    updatePreview();
    const Vec2 p = snapHit_ ? snapHit_->point : cursor_;
    emit statusChanged(QStringLiteral("x %1  y %2 mm   %3")
                           .arg(p.x, 0, 'f', 1)
                           .arg(p.y, 0, 'f', 1)
                           .arg(snapHit_ ? DrawingStudioText::snapName(snapHit_->kind)
                                         : (message_.isEmpty() ? toolHint() : message_)));
    update();
}

void DraftCanvas::mouseReleaseEvent(QMouseEvent* event) {
    if (drag_ == Drag::Pan) {
        drag_ = Drag::None;
        return;
    }
    if (render_ != nullptr && tool_ == Tool::Select && event->button() == Qt::LeftButton && drag_ != Drag::None)
        selectRelease(toPaper(event->position()));
}

void DraftCanvas::mouseDoubleClickEvent(QMouseEvent* event) {
    if (tool_ == Tool::Polyline || tool_ == Tool::Hatch) {
        finishTool();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void DraftCanvas::wheelEvent(QWheelEvent* event) {
    if (render_ == nullptr) return;
    const QPointF at = event->position();
    const Vec2 before = toPaper(at);
    const double factor = std::pow(1.0015, event->angleDelta().y());
    scale_ = std::clamp(scale_ * factor, 0.1, 80.0);
    const QPointF moved = toWidget(before);
    offset_ += at - moved;
    update();
}

bool DraftCanvas::event(QEvent* event) {
    if (event->type() == QEvent::ShortcutOverride) {
        auto* k = static_cast<QKeyEvent*>(event);
        if (k == QKeySequence::Copy || k == QKeySequence::Paste || k == QKeySequence::Delete ||
            k->key() == Qt::Key_Escape || k->key() == Qt::Key_Return || k->key() == Qt::Key_Enter ||
            k->key() == Qt::Key_Backspace) {
            event->accept();
            return true;
        }
        // Tool keys (O, T, E, F, Shift+F, X) and the value box of offset / fillet / chamfer must not
        // trigger the window's single-key shortcuts (T = measure, F = zoom, 1..5 = display modes).
        const bool plain = !(k->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier));
        const int key = k->key();
        if (plain && (key == Qt::Key_O || key == Qt::Key_T || key == Qt::Key_E || key == Qt::Key_F || key == Qt::Key_X)) {
            event->accept();
            return true;
        }
        if (plain && hasValueBox() &&
            ((key >= Qt::Key_0 && key <= Qt::Key_9) || key == Qt::Key_Period || key == Qt::Key_Comma ||
             key == Qt::Key_Minus || key == Qt::Key_Plus || key == Qt::Key_Asterisk || key == Qt::Key_Semicolon ||
             key == Qt::Key_Space)) {
            event->accept();
            return true;
        }
    }
    // Tab / Shift+Tab switch the value-box fields instead of moving the focus.
    if (event->type() == QEvent::KeyPress && hasValueBox()) {
        auto* k = static_cast<QKeyEvent*>(event);
        if (k->key() == Qt::Key_Tab || k->key() == Qt::Key_Backtab) {
            keyPressEvent(k);
            return true;
        }
    }
    return QWidget::event(event);
}

void DraftCanvas::keyPressEvent(QKeyEvent* event) {
    if (modifyKey(event)) {
        event->accept();
        return;
    }
    if (event == QKeySequence::Copy) copySelection();
    else if (event == QKeySequence::Paste) paste();
    else if (event == QKeySequence::Delete || event->key() == Qt::Key_Backspace) deleteSelection();
    else if (event->key() == Qt::Key_Escape) cancelTool();
    else if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) finishTool();
    else QWidget::keyPressEvent(event);
}

void DraftCanvas::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (!fitted_) zoomToFit();
}

QString DraftCanvas::toolHint() const {
    switch (tool_) {
    case Tool::Select: return tr("Click to select, drag to move objects or views, drag on empty paper to select.");
    case Tool::Line: return tr("Line: click the start and end points (continues; Esc stops).");
    case Tool::Polyline: return tr("Polyline: click points; double click, Enter or right click finishes.");
    case Tool::Rectangle: return tr("Rectangle: click two opposite corners.");
    case Tool::Circle: return tr("Circle: click the centre, then a point on the circle.");
    case Tool::Arc: return tr("Arc: click the centre, the start point and the end point (counter-clockwise).");
    case Tool::Text: return tr("Text: click where the text starts.");
    case Tool::Leader: return tr("Leader: click the arrow point, then the text position.");
    case Tool::Hatch: return tr("Hatch: click the corners of the area; double click, Enter or right click finishes.");
    case Tool::DimHorizontal:
    case Tool::DimVertical:
    case Tool::DimAligned: return tr("Dimension: click two points, then the position of the dimension line.");
    case Tool::DimChain: return tr("Chain dimension: two points and the line position, then each next point.");
    case Tool::DimBaseline: return tr("Baseline dimension: two points and the line position, then each next point.");
    case Tool::DimRadius:
    case Tool::DimDiameter: return tr("Click on a circle or an arc.");
    case Tool::DimAngular: return tr("Angle: click the vertex, a point on each leg, then the arc position.");
    case Tool::PlaceView: return tr("Click on the sheet where the centre of the view goes.");
    case Tool::Offset:
        return modifyEntity_.empty()
                   ? tr("Offset %1 mm: click the object to copy (line, polyline, circle, arc); type a distance and Enter "
                        "to change it.")
                         .arg(QString::fromStdString(core::formatLength(offsetDistance_)))
                   : tr("Offset %1 mm: click the side of the copy; Esc picks another object.")
                         .arg(QString::fromStdString(core::formatLength(offsetDistance_)));
    case Tool::Trim: return tr("Trim: click each piece to remove (cut at the nearest crossings); Esc stops.");
    case Tool::Extend: return tr("Extend: click near each end to extend to the next object; Esc stops.");
    case Tool::Fillet:
        return modifyEntity_.empty()
                   ? tr("Fillet R %1 mm: click the first line on the part to keep; type a radius and Enter to change it.")
                         .arg(QString::fromStdString(core::formatLength(filletRadius_)))
                   : tr("Fillet R %1 mm: click the second line on the part to keep.")
                         .arg(QString::fromStdString(core::formatLength(filletRadius_)));
    case Tool::Chamfer:
        return modifyEntity_.empty()
                   ? tr("Chamfer %1 x %2 mm: click the first line on the part to keep; type the distances (e.g. 5x10) "
                        "and Enter to change them.")
                         .arg(QString::fromStdString(core::formatLength(chamferA_)),
                              QString::fromStdString(core::formatLength(chamferB_)))
                   : tr("Chamfer %1 x %2 mm: click the second line on the part to keep.")
                         .arg(QString::fromStdString(core::formatLength(chamferA_)),
                              QString::fromStdString(core::formatLength(chamferB_)));
    case Tool::DimOrdinateX:
    case Tool::DimOrdinateY:
        return base_ ? tr("Ordinate: click each point to dimension from the base; Enter or Esc ends.")
                     : tr("Ordinate: click the base point (0).");
    case Tool::Level:
        return !base_        ? tr("Level mark: click the base point (zero level).")
               : !levelPoint_ ? tr("Level mark: click the point to mark; Enter or Esc ends.")
                              : tr("Level mark: click where the mark goes (the shelf points away from the point).");
    }
    return {};
}

} // namespace fos::app::gui
