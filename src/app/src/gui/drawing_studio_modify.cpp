// SPDX-License-Identifier: AGPL-3.0-only
// Drawing Studio canvas: modify tools (offset, trim, extend, fillet, chamfer, explode) and the
// ESKD ordinate dimensions and level marks. The geometry is done by fos/drawings
// (drafting_modify.hpp, drafting_render.hpp); every finished operation is ONE commit.
#include "drawing_studio_canvas.hpp"
#include "value_box.hpp"

#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace fos::app::gui {
namespace {
using drawings::DraftDimensionKind;
using drawings::DraftDocument;
using drawings::DraftPoint;
using geometry::Vec2;
using Tool = DraftCanvas::Tool;

/// Paper distance of the common leader line of an ordinate run from its base point.
constexpr double kOrdinateGap = 10.0;

bool modifiable(const drawings::DraftShape& s) {
    return std::holds_alternative<drawings::DraftLine>(s) || std::holds_alternative<drawings::DraftPolyline>(s) ||
           std::holds_alternative<drawings::DraftCircle>(s) || std::holds_alternative<drawings::DraftArc>(s);
}

/// Caption of the value box of a tool.
QString captionOf(Tool t) {
    switch (t) {
    case Tool::Offset: return DraftCanvas::tr("Offset");
    case Tool::Fillet: return DraftCanvas::tr("Fillet");
    case Tool::Chamfer: return DraftCanvas::tr("Chamfer");
    default: return {};
    }
}
} // namespace

bool DraftCanvas::isModifyTool() const noexcept {
    return tool_ == Tool::Offset || tool_ == Tool::Trim || tool_ == Tool::Extend || tool_ == Tool::Fillet ||
           tool_ == Tool::Chamfer;
}

bool DraftCanvas::isOwnTool() const noexcept {
    return isModifyTool() || tool_ == Tool::DimOrdinateX || tool_ == Tool::DimOrdinateY || tool_ == Tool::Level;
}

bool DraftCanvas::hasValueBox() const noexcept {
    return tool_ == Tool::Offset || tool_ == Tool::Fillet || tool_ == Tool::Chamfer;
}

void DraftCanvas::report(const QString& message) {
    message_ = message;
    emit statusChanged(message);
}

void DraftCanvas::defineValues() {
    switch (tool_) {
    case Tool::Offset: values_.define({{tr("Distance"), ValueKind::Length, offsetDistance_, {}}}); break;
    case Tool::Fillet: values_.define({{tr("Radius"), ValueKind::Length, filletRadius_, {}}}); break;
    case Tool::Chamfer:
        values_.define({{tr("A"), ValueKind::Length, chamferA_, {}}, {tr("B"), ValueKind::Length, chamferB_, {}}});
        break;
    default: values_.define({}); break;
    }
}

bool DraftCanvas::applyTypedValues() {
    if (!values_.anyTyped()) return true;
    const auto v = values_.values();
    if (!v) {
        report(QString::fromStdString(v.error().message));
        return false;
    }
    const std::vector<double>& x = v.value();
    if (tool_ == Tool::Offset) {
        if (!(x[0] > 0)) {
            report(tr("The offset distance must be greater than 0 mm."));
            return false;
        }
        offsetDistance_ = x[0];
    } else if (tool_ == Tool::Fillet) {
        if (!(x[0] >= 0)) {
            report(tr("The fillet radius must not be negative."));
            return false;
        }
        filletRadius_ = x[0];
    } else if (tool_ == Tool::Chamfer) {
        if (!(x[0] > 0 && x[1] > 0)) {
            report(tr("Both chamfer distances must be greater than 0 mm."));
            return false;
        }
        chamferA_ = x[0];
        chamferB_ = x[1];
    }
    defineValues();
    message_.clear();
    emit statusChanged(toolHint());
    return true;
}

void DraftCanvas::resetModify() {
    modifyEntity_.clear();
    hoverEntity_.clear();
    preview_.clear();
    base_.reset();
    ordinateOffset_.reset();
    levelPoint_.reset();
    values_.clearTyped();
}

