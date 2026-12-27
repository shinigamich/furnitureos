// SPDX-License-Identifier: AGPL-3.0-only
#include "tool_base.hpp"

#include "value_box.hpp"

#include "fos/app/engine_text.hpp"
#include "fos/app/session.hpp"
#include "fos/viewport/viewport_widget.hpp"

#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace fos::app::gui {

ModelingTool::ModelingTool(Session& session, ToolSettings& settings, QObject* parent)
    : QObject(parent), session_(session), settings_(settings) {}

std::vector<std::string> ModelingTool::selectedItems() const {
    auto items = session_.selection().allItems();
    if (!items.empty()) return items;
    for (const auto& part : session_.selection().partIds) {
        const auto item = session_.itemOfPart(part);
        if (!item.empty() && std::find(items.begin(), items.end(), item) == items.end()) items.push_back(item);
    }
    return items;
}

std::optional<FacePick> ModelingTool::pickFace(const viewport::ToolContext& ctx, QPointF pos) const {
    const project::Resolved* resolved = session_.resolved();
    if (!resolved) return std::nullopt;
    std::optional<FacePick> direct;
    double directT = 0;
    std::vector<PickedFace> nearby; // one face per part hit at or around the cursor
    auto note = [&](const std::optional<viewport::Scene::PickHit>& hit) -> std::optional<PickedFace> {
        if (!hit) return std::nullopt;
        const std::string partId = ctx.partId(hit->index);
        for (const auto& f : nearby)
            if (f.partId == partId) return std::nullopt;
        auto face = faceAt(*resolved, partId, hit->point);
        if (face) nearby.push_back(*face);
        return face;
    };
    if (const auto hit = ctx.pick(pos))
        if (const auto face = note(hit)) {
            direct = FacePick{*face, hit->point};
            directT = hit->t;
        }
    // Parts just beside the cursor: their narrow edges are candidates too.
    const double r = kEdgePickPx;
    for (const QPointF d : {QPointF(r, 0), QPointF(-r, 0), QPointF(0, r), QPointF(0, -r), QPointF(r, r) * 0.7,
                            QPointF(-r, r) * 0.7, QPointF(r, -r) * 0.7, QPointF(-r, -r) * 0.7})
        note(ctx.pick(pos + d));
    const ScreenProjector project = [&ctx](geometry::Vec3 w) -> std::optional<geometry::Vec2> {
        const auto s = ctx.toScreen(w);
        if (!s) return std::nullopt;
        return geometry::Vec2{s->x(), s->y()};
    };
    return pickWithEdgeTolerance(direct, directT, nearby, ctx.ray(pos), {pos.x(), pos.y()}, project, kEdgePickPx);
}

void ModelingTool::paintFaceHighlight(QPainter& p, const viewport::ToolContext& ctx, const PickedFace& face,
                                      const QColor& color) {
    const auto [u, v] = planeAxes(face.axis);
    auto setAxis = [](geometry::Vec3& w, Axis a, double value) { (a == Axis::X ? w.x : a == Axis::Y ? w.y : w.z) = value; };
    auto axisOf = [](geometry::Vec3 w, Axis a) { return a == Axis::X ? w.x : a == Axis::Y ? w.y : w.z; };
    geometry::Vec3 c[4] = {face.rect.min, face.rect.min, face.rect.max, face.rect.min};
    setAxis(c[1], u, axisOf(face.rect.max, u));
    setAxis(c[3], v, axisOf(face.rect.max, v));
    QPolygonF poly;
    for (const auto& w : c)
        if (const auto s = ctx.toScreen(w)) poly << *s;
    if (poly.size() != 4) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    QColor fill = color;
    fill.setAlpha(70);
    p.setBrush(fill);
    p.setPen(QPen(color, 2));
    p.drawPolygon(poly);
    p.restore();
}

std::string ModelingTool::itemOfPart(viewport::ToolContext& ctx, std::size_t index) const {
    const auto id = ctx.partId(index);
    return id.empty() ? std::string{} : session_.itemOfPart(id);
}

double ModelingTool::mmPerPixel(const viewport::ToolContext& ctx, geometry::Vec3 at) {
    const auto& cam = ctx.camera();
    const double h = std::max(1, cam.viewportHeight());
    const double tanHalf = std::tan(viewport::Camera::kFovYDeg / 2 * std::numbers::pi / 180.0);
    if (cam.projection() == viewport::CameraProjection::Orthographic) return 2 * cam.halfHeightAtTarget() / h;
    const double depth = std::max(1.0, geometry::dot(at - cam.eye(), cam.viewDirection()));
    return 2 * depth * tanHalf / h;
}

SnapSettings ModelingTool::snapSettings(const viewport::ToolContext& ctx, geometry::Vec3 at,
                                        Qt::KeyboardModifiers mods) const {
    SnapSettings s;
    const bool off = !settings_.snap || (mods & Qt::AltModifier);
    s.tolerance = off ? 0.0 : viewport::kSnapRadiusPx * mmPerPixel(ctx, at);
    s.grid = off ? 0.0 : settings_.grid;
    return s;
}

