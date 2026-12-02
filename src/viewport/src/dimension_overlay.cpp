// SPDX-License-Identifier: AGPL-3.0-only
#include "dimension_overlay.hpp"

#include <QFontMetrics>
#include <QPainter>
#include <QString>

#include <cmath>

namespace fos::viewport::detail {
namespace {

const QColor kLineColor(0, 140, 220);

std::optional<QPointF> toPixel(const Camera& camera, geometry::Vec3 p) {
    const auto px = camera.projectToPixel(p);
    if (!px) return std::nullopt;
    return QPointF(px->x, px->y);
}

} // namespace

std::optional<QRectF> dimensionLabelRect(const QFontMetrics& metrics, const Camera& camera, const DimensionLine& line) {
    const auto mid = toPixel(camera, (line.from + line.to) * 0.5);
    if (!mid) return std::nullopt;
    QRectF box = metrics.boundingRect(QString::fromStdString(line.label)).toRectF().adjusted(-6, -3, 6, 3);
    box.moveCenter(*mid);
    return box;
}

std::optional<std::size_t> dimensionAtPixel(const QFontMetrics& metrics, const Camera& camera,
                                            const std::vector<DimensionLine>& lines, double px, double py) {
    std::optional<std::size_t> hit;
    for (std::size_t i = 0; i < lines.size(); ++i)
        if (const auto r = dimensionLabelRect(metrics, camera, lines[i]); r && r->contains(QPointF(px, py))) hit = i;
    return hit;
}

void paintDimensionOverlay(QPainter& painter, const Camera& camera, const std::vector<DimensionLine>& lines,
                           std::optional<std::size_t> hovered) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const QFontMetrics fm(painter.font());
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const auto a = toPixel(camera, lines[i].from);
        const auto b = toPixel(camera, lines[i].to);
        if (!a || !b) continue;
        const bool hot = hovered == i;
        painter.setPen(QPen(kLineColor, hot ? 2.0 : 1.2));
        painter.drawLine(*a, *b);
        // End ticks perpendicular to the projected line.
        QPointF dir = *b - *a;
        const double len = std::hypot(dir.x(), dir.y());
        if (len > 1e-9) {
            const QPointF side(-dir.y() / len * 5.0, dir.x() / len * 5.0);
            painter.drawLine(*a - side, *a + side);
            painter.drawLine(*b - side, *b + side);
        }
        const auto box = dimensionLabelRect(fm, camera, lines[i]);
        if (!box) continue;
        painter.setPen(QPen(kLineColor, hot ? 2.0 : 1.0));
        painter.setBrush(hot ? QColor(225, 242, 255, 245) : QColor(255, 255, 255, 230));
        painter.drawRoundedRect(*box, 3, 3);
        painter.setPen(QColor(10, 40, 80));
        painter.drawText(*box, Qt::AlignCenter, QString::fromStdString(lines[i].label));
    }
    painter.restore();
}

} // namespace fos::viewport::detail