std::string DraftCanvas::pickEntity(Vec2 raw, bool linesOnly, bool modifiableOnly) const {
    if (render_ == nullptr || doc_ == nullptr || sheet_ >= doc_->sheets.size()) return {};
    const std::string id = drawings::entityAt(*render_, raw, tolerance());
    if (id.empty()) return {};
    const drawings::DraftEntity* e = drawings::findEntity(doc_->sheets[sheet_], id);
    if (e == nullptr) return {};
    if (linesOnly && !std::holds_alternative<drawings::DraftLine>(e->shape)) return {};
    if (modifiableOnly && !modifiable(e->shape)) return {};
    return id;
}

void DraftCanvas::finishModify(DraftDocument doc, const drawings::ModifyResult& result, const char* label) {
    if (!commit) return;
    commit(std::move(doc), {label, {}});
    selection_.clear();
    for (const auto* list : {&result.changed, &result.added})
        for (const std::string& id : *list)
            if (render_ != nullptr && render_->findEntity(id) != nullptr) selection_.push_back(id);
    selectedView_.clear();
    preview_.clear();
    message_.clear();
    emit selectionChanged();
    emit statusChanged(toolHint());
}

drawings::DraftDimension DraftCanvas::ordinateAt(const DraftPoint& p) const {
    drawings::DraftDimension d;
    d.kind = tool_ == Tool::DimOrdinateY ? DraftDimensionKind::OrdinateY : DraftDimensionKind::OrdinateX;
    d.points = {*base_, p};
    d.offset = ordinateOffset_.value_or(-kOrdinateGap);
    d.viewId = viewOf(*base_);
    return d;
}

void DraftCanvas::addShapes(std::vector<drawings::DraftShape> shapes, const char* label) {
    if (doc_ == nullptr || sheet_ >= doc_->sheets.size() || !commit || shapes.empty()) return;
    DraftDocument doc = *doc_;
    drawings::DraftStyle st = style_;
    st.weight = std::min(st.weight, 0.25);
    st.lineType = drawings::DraftLineType::Solid;
    std::vector<std::string> ids;
    for (auto& s : shapes) {
        drawings::DraftEntity e{drawings::nextId(doc, "e"), st, std::move(s)};
        ids.push_back(e.id);
        doc.sheets[sheet_].entities.push_back(std::move(e));
    }
    commit(std::move(doc), {label, {}});
    selection_ = std::move(ids);
    selectedView_.clear();
    message_.clear();
    emit selectionChanged();
}