bool ModelingTool::feedEntry(QKeyEvent& event, bool allowSize) {
    if (event.key() == Qt::Key_Backspace) {
        if (!values_.backspace()) return false;
        emit hintChanged();
        return true;
    }
    if (event.modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) return false;
    if (event.key() == Qt::Key_Backtab || (event.key() == Qt::Key_Tab && (event.modifiers() & Qt::ShiftModifier))) {
        if (!values_.previous()) return false;
        emit hintChanged();
        return true;
    }
    if (event.key() == Qt::Key_Tab) {
        if (!values_.next()) return false;
        emit hintChanged();
        return true;
    }
    const QString text = event.text();
    if (text.size() != 1) return false;
    if (!values_.feed(text.front(), allowSize)) return false;
    emit hintChanged();
    return true;
}

void ModelingTool::reportError(const core::Error& error) { report(engineText(error.message)); }

void ModelingTool::paintSnapMarker(QPainter& p, QPointF at, SnapType type) {
    if (type == SnapType::None) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const QColor c = type == SnapType::Grid ? QColor(120, 120, 120) : QColor(0, 160, 255);
    p.setPen(QPen(c, 2));
    p.setBrush(Qt::NoBrush);
    const double r = 6;
    switch (type) {
    case SnapType::Corner: p.drawRect(QRectF(at.x() - r, at.y() - r, 2 * r, 2 * r)); break;
    case SnapType::Midpoint: {
        QPainterPath tri;
        tri.moveTo(at.x(), at.y() - r);
        tri.lineTo(at.x() + r, at.y() + r);
        tri.lineTo(at.x() - r, at.y() + r);
        tri.closeSubpath();
        p.drawPath(tri);
        break;
    }
    case SnapType::Edge: p.drawLine(QPointF(at.x() - r, at.y() + r), QPointF(at.x() + r, at.y() - r)); break;
    case SnapType::Face: p.drawEllipse(at, r, r); break;
    default: p.drawLine(QPointF(at.x() - r, at.y()), QPointF(at.x() + r, at.y()));
             p.drawLine(QPointF(at.x(), at.y() - r), QPointF(at.x(), at.y() + r));
    }
    p.restore();
}

void ModelingTool::paintLabel(QPainter& p, QPointF at, const QString& text) {
    if (text.isEmpty()) return;
    p.save();
    const QFontMetricsF fm(p.font());
    QRectF r = fm.boundingRect(text).adjusted(-4, -2, 4, 2);
    r.moveTopLeft(at + QPointF(10, 10));
    // Keep the label inside the view: flip it above / left of the cursor near the edges.
    if (const QPaintDevice* dev = p.device()) {
        const QRectF bounds(0, 0, dev->width() / dev->devicePixelRatioF(), dev->height() / dev->devicePixelRatioF());
        if (r.bottom() > bounds.bottom()) r.moveBottom(at.y() - 10);
        if (r.right() > bounds.right()) r.moveRight(at.x() - 10);
        if (r.top() < bounds.top()) r.moveTop(bounds.top());
        if (r.left() < bounds.left()) r.moveLeft(bounds.left());
    }
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 220, 230));
    p.drawRoundedRect(r, 3, 3);
    p.setPen(Qt::black);
    p.drawText(r, Qt::AlignCenter, text);
    p.restore();
}

void ModelingTool::paintBox(QPainter& p, const viewport::ToolContext& ctx, const geometry::Aabb& box) {
    if (box.empty()) return;
    auto corner = [&](int i) {
        return geometry::Vec3{(i & 1) ? box.max.x : box.min.x, (i & 2) ? box.max.y : box.min.y,
                              (i & 4) ? box.max.z : box.min.z};
    };
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(0, 160, 255), 1.5, Qt::DashLine));
    for (int i = 0; i < 8; ++i)
        for (int bit : {1, 2, 4}) {
            if (i & bit) continue;
            const auto a = ctx.toScreen(corner(i));
            const auto b = ctx.toScreen(corner(i | bit));
            if (a && b) p.drawLine(*a, *b);
        }
    p.restore();
}

void ModelingTool::paintPolygon(QPainter& p, const viewport::ToolContext& ctx, const std::vector<geometry::Vec3>& points) {
    QPolygonF poly;
    for (const auto& w : points)
        if (const auto s = ctx.toScreen(w)) poly << *s;
    if (poly.size() < 2) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(0, 160, 255), 2));
    p.setBrush(QColor(0, 160, 255, 40));
    p.drawPolygon(poly);
    p.restore();
}

void ModelingTool::paintValues(QPainter& p, const viewport::ToolContext& ctx, const QString& caption) const {
    const QRectF bounds(0, 0, ctx.camera().viewportWidth(), ctx.camera().viewportHeight());
    const QPointF at = cursor_ ? *cursor_ : QPointF(bounds.width() / 2 - 80, bounds.height() - 80);
    paintValueBox(p, ctx.widget().palette(), bounds, at, caption, values_);
}

std::optional<geometry::Vec3> closestPointOnLine(const geometry::Ray3& ray, geometry::Vec3 origin, geometry::Vec3 axis) {
    // Minimise |origin + s*axis - (ray.origin + t*dir)|: standard closest points of two lines.
    const geometry::Vec3 d = ray.direction;
    const geometry::Vec3 w = origin - ray.origin;
    const double a = geometry::dot(axis, axis), b = geometry::dot(axis, d), c = geometry::dot(d, d);
    const double dd = geometry::dot(axis, w), e = geometry::dot(d, w);
    const double den = a * c - b * b;
    if (std::abs(den) < 1e-12 * a * c) return std::nullopt;
    const double s = (b * e - c * dd) / den;
    return origin + axis * s;
}

QString mmText(double v) { return QString::number(v, 'f', 1); }

} // namespace fos::app::gui
