// SPDX-License-Identifier: AGPL-3.0-only
#include "view_cube_overlay.hpp"

#include <QFont>
#include <QPainter>
#include <QPolygonF>
#include <QTransform>

#include <algorithm>
#include <array>

namespace fos::viewport::detail {
using geometry::Vec3;

namespace {
struct Face {
    Vec3 normal, right, up; ///< Text frame seen from outside: right / up on the face.
    int label;
};
// Front, Back, Left, Right, Top, Bottom (label index order).
constexpr std::array<Face, 6> kFaces{{
    {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}, 0},
    {{0, 1, 0}, {-1, 0, 0}, {0, 0, 1}, 1},
    {{-1, 0, 0}, {0, -1, 0}, {0, 0, 1}, 2},
    {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, 3},
    {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}, 4},
    {{0, 0, -1}, {1, 0, 0}, {0, -1, 0}, 5},
}};

QPointF toScreen(const geometry::ViewBasis& view, QPointF centre, double halfPx, Vec3 p) {
    return centre + QPointF(geometry::dot(p, view.right), -geometry::dot(p, view.up)) * halfPx;
}
} // namespace

void paintViewCube(QPainter& painter, const geometry::ViewBasis& view, QPointF centre, double halfPx,
                   std::optional<ViewCubeRegion> hover, const QStringList& labels, const ViewCubeColors& colors) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    QFont font = painter.font();
    font.setPixelSize(19);
    font.setBold(true);
    for (const Face& f : kFaces) {
        const double facing = geometry::dot(f.normal, view.towardViewer);
        if (facing <= 1e-6) continue; // the visible faces of a convex cube never overlap
        const QPointF tl = toScreen(view, centre, halfPx, f.normal - f.right + f.up);
        const QPointF tr = toScreen(view, centre, halfPx, f.normal + f.right + f.up);
        const QPointF br = toScreen(view, centre, halfPx, f.normal + f.right - f.up);
        const QPointF bl = toScreen(view, centre, halfPx, f.normal - f.right - f.up);
        const QPolygonF quad{QVector<QPointF>{tl, tr, br, bl}};
        QColor fill = colors.face;
        fill = fill.lighter(static_cast<int>(85 + 25 * facing));
        painter.setPen(QPen(colors.edge, 1.0));
        painter.setBrush(fill);
        painter.drawPolygon(quad);
        if (facing < 0.2 || f.label >= labels.size()) continue;
        // Label mapped onto the face: a 100 x 100 text square -> the projected face.
        QTransform t;
        if (!QTransform::quadToQuad(QPolygonF(QRectF(0, 0, 100, 100)), quad, t)) continue;
        painter.save();
        painter.setTransform(t, true);
        QFont faceFont = font;
        const QString text = labels[f.label];
        faceFont.setPixelSize(std::clamp(static_cast<int>(150 / std::max<qsizetype>(text.size(), 4)), 12, 24));
        painter.setFont(faceFont);
        painter.setPen(colors.text);
        painter.drawText(QRectF(0, 0, 100, 100), Qt::AlignCenter, text);
        painter.restore();
    }
    if (hover) {
        QColor h = colors.highlight;
        h.setAlpha(150);
        painter.setPen(Qt::NoPen);
        painter.setBrush(h);
        for (const auto& q : viewCubeRegionQuads(view, *hover)) {
            QPolygonF poly;
            for (const auto& p : q) poly << centre + QPointF(p.x, -p.y) * halfPx;
            painter.drawPolygon(poly);
        }
    }
    painter.restore();
}

void paintTriadLabels(QPainter& painter, const geometry::ViewBasis& view, int widgetHeight) {
    // Matches the GL triad: 90 x 90 px viewport at the bottom-left, ortho [-1.3, 1.3].
    const QPointF centre(45, widgetHeight - 45);
    const double unit = 90 / 2.6 * 1.18;
    const std::array<std::pair<Vec3, QColor>, 3> axes{{{{1, 0, 0}, QColor(217, 26, 26)},
                                                      {{0, 1, 0}, QColor(26, 166, 26)},
                                                      {{0, 0, 1}, QColor(26, 51, 230)}}};
    const char* names[3] = {"X", "Y", "Z"};
    painter.save();
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    QFont font = painter.font();
    font.setPixelSize(11);
    font.setBold(true);
    painter.setFont(font);
    for (std::size_t i = 0; i < 3; ++i) {
        const Vec3 a = axes[i].first;
        const QPointF tip = centre + QPointF(geometry::dot(a, view.right), -geometry::dot(a, view.up)) * unit;
        painter.setPen(axes[i].second);
        painter.drawText(QRectF(tip.x() - 8, tip.y() - 8, 16, 16), Qt::AlignCenter, QString::fromLatin1(names[i]));
    }
    painter.restore();
}

} // namespace fos::viewport::detail