bool DraftCanvas::modifyClick(Vec2 raw) {
    if (!isOwnTool()) return false;
    if (render_ == nullptr || doc_ == nullptr || sheet_ >= doc_->sheets.size()) return true;
    switch (tool_) {
    case Tool::Offset: {
        if (modifyEntity_.empty()) {
            const std::string id = pickEntity(raw, false, true);
            if (id.empty()) {
                report(tr("Offset: click a line, polyline, circle or arc."));
                return true;
            }
            modifyEntity_ = id;
            selection_ = {id};
            selectedView_.clear();
            emit selectionChanged();
            message_.clear();
            emit statusChanged(toolHint());
            return true;
        }
        if (!applyTypedValues()) return true;
        DraftDocument doc = *doc_;
        const auto r = drawings::offsetEntity(doc, sheet_, *render_, modifyEntity_, offsetDistance_, raw);
        if (!r) {
            report(QString::fromStdString(r.error().message));
            return true;
        }
        modifyEntity_.clear();
        finishModify(std::move(doc), r.value(), "Offset drawing object");
        return true;
    }
    case Tool::Trim:
    case Tool::Extend: {
        const std::string id = pickEntity(raw, false, true);
        if (id.empty()) {
            report(tool_ == Tool::Trim ? tr("Trim: click the piece to remove.") : tr("Extend: click near the end to extend."));
            return true;
        }
        DraftDocument doc = *doc_;
        const auto r = tool_ == Tool::Trim ? drawings::trimEntity(doc, sheet_, *render_, id, raw)
                                           : drawings::extendEntity(doc, sheet_, *render_, id, raw);
        if (!r) {
            report(QString::fromStdString(r.error().message));
            return true;
        }
        finishModify(std::move(doc), r.value(), tool_ == Tool::Trim ? "Trim drawing object" : "Extend drawing object");
        return true;
    }
    case Tool::Fillet:
    case Tool::Chamfer: {
        const std::string id = pickEntity(raw, true, true);
        if (id.empty()) {
            report(tr("Click a line (fillet and chamfer join two lines)."));
            return true;
        }
        if (modifyEntity_.empty()) {
            modifyEntity_ = id;
            modifyPick_ = raw;
            selection_ = {id};
            selectedView_.clear();
            emit selectionChanged();
            message_.clear();
            emit statusChanged(toolHint());
            return true;
        }
        if (!applyTypedValues()) return true;
        DraftDocument doc = *doc_;
        const std::string first = modifyEntity_;
        modifyEntity_.clear();
        const auto r = tool_ == Tool::Fillet
                           ? drawings::filletLines(doc, sheet_, *render_, first, modifyPick_, id, raw, filletRadius_)
                           : drawings::chamferLines(doc, sheet_, *render_, first, modifyPick_, id, raw, chamferA_, chamferB_);
        if (!r) {
            report(QString::fromStdString(r.error().message));
            return true;
        }
        finishModify(std::move(doc), r.value(), tool_ == Tool::Fillet ? "Fillet drawing lines" : "Chamfer drawing lines");
        return true;
    }
    case Tool::DimOrdinateX:
    case Tool::DimOrdinateY: {
        const DraftPoint p = pick(raw);
        if (!base_) {
            base_ = p;
            ordinateOffset_.reset();
            message_.clear();
            emit statusChanged(toolHint());
            return true;
        }
        std::vector<drawings::DraftShape> shapes;
        if (!ordinateOffset_) {
            // The leaders end on a line kOrdinateGap beyond the base, on the side away from the
            // first point; the base itself gets its "0" with the first ordinate.
            const Vec2 b = drawings::resolvedPoint(*base_, *render_), q = drawings::resolvedPoint(p, *render_);
            const double across = tool_ == Tool::DimOrdinateX ? q.y - b.y : q.x - b.x;
            ordinateOffset_ = across >= 0 ? -kOrdinateGap : kOrdinateGap;
            if (geometry::length(q - b) > 1e-6) shapes.push_back(ordinateAt(*base_));
        }
        shapes.push_back(ordinateAt(p));
        addShapes(std::move(shapes), "Add ordinate dimensions");
        emit statusChanged(toolHint());
        return true;
    }
    case Tool::Level: {
        const DraftPoint p = pick(raw);
        if (!base_) {
            base_ = p;
        } else if (!levelPoint_) {
            levelPoint_ = p;
        } else {
            drawings::DraftDimension d;
            d.kind = DraftDimensionKind::Level;
            d.points = {*base_, *levelPoint_};
            d.offset = p.paper.x - drawings::resolvedPoint(*levelPoint_, *render_).x;
            d.viewId = viewOf(*base_);
            d.levelUnit = levelUnit_;
            levelPoint_.reset();
            addShapes({std::move(d)}, "Add level mark");
        }
        message_.clear();
        emit statusChanged(toolHint());
        return true;
    }
    default: return false;
    }
}

void DraftCanvas::explodeSelection() {
    if (doc_ == nullptr || render_ == nullptr || sheet_ >= doc_->sheets.size() || !commit) return;
    DraftDocument doc = *doc_;
    std::vector<std::string> added;
    for (const std::string& id : selection_) {
        const drawings::DraftEntity* e = drawings::findEntity(doc.sheets[sheet_], id);
        if (e == nullptr || !std::holds_alternative<drawings::DraftPolyline>(e->shape)) continue;
        const auto r = drawings::explodeEntity(doc, sheet_, *render_, id);
        if (!r) {
            report(QString::fromStdString(r.error().message));
            return;
        }
        added.insert(added.end(), r.value().added.begin(), r.value().added.end());
    }
    if (added.empty()) {
        report(tr("Select one or more polylines (or rectangles) to explode them into lines."));
        return;
    }
    commit(std::move(doc), {"Explode drawing objects", {}});
    selection_ = std::move(added);
    selectedView_.clear();
    emit selectionChanged();
    report(tr("Exploded into %n lines.", "", static_cast<int>(selection_.size())));
}

