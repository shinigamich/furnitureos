// SPDX-License-Identifier: AGPL-3.0-only
#include "panel_ops_preview.hpp"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

namespace fos::app::gui {
namespace {

QPointF pt(const PreviewMapping& m, geometry::Vec2 uv) {
    const auto p = m.toView(uv);
    return {p.x, p.y};
}

QPolygonF poly(const PreviewMapping& m, const std::vector<geometry::Vec2>& points) {
    QPolygonF out;
    for (const auto& p : points) out << pt(m, p);
    return out;
}

} // namespace

PanelFacePreview::PanelFacePreview(QWidget* parent) : QWidget(parent) {
    setMinimumSize(320, 200);
    setMouseTracking(true);
    setObjectName(QStringLiteral("panelFacePreview"));
}

void PanelFacePreview::setPreview(PanelPreview preview) {
    preview_ = std::move(preview);
    update();
}

void PanelFacePreview::setSelectedPrefix(std::string prefix) {
    selected_ = std::move(prefix);
    update();
}

PreviewMapping PanelFacePreview::mapping() const {
    return fitPreview(preview_.length, preview_.width, width(), height(), 28);
}

void PanelFacePreview::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QPalette& pal = palette();
    p.fillRect(rect(), pal.color(QPalette::Base));
    if (!(preview_.length > 0) || !(preview_.width > 0)) return;
    const PreviewMapping m = mapping();
    const QColor text = pal.color(QPalette::Text), user = pal.color(QPalette::Highlight);
    const QColor selectedColour(220, 60, 40);

    QPainterPath body;
    body.addPolygon(poly(m, preview_.outline));
    body.closeSubpath();
    for (const auto& c : preview_.cutouts) {
        body.addPolygon(poly(m, c));
        body.closeSubpath();
    }
    body.setFillRule(Qt::OddEvenFill);
    p.setPen(QPen(text, 1.5));
    p.setBrush(pal.color(QPalette::AlternateBase));
    p.drawPath(body);

    auto penFor = [&](bool isUser, bool hidden, const std::string& id) {
        const bool sel = !selected_.empty() && id.rfind(selected_, 0) == 0 &&
                         (id.size() == selected_.size() || id[selected_.size()] == '.');
        QPen pen(sel ? selectedColour : isUser ? user : text, sel ? 2.2 : 1.3);
        if (hidden) pen.setStyle(Qt::DashLine);
        return pen;
    };
    p.setBrush(Qt::NoBrush);
    for (const auto& poly_ : preview_.polygons) {
        p.setPen(penFor(poly_.user, poly_.hidden, poly_.operationId));
        p.drawPolygon(poly(m, poly_.points));
    }
    for (const auto& c : preview_.circles) {
        p.setPen(penFor(c.user, c.hidden, c.operationId));
        const double r = std::max(1.5, c.radius * m.scale);
        p.drawEllipse(pt(m, c.centre), r, r);
        if (c.through) p.drawPoint(pt(m, c.centre));
    }
    // Edge-face operations: a bar just outside the edge they are on.
    for (const auto& e : preview_.edgeMarks) {
        p.setPen(penFor(e.user, false, e.operationId));
        geometry::Vec2 a, b;
        const double off = 6 / m.scale;
        switch (e.face) {
        case domain::Face::L1: a = {e.from, -off}, b = {e.to, -off}; break;
        case domain::Face::L2: a = {e.from, preview_.width + off}, b = {e.to, preview_.width + off}; break;
        case domain::Face::W1: a = {-off, e.from}, b = {-off, e.to}; break;
        default: a = {preview_.length + off, e.from}, b = {preview_.length + off, e.to}; break;
        }
        QPen pen = p.pen();
        pen.setWidthF(4);
        p.setPen(pen);
        p.drawLine(pt(m, a), pt(m, b));
    }
    p.setPen(text);
    p.drawText(pt(m, {0, 0}) + QPointF(-14, 14), QStringLiteral("0"));
    p.drawText(rect().adjusted(6, 4, -6, -4), Qt::AlignTop | Qt::AlignLeft, cursorText_);
}

void PanelFacePreview::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return QWidget::mousePressEvent(event);
    const auto uv = mapping().toFace({event->position().x(), event->position().y()});
    emit clickedAt(uv.x, uv.y);
}

void PanelFacePreview::mouseMoveEvent(QMouseEvent* event) {
    const auto uv = mapping().toFace({event->position().x(), event->position().y()});
    cursorText_ = tr("u %1, v %2 mm").arg(QString::number(uv.x, 'f', 1), QString::number(uv.y, 'f', 1));
    update();
}

} // namespace fos::app::gui
