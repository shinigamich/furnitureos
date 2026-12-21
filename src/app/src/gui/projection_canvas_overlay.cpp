// SPDX-License-Identifier: AGPL-3.0-only
// Projection view: painting of the bCAD-style tools — selection / stretch boxes, object snap
// markers, the opening of the Fill tool, rubber lines, ghosts and live gaps while moving
// (logic: projection_canvas_tools.cpp).
#include "projection_canvas.hpp"

#include "fos/core/units.hpp"
#include "theme_manager.hpp"

#include <QFontMetricsF>
#include <QLineEdit>
#include <QPainter>
#include <QPolygonF>

#include <algorithm>
#include <cmath>

namespace fos::app::gui {
namespace {

// Box colours of bCAD / AutoCAD: window blue and solid, crossing green and dashed.
const QColor kWindowColour(0x2F, 0x6F, 0xE0);
const QColor kCrossingColour(0x2E, 0xA0, 0x4A);
const QColor kOsnapColour(0xE0, 0x8A, 0x00);

QRectF pixelRectOf(const ProjectionCanvas& c, const geometry::Rect2& r) {
    return QRectF(c.toScreen(r.min), c.toScreen(r.max)).normalized();
}

QString osnapName(OsnapKind kind) {
    switch (kind) {
    case OsnapKind::Corner: return ProjectionCanvas::tr("Corner");
    case OsnapKind::Intersection: return ProjectionCanvas::tr("Intersection");
    case OsnapKind::Midpoint: return ProjectionCanvas::tr("Midpoint");
    case OsnapKind::Centre: return ProjectionCanvas::tr("Centre");
    case OsnapKind::Perpendicular: return ProjectionCanvas::tr("Perpendicular");
    case OsnapKind::Nearest: return ProjectionCanvas::tr("Nearest");
    case OsnapKind::Tracking: return ProjectionCanvas::tr("Tracking");
    }
    return {};
}

/// The project axis the new panels' thickness runs along.
Axis thicknessAxis(FillOrientation o) {
    switch (o) {
    case FillOrientation::Horizontal: return Axis::Z;
    case FillOrientation::Vertical: return Axis::X;
    case FillOrientation::Frontal: return Axis::Y;
    }
    return Axis::Z;
}

} // namespace

void ProjectionCanvas::paintBox(QPainter& p, QRectF box, bool crossing) const {
    const QColor c = crossing ? kCrossingColour : kWindowColour;
    QColor fill = c;
    fill.setAlpha(36);
    p.setBrush(fill);
    p.setPen(QPen(c, 1.2, crossing ? Qt::DashLine : Qt::SolidLine));
    p.drawRect(box);
}

void ProjectionCanvas::paintOsnap(QPainter& p) const {
    if (!osnap_) return;
    const QPointF c = toScreen(osnap_->point);
    constexpr double r = 6;
    // Tracking: the dotted line through the last point.
    if (osnap_->kind == OsnapKind::Tracking)
        if (const auto anchor = osnapAnchor()) {
            p.setPen(QPen(kOsnapColour, 1, Qt::DotLine));
            const QPointF a = toScreen(*anchor);
            if (std::fabs(osnap_->point.y - anchor->y) < 1e-9) p.drawLine(QPointF(0, a.y()), QPointF(width(), a.y()));
            else p.drawLine(QPointF(a.x(), 0), QPointF(a.x(), height()));
        }
    p.setPen(QPen(kOsnapColour, 2));
    p.setBrush(Qt::NoBrush);
    switch (osnap_->kind) {
    case OsnapKind::Corner: p.drawRect(QRectF(c - QPointF(r, r), QSizeF(2 * r, 2 * r))); break;
    case OsnapKind::Intersection:
        p.drawLine(c + QPointF(-r, -r), c + QPointF(r, r));
        p.drawLine(c + QPointF(-r, r), c + QPointF(r, -r));
        break;
    case OsnapKind::Midpoint: {
        QPolygonF tri;
        tri << c + QPointF(0, -r) << c + QPointF(r, r * 0.8) << c + QPointF(-r, r * 0.8);
        p.drawPolygon(tri);
        break;
    }
    case OsnapKind::Centre: p.drawEllipse(c, r, r); break;
    case OsnapKind::Perpendicular:
        p.drawLine(c + QPointF(-r, r), c + QPointF(r, r));
        p.drawLine(c + QPointF(-r, r), c + QPointF(-r, -r));
        p.drawLine(c + QPointF(-r, 0), c + QPointF(0, 0));
        p.drawLine(c + QPointF(0, 0), c + QPointF(0, r));
        break;
    case OsnapKind::Nearest: {
        QPolygonF bow;
        bow << c + QPointF(-r, -r) << c + QPointF(r, -r) << c + QPointF(-r, r) << c + QPointF(r, r);
        p.drawPolygon(bow);
        break;
    }
    case OsnapKind::Tracking:
        p.drawLine(c + QPointF(-r * 0.7, -r * 0.7), c + QPointF(r * 0.7, r * 0.7));
        p.drawLine(c + QPointF(-r * 0.7, r * 0.7), c + QPointF(r * 0.7, -r * 0.7));
        break;
    }
    // Tooltip-like name of the snap.
    const QString text = osnapName(osnap_->kind);
    const QFontMetricsF fm(font());
    QRectF tip(c + QPointF(r + 6, r + 6), QSizeF(fm.horizontalAdvance(text) + 10, fm.height() + 4));
    if (tip.right() > width()) tip.moveRight(c.x() - r - 6);
    if (tip.bottom() > height()) tip.moveBottom(c.y() - r - 6);
    const ThemeColors& t = ThemeManager::instance().colors();
    QColor bg = t.base;
    bg.setAlpha(235);
    p.setPen(QPen(kOsnapColour, 1));
    p.setBrush(bg);
    p.drawRoundedRect(tip, 3, 3);
    p.setPen(t.text);
    p.drawText(tip, Qt::AlignCenter, text);
}

void ProjectionCanvas::paintOpening(QPainter& p) const {
    if (!opening_) return;
    const ThemeColors& t = ThemeManager::instance().colors();
    const QRectF q = pixelRectOf(*this, opening_->rect);
    QColor fill = t.highlight;
    fill.setAlpha(45);
    p.setBrush(fill);
    p.setPen(QPen(t.highlight, 1.5, Qt::DashLine));
    p.drawRect(q);

    // Where the new panels go: their centre lines at equal gaps along the thickness axis.
    const FillOptions o = controller_.fillOptions();
    const ViewAxes axes = viewAxes(view_);
    const Axis thick = thicknessAxis(o.orientation);
    p.setPen(QPen(t.highlight, 2.5, Qt::SolidLine, Qt::FlatCap));
    const int n = std::clamp(o.count, 1, 200);
    for (int k = 1; k <= n; ++k) {
        const double f = double(k) / double(n + 1);
        if (axes.uAxis == thick) {
            const double x = q.left() + f * q.width();
            p.drawLine(QPointF(x, q.top()), QPointF(x, q.bottom()));
        } else if (axes.vAxis == thick) {
            const double y = q.bottom() - f * q.height();
            p.drawLine(QPointF(q.left(), y), QPointF(q.right(), y));
        }
    }
    if (axes.depthAxis == thick) { // seen face-on: the panel covers the opening
        QColor face = t.highlight;
        face.setAlpha(50);
        p.setBrush(face);
        p.setPen(Qt::NoPen);
        p.drawRect(q.adjusted(3, 3, -3, -3));
    }

    const QString text = QStringLiteral("%1 × %2")
                             .arg(QString::fromStdString(core::formatLength(opening_->rect.width())),
                                  QString::fromStdString(core::formatLength(opening_->rect.height())));
    const QFontMetricsF fm(font());
    QRectF box(0, 0, fm.horizontalAdvance(text) + 10, fm.height() + 4);
    box.moveCenter(q.center());
    QColor bg = t.base;
    bg.setAlpha(235);
    p.setBrush(bg);
    p.setPen(QPen(t.highlight, 1));
    p.drawRoundedRect(box, 3, 3);
    p.setPen(t.highlight);
    p.drawText(box, Qt::AlignCenter, text);
}

void ProjectionCanvas::paintGaps(QPainter& p, const std::vector<std::string>& items, geometry::Vec2 delta) {
    const GapsAround gaps = movingGaps(items, delta);
    for (const auto* g : {&gaps.left, &gaps.right, &gaps.below, &gaps.above}) {
        if (!*g) continue;
        ProjectionDimension d;
        d.caption = tr("Gap");
        d.value = (*g)->distance;
        d.from = toScreen((*g)->from);
        d.to = toScreen((*g)->to);
        d.editable = false;
        addDimension(p, std::move(d), 0);
    }
}

void ProjectionCanvas::paintToolsOverlay(QPainter& p) {
    const ThemeColors& t = ThemeManager::instance().colors();
    const Projection& pr = projection();
    QColor ghost = t.highlight;
    ghost.setAlpha(60);
    const QPen ghostPen(t.highlight, 1.5, Qt::DashLine);
    const QPen rubber(kOsnapColour, 1, Qt::DashLine);
    const ProjectionTool tl = tool();

    // Selection box (Select) and the crossing box of Stretch.
    if (drag_ == Drag::Box)
        paintBox(p, QRectF(boxStart_, boxEnd_).normalized(), tl == ProjectionTool::Stretch || boxEnd_.x() < boxStart_.x());
    if (tl == ProjectionTool::Stretch && !picks_.empty()) {
        if (picks_.size() == 1 && drag_ != Drag::Box)
            paintBox(p, QRectF(toScreen(picks_[0]), toScreen(toolPoint_)).normalized(), true);
        if (picks_.size() >= 2) {
            const geometry::Rect2 box = geometry::Rect2::fromCorners(picks_[0], picks_[1]);
            paintBox(p, pixelRectOf(*this, box), true);
            if (picks_.size() == 3) {
                p.setPen(ghostPen);
                p.setBrush(ghost);
                for (const geometry::Rect2& r : stretchPreview(box, toolPoint_ - picks_[2]))
                    p.drawRect(pixelRectOf(*this, r));
                p.setPen(rubber);
                p.drawLine(toScreen(picks_[2]), toScreen(toolPoint_));
            }
        }
    }

    // Move / Copy / Array between points: ghosts at the target, rubber line, gaps.
    if ((tl == ProjectionTool::Move || tl == ProjectionTool::Copy || tl == ProjectionTool::ArrayBetween) &&
        picks_.size() == 1) {
        const geometry::Vec2 delta = toolPoint_ - picks_[0];
        const int copies = tl == ProjectionTool::ArrayBetween ? std::clamp(controller_.arrayCount(), 1, 50) : 1;
        p.setPen(ghostPen);
        p.setBrush(ghost);
        for (const auto& part : pr.parts) {
            if (std::find(toolItems_.begin(), toolItems_.end(), part.itemId) == toolItems_.end()) continue;
            for (int k = 1; k <= copies; ++k) {
                const geometry::Vec2 dk = delta * (double(k) / copies);
                geometry::Rect2 r = part.rect;
                r.min = r.min + dk;
                r.max = r.max + dk;
                p.drawRect(pixelRectOf(*this, r));
            }
        }
        p.setPen(rubber);
        p.drawLine(toScreen(picks_[0]), toScreen(toolPoint_));
        if (tl != ProjectionTool::ArrayBetween) paintGaps(p, toolItems_, delta);
    }
    // Dragging parts with the Select tool: gaps to the neighbours.
    if (drag_ == Drag::Move) paintGaps(p, moveItems_, moveSnap_.value);

    if (tl == ProjectionTool::Fill) paintOpening(p);
    if (isPointTool(tl)) paintOsnap(p);

    if (coordinateInputOpen()) {
        const QRect g = coordLine_->geometry();
        const QString text = tr("Point (from %1, %2):")
                                 .arg(QString::fromStdString(core::formatLength(lastPoint().x)),
                                      QString::fromStdString(core::formatLength(lastPoint().y)));
        p.setPen(t.text);
        p.drawText(QPointF(g.left(), g.top() - 4), text);
    }
}

} // namespace fos::app::gui