void DraftCanvas::setLevelUnit(drawings::DraftLevelUnit unit) {
    levelUnit_ = unit;
    if (doc_ == nullptr || sheet_ >= doc_->sheets.size() || !commit) return;
    DraftDocument doc = *doc_;
    bool changed = false;
    for (auto& e : doc.sheets[sheet_].entities)
        if (std::find(selection_.begin(), selection_.end(), e.id) != selection_.end())
            if (auto* d = std::get_if<drawings::DraftDimension>(&e.shape);
                d != nullptr && d->kind == DraftDimensionKind::Level && d->levelUnit != unit) {
                d->levelUnit = unit;
                changed = true;
            }
    if (changed) commit(std::move(doc), {"Change level marks", {}});
}

bool DraftCanvas::modifyKey(QKeyEvent* event) {
    const int key = event->key();
    const bool plain = !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier));
    if (isOwnTool()) {
        if (key == Qt::Key_Escape) {
            if (values_.anyTyped()) {
                values_.clearTyped();
            } else if (!modifyEntity_.empty() || base_ || levelPoint_) {
                modifyEntity_.clear();
                base_.reset();
                ordinateOffset_.reset();
                levelPoint_.reset();
                preview_.clear();
                message_.clear();
                emit statusChanged(toolHint());
            } else {
                setTool(Tool::Select);
            }
            update();
            return true;
        }
        if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            if (hasValueBox() && values_.anyTyped()) {
                applyTypedValues();
            } else if (base_ || levelPoint_) {
                base_.reset();
                ordinateOffset_.reset();
                levelPoint_.reset();
                emit statusChanged(toolHint());
            }
            update();
            return true;
        }
    }
    if (hasValueBox()) {
        bool used = false;
        if (key == Qt::Key_Tab) used = values_.next();
        else if (key == Qt::Key_Backtab) used = values_.previous();
        else if (key == Qt::Key_Backspace) used = values_.backspace();
        else if (plain && event->text().size() == 1) used = values_.feed(event->text().front(), tool_ == Tool::Chamfer);
        if (used) {
            message_.clear();
            emit statusChanged(valueBoxSummary(captionOf(tool_), values_));
            updatePreview();
            update();
            return true;
        }
    }
    if (!plain) return false;
    switch (key) {
    case Qt::Key_O: setTool(Tool::Offset); return true;
    case Qt::Key_T: setTool(Tool::Trim); return true;
    case Qt::Key_E: setTool(Tool::Extend); return true;
    case Qt::Key_F: setTool(event->modifiers() & Qt::ShiftModifier ? Tool::Chamfer : Tool::Fillet); return true;
    case Qt::Key_X: explodeSelection(); return true;
    default: return false;
    }
}

void DraftCanvas::updatePreview() {
    preview_.clear();
    hoverEntity_.clear();
    if (render_ == nullptr || doc_ == nullptr || sheet_ >= doc_->sheets.size() || !isModifyTool()) return;
    const bool lines = tool_ == Tool::Fillet || tool_ == Tool::Chamfer;
    if (!(tool_ == Tool::Offset && !modifyEntity_.empty())) hoverEntity_ = pickEntity(cursor_, lines, true);
    // The typed value (when it parses) is previewed before Enter.
    std::vector<double> v;
    if (auto typed = values_.values()) v = typed.value();
    DraftDocument doc = *doc_;
    core::Result<drawings::ModifyResult> r = core::makeError(core::ErrorCode::InvalidArgument, "");
    if (tool_ == Tool::Offset && !modifyEntity_.empty()) {
        const double d = !v.empty() && v[0] > 0 ? v[0] : offsetDistance_;
        r = drawings::offsetEntity(doc, sheet_, *render_, modifyEntity_, d, cursor_);
    } else if (lines && !modifyEntity_.empty() && !hoverEntity_.empty() && hoverEntity_ != modifyEntity_) {
        if (tool_ == Tool::Fillet)
            r = drawings::filletLines(doc, sheet_, *render_, modifyEntity_, modifyPick_, hoverEntity_, cursor_,
                                      !v.empty() && v[0] >= 0 ? v[0] : filletRadius_);
        else
            r = drawings::chamferLines(doc, sheet_, *render_, modifyEntity_, modifyPick_, hoverEntity_, cursor_,
                                       v.size() == 2 && v[0] > 0 ? v[0] : chamferA_,
                                       v.size() == 2 && v[1] > 0 ? v[1] : chamferB_);
    } else {
        return;
    }
    if (!r) return;
    for (const auto* list : {&r.value().changed, &r.value().added})
        for (const std::string& id : *list)
            if (const auto* e = drawings::findEntity(doc.sheets[sheet_], id)) preview_.push_back(*e);
}

