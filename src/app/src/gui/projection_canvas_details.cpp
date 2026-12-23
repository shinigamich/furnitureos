// SPDX-License-Identifier: AGPL-3.0-only
// Projection view: painting of machining and openings, of the selected feature with its distances
// to the panel edges, and of the Shape, Machining and Measure tools (logic:
// projection_canvas_features.cpp).
#include "projection_canvas.hpp"

#include "fos/app/session.hpp"
#include "fos/core/units.hpp"
#include "theme_manager.hpp"

#include <QFontMetricsF>
#include <QPainter>
#include <QPolygonF>

#include <algorithm>
#include <cmath>
#include <utility>

namespace fos::app::gui {
namespace {

using geometry::Vec2;

constexpr double kMinPixels = 2.0;    ///< Smaller machining is skipped.
constexpr double kMarkPixels = 9.0;   ///< Smaller holes have no centre mark and no dashes.
constexpr double kDashPixels = 8.0;   ///< Shorter outlines are drawn solid (dashes would dissolve).

const QColor kMeasureColour(0xD0, 0x5A, 0x00);

QString mm(double v) { return QString::fromStdString(core::formatLength(v)); }

QRectF pixels(const ProjectionCanvas& c, const geometry::Rect2& r) {
    return QRectF(c.toScreen(r.min), c.toScreen(r.max)).normalized();
}

QPolygonF pixels(const ProjectionCanvas& c, const std::vector<Vec2>& polygon) {
    QPolygonF out;
    for (const Vec2& v : polygon) out << c.toScreen(v);
    return out;
}

/// A text label with a frame in `ink` on the canvas background.
void label(QPainter& p, const QRectF& box, const QString& text, const QColor& ink, bool frame) {
    QColor bg = ThemeManager::instance().colors().base;
    bg.setAlpha(240);
    p.setBrush(bg);
    p.setPen(frame ? QPen(ink, 1) : QPen(Qt::NoPen));
    p.drawRoundedRect(box, 3, 3);
    p.setPen(ink);
    p.drawText(box, Qt::AlignCenter, text);
}

} // namespace

void ProjectionCanvas::paintFeature(QPainter& p, const ProjectedMachining& m, const QPen& pen, const QBrush& brush,
                                    bool marks) const {
    p.setPen(pen);
    p.setBrush(brush);
    if (m.side) {
        p.drawRect(pixels(*this, m.rect));
        return;
    }
    if (m.kind != MachiningKind::Hole) {
        p.drawPolygon(pixels(*this, m.polygon));
        return;
    }
    const QPointF c = toScreen(m.centre);
    const double r = m.diameter / 2 * pixelsPerMm();
    p.drawEllipse(c, r, r);
    if (!marks || 2 * r < kMarkPixels) return;
    const double k = r + 3;
    p.setPen(QPen(pen.color(), 0.8));
    p.drawLine(c - QPointF(k, 0), c + QPointF(k, 0));
    p.drawLine(c - QPointF(0, k), c + QPointF(0, k));
}

void ProjectionCanvas::paintPartDetails(QPainter& p, const ProjectedPart& part) const {
    if (machining().empty()) return;
    const auto it = machiningOfPart_.find(part.partId);
    if (it == machiningOfPart_.end()) return;
    const QRectF view(rect());
    if (!pixels(*this, part.rect).adjusted(-2, -2, 2, 2).intersects(view)) return;
    const ThemeColors& t = ThemeManager::instance().colors();
    const double s = pixelsPerMm();
    const QColor ink = mixColors(t.text, t.base, 0.1), soft = mixColors(t.text, t.base, 0.35);
    QColor shade = t.text;
    shade.setAlpha(45);
    for (const ProjectedMachining& m : machining_[it->second].features) {
        const double w = m.rect.width() * s, h = m.rect.height() * s;
        if (m.kind == MachiningKind::Groove && std::min(w, h) < kMinPixels) {
            // A groove thinner than two pixels is a line, until it would be lost in the outlines.
            if (std::min(w, h) < 0.6 || std::max(w, h) < 4 * kDashPixels) continue;
            p.setPen(QPen(soft, 1, m.hidden || m.side ? Qt::DashLine : Qt::SolidLine));
            if (m.side) p.drawLine(toScreen(m.rect.min), toScreen({m.rect.width() > m.rect.height() ? m.rect.max.x : m.rect.min.x,
                                                                   m.rect.width() > m.rect.height() ? m.rect.min.y : m.rect.max.y}));
            else p.drawLine(toScreen(m.lineStart), toScreen(m.lineEnd));
            continue;
        }
        if (std::min(w, h) < kMinPixels) continue;
        if (!pixels(*this, m.rect).intersects(view)) continue;
        QPen pen(m.side || m.hidden ? soft : ink, 1);
        if ((m.side || m.hidden) && std::max(w, h) >= kDashPixels) {
            pen.setStyle(Qt::CustomDashLine);
            pen.setDashPattern({3, 2});
        }
        const QBrush brush = m.side || m.hidden ? QBrush(Qt::NoBrush) : m.through ? QBrush(t.base) : QBrush(shade);
        paintFeature(p, m, pen, brush, true);
    }
}

void ProjectionCanvas::paintEdgeDistances(QPainter& p, Vec2 at, const geometry::Rect2& r,
                                          const std::vector<ViewSide>& sides,
                                          const std::function<std::function<void(double)>(ViewSide)>& apply) {
    const ThemeColors& t = ThemeManager::instance().colors();
    const QColor ink = apply ? t.highlight : mixColors(t.text, t.base, 0.2);
    const QFontMetricsF fm(font());
    struct Label {
        QRectF box;
        QString text;
    };
    std::vector<Label> labels;
    for (const ViewSide side : sides) {
        ProjectionDimension d;
        const bool horizontal = isVertical(side); // measured along u to a vertical edge
        const double edge = side == ViewSide::Left     ? r.min.x
                            : side == ViewSide::Right  ? r.max.x
                            : side == ViewSide::Bottom ? r.min.y
                                                       : r.max.y;
        d.value = outwardSign(side) * (edge - (horizontal ? at.x : at.y));
        if (d.value < -1e-6) continue; // outside the panel on this side
        d.caption = tr("Distance to edge");
        d.from = toScreen(at);
        d.to = toScreen(horizontal ? Vec2{edge, at.y} : Vec2{at.x, edge});
        d.editable = static_cast<bool>(apply);
        if (apply) d.apply = apply(side);
        const QPointF dir = horizontal ? QPointF(outwardSign(side), 0) : QPointF(0, -outwardSign(side));
        const double length = std::hypot((d.to - d.from).x(), (d.to - d.from).y());
        p.setPen(QPen(ink, 1));
        p.drawLine(d.from, d.to);
        const QPointF n(dir.y() * 4, dir.x() * 4);
        p.drawLine(d.to - n, d.to + n);
        const QString text = mm(d.value);
        QRectF box(0, 0, fm.horizontalAdvance(text) + 8, fm.height() + 2);
        const double extent = horizontal ? box.width() : box.height();
        // On the line when it fits there, else just outside the panel edge.
        box.moveCenter(length >= extent + 16 ? (d.from + d.to) / 2 : d.to + dir * (extent / 2 + 6));
        const auto taken = [&](const QRectF& b) {
            return std::any_of(dims_.begin(), dims_.end(), [&b](const auto& o) { return o.label.intersects(b); });
        };
        for (int k = 0; k < 8 && taken(box); ++k) box.translate(dir * (extent / 2 + 2));
        d.label = box;
        labels.push_back({box, text});
        dims_.push_back(std::move(d));
    }
    for (const Label& l : labels) label(p, l.box, l.text, ink, apply != nullptr);
}

void ProjectionCanvas::paintFeatureSelection(QPainter& p) {
    const ThemeColors& t = ThemeManager::instance().colors();
    QColor fill = t.highlight;
    fill.setAlpha(70);
    const auto outline = [&](const ProjectionFeatureKey& key, double width) {
        if (const ProjectedOpening* o = key.cutout >= 0 ? findOpening(key) : nullptr) {
            p.setPen(QPen(t.highlight, width));
            p.setBrush(fill);
            p.drawPolygon(pixels(*this, o->polygon.vertices));
        } else if (const auto m = findMachining(key)) {
            paintFeature(p, *m, QPen(t.highlight, width), fill, false);
        }
    };
    if (featureHover_ && drag_ == Drag::None && !entryOpen_) outline(*featureHover_, 1.5);
    if (dragOpening_ || selectedOpening()) return paintOpeningSelection(p);
    const auto selected = selectedMachining();
    std::optional<ProjectedMachining> shown = dragFeature_ ? dragFeature_ : selected;
    if (const auto& key = controller_.selectedFeature(); key && !dragFeature_) outline(*key, 2.0);
    if (!shown) return;
    const auto* r = controller_.session().resolved();
    const ProjectedPart* part = projection().findPart(shown->partId);
    if (!r || !part) return;

    Vec2 at = shown->centre;
    if (dragFeature_) { // the ghost at the new place
        at = at + featureDelta_;
        for (Vec2& v : shown->polygon) v = v + featureDelta_;
        shown->rect = {shown->rect.min + featureDelta_, shown->rect.max + featureDelta_};
        shown->centre = at;
        paintFeature(p, *shown, QPen(t.highlight, 1.5, Qt::DashLine), fill, true);
    }
    // While a machining tool is active the panel under the cursor shows the distances instead.
    if (tool() != ProjectionTool::Select) return;
    const auto offsets = machiningOffsets(controller_.session().project(), *r, view_, dragFeature_ ? *dragFeature_ : *shown);
    if (!offsets) return;
    std::vector<ViewSide> sides;
    for (const ViewSide side : kViewSides)
        if (offsets.value().at(side)) sides.push_back(side);
    const bool editable = !dragFeature_ && (shown->editable() || part->cabinetPart);
    if (!editable) {
        paintEdgeDistances(p, at, part->rect, sides, {});
        return;
    }
    paintEdgeDistances(p, at, part->rect, sides, [this, feature = *shown](ViewSide side) {
        return [this, feature, side](double value) {
            controller_.editFeature(tr("Move machining"), view_, feature,
                                    [view = view_, side, value](const project::Project& prj, const project::Resolved& res,
                                                                const ProjectedMachining& f) {
                                        return setMachiningDistanceCommand(prj, res, view, f, side, value);
                                    });
        };
    });
}

void ProjectionCanvas::paintOpeningSelection(QPainter& p) {
    const ThemeColors& t = ThemeManager::instance().colors();
    QColor fill = t.highlight;
    fill.setAlpha(70);
    const ProjectedOpening shown = dragOpening_ ? *dragOpening_ : *selectedOpening();
    const Vec2 d = dragOpening_ ? featureDelta_ : Vec2{0, 0};
    std::vector<Vec2> outline = shown.polygon.vertices;
    for (Vec2& v : outline) v = v + d;
    p.setPen(QPen(t.highlight, dragOpening_ ? 1.5 : 2.0, dragOpening_ ? Qt::DashLine : Qt::SolidLine));
    p.setBrush(fill);
    p.drawPolygon(pixels(*this, outline));
    const auto* r = controller_.session().resolved();
    const ProjectedPart* part = projection().findPart(shown.partId);
    if (tool() != ProjectionTool::Select || !r || !part) return;
    const auto offsets = cutoutOffsets(controller_.session().project(), *r, view_, shown.partId,
                                       static_cast<std::size_t>(shown.index));
    if (!offsets) return;
    const auto apply = [this, key = ProjectionFeatureKey{shown.itemId, shown.partId, {}, shown.index}](ViewSide side) {
        return [this, key, side](double value) {
            controller_.editOpening(tr("Move opening"), key,
                                    [view = view_, side, value](const project::Project& prj, const project::Resolved& res,
                                                                const ShapeCutout& c) {
                                        return setCutoutDistanceCommand(prj, res, view, c, side, value);
                                    });
        };
    };
    for (const ViewSide side : kViewSides) {
        const Vec2 from = offsets.value().from[static_cast<std::size_t>(side)] + d;
        if (dragOpening_) paintEdgeDistances(p, from, part->rect, {side}, {});
        else paintEdgeDistances(p, from, part->rect, {side}, apply);
    }
}

void ProjectionCanvas::paintMachiningCopy(QPainter& p) const {
    const ThemeColors& t = ThemeManager::instance().colors();
    p.setBrush(Qt::NoBrush);
    if (const ProjectedPart* source = projection().findPart(controller_.selectedPart())) {
        p.setPen(QPen(t.highlight, 2));
        p.drawRect(pixels(*this, source->rect));
    }
    if (!copyTarget_) return;
    p.setPen(QPen(copyError_.isEmpty() ? t.highlight : ThemeManager::instance().warningText(), 2, Qt::DashLine));
    p.drawRect(pixels(*this, copyTarget_->rect));
    if (!copyPlan_) return;
    QColor fill = t.highlight;
    fill.setAlpha(70);
    for (const ProjectedMachining& m : copyPlan_->features)
        paintFeature(p, m, QPen(t.highlight, 1.5, m.hidden ? Qt::DashLine : Qt::SolidLine), fill, true);
}

void ProjectionCanvas::paintFeatureTools(QPainter& p) {
    if (tool() == ProjectionTool::CopyMachining) return paintMachiningCopy(p);
    const ThemeColors& t = ThemeManager::instance().colors();
    const ProjectionTool tl = tool();
    const ProjectionToolValues& v = controller_.toolValues();
    const double s = pixelsPerMm();
    QColor fill = t.highlight;
    fill.setAlpha(60);
    const QPen ghost(t.highlight, 1.5, Qt::DashLine), solid(t.highlight, 1.5);
    const std::vector<ViewSide> all(kViewSides.begin(), kViewSides.end());
    const auto circle = [&](Vec2 c, double diameter) {
        const double r = std::max(2.0, diameter / 2 * s);
        p.setPen(solid);
        p.setBrush(fill);
        p.drawEllipse(toScreen(c), r, r);
        p.setPen(QPen(t.highlight, 1));
        p.drawLine(toScreen(c) - QPointF(r + 4, 0), toScreen(c) + QPointF(r + 4, 0));
        p.drawLine(toScreen(c) - QPointF(0, r + 4), toScreen(c) + QPointF(0, r + 4));
    };

    if (isCornerTool(tl) && corner_) {
        const QPointF c = toScreen(corner_->point);
        // The cut at a corner of the part's rectangle, with the values the box shows.
        if (const ProjectedPart* part = projection().findPart(corner_->partId)) {
            const geometry::Rect2& r = part->rect;
            const bool left = std::fabs(corner_->point.x - r.min.x) < 1e-3, right = std::fabs(corner_->point.x - r.max.x) < 1e-3;
            const bool low = std::fabs(corner_->point.y - r.min.y) < 1e-3, high = std::fabs(corner_->point.y - r.max.y) < 1e-3;
            if ((left || right) && (low || high)) {
                double a = tl == ProjectionTool::RoundCorner ? v.cornerRadius : v.chamferA;
                double b = tl == ProjectionTool::RoundCorner ? v.cornerRadius : v.chamferB;
                if (entryOpen_)
                    if (const auto typed = fields_.typedValues(); typed && !typed.value().empty()) {
                        const auto& f = typed.value();
                        if (f[0]) a = b = *f[0];
                        if (f.size() > 1 && f[1]) b = *f[1], a = f[0] ? a : b;
                    }
                a *= s * (left ? 1 : -1);
                b *= s * (low ? -1 : 1);
                // The value box stands beside the cut, not on it.
                if (entryOpen_)
                    entryAnchor_ = c + QPointF(left ? 12 : -12, std::copysign(std::min(std::fabs(b), height() / 2.0) + 48, b));
                p.setPen(QPen(t.highlight, 2));
                p.setBrush(Qt::NoBrush);
                if (tl == ProjectionTool::Chamfer) {
                    p.drawLine(c + QPointF(a, 0), c + QPointF(0, b));
                } else {
                    const QRectF box = QRectF(c, c + QPointF(2 * a, 2 * b)).normalized();
                    const int start = left ? (high ? 90 : 180) : (high ? 0 : 270);
                    p.drawArc(box, start * 16, 90 * 16);
                }
            }
        }
        p.setPen(QPen(t.base, 1));
        p.setBrush(t.highlight);
        p.drawEllipse(c, 6, 6);
    }

    if (tl == ProjectionTool::OpeningCircle && underMouse() && picks_.empty()) circle(toolPoint_, v.openingDiameter);
    if (tl == ProjectionTool::OpeningCircle && picks_.size() == 1) {
        double diameter = circleDiameter_;
        if (entryOpen_)
            if (const auto typed = fields_.values(); typed && !typed.value().empty()) diameter = typed.value().front();
        circle(picks_.front(), diameter);
        if (const auto target = targetAt(picks_.front())) paintEdgeDistances(p, picks_.front(), target->rect, all, {});
    }

    // Openings and pockets being drawn: where they lie on the panel.
    if (drag_ == Drag::Draw && (tl == ProjectionTool::OpeningRect || tl == ProjectionTool::Pocket)) {
        const geometry::Rect2 r = geometry::Rect2::fromCorners(drawStart_, drawEnd_);
        if (r.width() > 0 && r.height() > 0)
            if (const auto target = targetOf(r)) {
                // The value box goes over the rectangle when that is dragged up: beside it would lie
                // the distance to the right edge.
                if (entryOpen_ && drawEnd_.y > drawStart_.y)
                    if (const double top = toScreen(r.max).y() - 52; top > 0) entryAnchor_.setY(top);
                // From each side of the rectangle to the panel edge it faces.
                const Vec2 m = r.center();
                paintEdgeDistances(p, {r.min.x, m.y}, target->rect, {ViewSide::Left}, {});
                paintEdgeDistances(p, {r.max.x, m.y}, target->rect, {ViewSide::Right}, {});
                paintEdgeDistances(p, {m.x, r.min.y}, target->rect, {ViewSide::Bottom}, {});
                paintEdgeDistances(p, {m.x, r.max.y}, target->rect, {ViewSide::Top}, {});
            }
    }

    if ((tl == ProjectionTool::Hole || tl == ProjectionTool::HoleRow || tl == ProjectionTool::Groove) && target_ &&
        (underMouse() || !picks_.empty())) {
        const Target& target = *target_;
        p.setPen(QPen(t.highlight, 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawRect(pixels(*this, target.rect));
        const bool edgeOnU = target.aspect == drawings::PanelAspect::EdgeOnVertical;
        if (picks_.empty()) {
            const Vec2 at = tl == ProjectionTool::Groove ? toolPoint_ : holePoint(target, toolPoint_);
            circle(at, tl == ProjectionTool::Groove ? v.groove.width : v.hole.diameter);
            paintEdgeDistances(p, at, target.rect, all, {});
        } else {
            const Vec2 from = picks_.front(), to = straightened(toolPoint_);
            const Vec2 d = to - from;
            const double len = geometry::length(d);
            const Vec2 dir = len > 1e-9 ? d * (1 / len) : Vec2{edgeOnU ? 0.0 : 1.0, edgeOnU ? 1.0 : 0.0};
            if (tl == ProjectionTool::HoleRow) {
                const int shown = std::clamp(v.count, 1, 500);
                for (int k = 0; k < shown; ++k) circle(from + dir * (v.pitch * k), v.hole.diameter);
                const Vec2 last = from + dir * (v.pitch * (shown - 1));
                std::vector<ViewSide> along;
                for (const ViewSide side : all)
                    if (isVertical(side) == (std::fabs(dir.x) > 0.5)) along.push_back(side);
                paintEdgeDistances(p, from, target.rect, {dir.x + dir.y > 0 ? along.front() : along.back()}, {});
                paintEdgeDistances(p, last, target.rect, {dir.x + dir.y > 0 ? along.back() : along.front()}, {});
            } else if (len > 1e-9) {
                Vec2 a = from, b = to;
                if (v.groove.fullLength) {
                    if (std::fabs(dir.x) > 0.5) a.x = target.rect.min.x, b.x = target.rect.max.x;
                    else a.y = target.rect.min.y, b.y = target.rect.max.y;
                }
                const Vec2 n = Vec2{-dir.y, dir.x} * (v.groove.width / 2);
                p.setPen(solid);
                p.setBrush(fill);
                p.drawPolygon(pixels(*this, {a - n, b - n, b + n, a + n}));
                std::vector<ViewSide> across;
                for (const ViewSide side : all)
                    if (isVertical(side) != (std::fabs(dir.x) > 0.5)) across.push_back(side);
                paintEdgeDistances(p, (a + b) * 0.5, target.rect, across, {});
                const QString text = mm(geometry::length(b - a));
                const QFontMetricsF fm(font());
                QRectF box(0, 0, fm.horizontalAdvance(text) + 8, fm.height() + 2);
                box.moveCenter(toScreen(b) + QPointF(dir.x, -dir.y) * (box.width() / 2 + 14));
                label(p, box, text, t.highlight, true);
            }
        }
    }

    if (const auto m = measurement()) paintMeasure(p, *m);
}

void ProjectionCanvas::paintMeasure(QPainter& p, const ProjectionMeasure& m) const {
    const ThemeColors& t = ThemeManager::instance().colors();
    const QPointF a = toScreen(m.from), b = toScreen(m.to);
    const QColor ink = ThemeManager::instance().isDark() ? kMeasureColour.lighter(150) : kMeasureColour;
    p.setPen(QPen(ink, 1, Qt::DashLine));
    if (std::fabs(m.du()) > 1e-9 && std::fabs(m.dv()) > 1e-9) {
        p.drawLine(a, QPointF(b.x(), a.y()));
        p.drawLine(QPointF(b.x(), a.y()), b);
    }
    p.setPen(QPen(ink, 2));
    p.drawLine(a, b);
    p.setBrush(ink);
    p.setPen(Qt::NoPen);
    p.drawEllipse(a, 3.5, 3.5);
    p.drawEllipse(b, 3.5, 3.5);

    QFont bold = font();
    bold.setBold(true);
    const QString lines[] = {tr("Distance %1 mm").arg(mm(m.distance())),
                             tr("ΔX %1   ΔY %2").arg(mm(m.du()), mm(m.dv())),
                             tr("Angle %1°").arg(m.angle(), 0, 'f', 1)};
    const QFontMetricsF fb(bold), fm(font());
    double w = fb.horizontalAdvance(lines[0]);
    for (const QString& line : {lines[1], lines[2]}) w = std::max(w, fm.horizontalAdvance(line));
    const double h = fm.height();
    // Beside the second point, on the side away from the line; on a crowded border the first free place.
    const QSizeF size(w + 16, 3 * h + 10);
    const double sx = b.x() >= a.x() ? 1 : -1, sy = b.y() >= a.y() ? 1 : -1;
    const QRectF view = QRectF(rect()).adjusted(4, 4, -4, -4);
    QRectF box;
    for (const auto& [x, y] : {std::pair{sx, sy}, {sx, -sy}, {-sx, sy}, {-sx, -sy}}) {
        box = QRectF(QPointF(b.x() + (x > 0 ? 16 : -16 - size.width()), b.y() + (y > 0 ? 16 : -16 - size.height())), size);
        if (view.contains(box)) break;
    }
    if (!view.contains(box) || (box.center().x() < b.x()) == (sx > 0)) {
        // Only the line's own side is left: under or over the middle of the line, whichever is free.
        const QRectF line = QRectF(a, b).normalized();
        const QPointF mid = line.center();
        for (const double y : {line.bottom() + 12, line.top() - 12 - size.height()}) {
            const QRectF other(QPointF(mid.x() - size.width() / 2, y), size);
            if (view.contains(other)) {
                box = other;
                break;
            }
        }
    }
    QColor bg = t.base;
    bg.setAlpha(240);
    p.setPen(QPen(ink, 1));
    p.setBrush(bg);
    p.drawRoundedRect(box, 4, 4);
    p.setPen(t.text);
    for (int i = 0; i < 3; ++i) {
        p.setFont(i == 0 ? bold : font());
        p.drawText(QRectF(box.left() + 8, box.top() + 5 + i * h, w + 4, h), Qt::AlignLeft | Qt::AlignVCenter, lines[i]);
    }
    p.setFont(font());
}

void ProjectionCanvas::paintHiddenIndicator(QPainter& p) const {
    const int n = controller_.hiddenPartCount();
    if (n == 0) return;
    const QString text = tr("Hidden parts: %1 · Alt+H shows all").arg(n);
    const QFontMetricsF fm(font());
    QRectF box(0, 8, fm.horizontalAdvance(text) + 16, fm.height() + 6);
    box.moveRight(width() - 8);
    label(p, box, text, ThemeManager::instance().warningText(), true);
}

} // namespace fos::app::gui