void DraftCanvas::paintModify(QPainter& painter) {
    if (render_ == nullptr || !isOwnTool()) return;
    // Hovered entity (what a click picks) and the first pick.
    QPen hover(QColor(230, 120, 0));
    hover.setStyle(Qt::DotLine);
    painter.setPen(hover);
    painter.setBrush(Qt::NoBrush);
    for (const std::string* id : {&hoverEntity_, &modifyEntity_})
        if (const auto* st = id->empty() ? nullptr : render_->findEntity(*id); st != nullptr && !st->bounds.empty())
            painter.drawRect(QRectF(toWidget({st->bounds.min.x, st->bounds.max.y}), toWidget({st->bounds.max.x, st->bounds.min.y}))
                                 .adjusted(-4, -4, 4, 4));
    // Result preview (offset copy, fillet / chamfer).
    QPen preview(QColor(0, 150, 60));
    preview.setWidthF(1.6);
    painter.setPen(preview);
    auto P = [&](const DraftPoint& p) { return toWidget(drawings::resolvedPoint(p, *render_)); };
    for (const drawings::DraftEntity& e : preview_) {
        if (const auto* l = std::get_if<drawings::DraftLine>(&e.shape)) {
            painter.drawLine(P(l->a), P(l->b));
        } else if (const auto* pl = std::get_if<drawings::DraftPolyline>(&e.shape)) {
            const std::size_t n = pl->points.size();
            for (std::size_t i = 0; i + 1 < n || (pl->closed && n > 2 && i < n); ++i)
                painter.drawLine(P(pl->points[i]), P(pl->points[(i + 1) % n]));
        } else if (const auto* c = std::get_if<drawings::DraftCircle>(&e.shape)) {
            painter.drawEllipse(P(c->center), c->radius * scale_, c->radius * scale_);
        } else if (const auto* a = std::get_if<drawings::DraftArc>(&e.shape)) {
            const QPointF ctr = P(a->center);
            const double r = a->radius * scale_;
            const double sweep = std::fmod(a->endDeg - a->startDeg + 720.0, 360.0);
            QPainterPath path;
            const QRectF box(ctr.x() - r, ctr.y() - r, 2 * r, 2 * r);
            path.arcMoveTo(box, a->startDeg);
            path.arcTo(box, a->startDeg, sweep > 1e-9 ? sweep : 360.0);
            painter.drawPath(path);
        }
    }
    // Ordinate / level runs: the base and the leader the next click makes.
    if (base_) {
        const QPointF b = P(*base_);
        painter.drawEllipse(b, 4, 4);
        painter.drawLine(b - QPointF(7, 0), b + QPointF(7, 0));
        painter.drawLine(b - QPointF(0, 7), b + QPointF(0, 7));
        const Vec2 cur = snapHit_ ? snapHit_->point : cursor_;
        const Vec2 bp = drawings::resolvedPoint(*base_, *render_);
        if (tool_ == Tool::DimOrdinateX || tool_ == Tool::DimOrdinateY) {
            const bool x = tool_ == Tool::DimOrdinateX;
            const double across = x ? cur.y - bp.y : cur.x - bp.x;
            const double off = ordinateOffset_.value_or(across >= 0 ? -kOrdinateGap : kOrdinateGap);
            const Vec2 end = x ? Vec2{cur.x, bp.y + off} : Vec2{bp.x + off, cur.y};
            painter.drawLine(toWidget(cur), toWidget(end));
        } else if (tool_ == Tool::Level && levelPoint_) {
            const Vec2 q = drawings::resolvedPoint(*levelPoint_, *render_);
            const QPointF tip = toWidget({cur.x, q.y});
            painter.drawLine(toWidget(q), tip);
            painter.drawPolygon(QPolygonF({tip, tip + QPointF(-6, -6), tip + QPointF(6, -6)}));
        }
    }
    if (hasValueBox())
        paintValueBox(painter, palette(), QRectF(rect()), toWidget(cursor_), captionOf(tool_), values_);
}

} // namespace fos::app::gui
