// SPDX-License-Identifier: AGPL-3.0-only
#include "tool_draw_panel.hpp"

#include "fos/app/session.hpp"

#include <QCoreApplication>
#include <QKeyEvent>
#include <QPainter>

#include <cmath>

namespace fos::app::gui {

namespace {

double coord(geometry::Vec3 v, Axis a) { return a == Axis::X ? v.x : a == Axis::Y ? v.y : v.z; }
void setCoord(geometry::Vec3& v, Axis a, double value) { (a == Axis::X ? v.x : a == Axis::Y ? v.y : v.z) = value; }
QString axisLetter(Axis a) { return QString(QChar(a == Axis::X ? 'X' : a == Axis::Y ? 'Y' : 'Z')); }

std::vector<geometry::Vec3> rectangleCorners(const DrawPlane& plane, geometry::Vec3 a, geometry::Vec3 b) {
    const auto [u, v] = planeAxes(plane.axis);
    std::vector<geometry::Vec3> out(4, a);
    setCoord(out[1], u, coord(b, u));
    out[2] = b;
    setCoord(out[3], v, coord(b, v));
    for (auto& p : out) setCoord(p, plane.axis, plane.offset);
    return out;
}

QString orientationText(furniture::PanelOrientation o) {
    switch (o) {
    case furniture::PanelOrientation::Horizontal: return QCoreApplication::translate("fos::app::gui::PanelBetweenTool", "horizontal");
    case furniture::PanelOrientation::VerticalSide: return QCoreApplication::translate("fos::app::gui::PanelBetweenTool", "vertical side");
    case furniture::PanelOrientation::VerticalFront: return QCoreApplication::translate("fos::app::gui::PanelBetweenTool", "vertical front");
    }
    return {};
}

} // namespace

std::vector<geometry::Vec3> faceCorners(const PickedFace& face) {
    const DrawPlane plane{face.axis, face.offset, face.positive};
    return rectangleCorners(plane, face.rect.min, face.rect.max);
}

// --- DrawPanelTool ---------------------------------------------------------------------------

QString DrawPanelTool::hint() const {
    if (anchored_)
        return tr("Draw panel: drag or click the opposite corner, or type the size in the value box (e.g. 600x400 or "
                  "600 Tab 400) and press Enter; Esc cancels.");
    return tr("Draw panel: click a panel face (or the grid plane; Tab switches floor / front / side plane) and drag "
              "a rectangle. Thickness comes from the current material and grows away from the face.");
}

void DrawPanelTool::reset() {
    const bool was = anchored_ || values_.anyTyped();
    anchored_ = dragging_ = false;
    values_.clearTyped();
    if (was) emit hintChanged();
}

std::optional<std::pair<DrawPlane, PointSnap>> DrawPanelTool::track(viewport::ToolContext& ctx,
                                                                     const viewport::ToolMouseEvent& e) const {
    const project::Resolved* resolved = session_.resolved();
    if (!resolved) return std::nullopt;
    DrawPlane plane;
    std::optional<geometry::Vec3> raw;
    if (anchored_) {
        plane = plane_;
        raw = intersectAxisPlane(e.ray, plane.axis, plane.offset);
    } else if (const auto hit = ctx.pick(e.pos)) {
        if (const auto face = faceAt(*resolved, ctx.partId(hit->index), hit->point)) {
            plane = drawPlaneOnFace(*face);
            raw = hit->point;
            setCoord(*raw, plane.axis, plane.offset);
        }
    }
    if (!anchored_ && !raw) {
        plane = {gridPlane_, 0.0, true};
        raw = intersectAxisPlane(e.ray, gridPlane_, 0.0);
    }
    if (!raw) return std::nullopt;
    const auto snapped = snapPlanePoint(*raw, static_cast<int>(plane.axis), partSnapBoxes(*resolved),
                                        snapSettings(ctx, *raw, e.modifiers));
    return std::pair{plane, snapped};
}

bool DrawPanelTool::mousePress(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) {
    const auto t = track(ctx, e);
    if (!t) return true;
    if (anchored_) { // second click
        commit(t->second.point);
        ctx.update();
        return true;
    }
    plane_ = t->first;
    anchor_ = current_ = t->second.point;
    noteCursor(e.pos);
    {
        const auto [u, v] = planeAxes(plane_.axis);
        values_.define({{axisLetter(u), ValueKind::Length, 0, {}}, {axisLetter(v), ValueKind::Length, 0, {}}});
    }
    anchored_ = dragging_ = true;
    pressPos_ = e.pos;
    emit hintChanged();
    ctx.update();
    return true;
}

bool DrawPanelTool::mouseMove(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) {
    noteCursor(e.pos);
    const auto t = track(ctx, e);
    if (t) {
        hover_ = t->second;
        if (anchored_) {
            current_ = t->second.point;
            const auto [u, v] = planeAxes(plane_.axis);
            values_.setLive(0, std::abs(coord(current_, u) - coord(anchor_, u)));
            values_.setLive(1, std::abs(coord(current_, v) - coord(anchor_, v)));
        }
        hoverFace_.reset();
        if (!anchored_ && session_.resolved())
            if (const auto hit = ctx.pick(e.pos)) hoverFace_ = faceAt(*session_.resolved(), ctx.partId(hit->index), hit->point);
    } else {
        hover_.reset();
    }
    ctx.update();
    return true;
}

bool DrawPanelTool::mouseRelease(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) {
    if (!anchored_ || !dragging_) return true;
    dragging_ = false;
    const QPointF d = e.pos - pressPos_;
    if (std::hypot(d.x(), d.y()) >= 4) {
        commit(current_);
        ctx.update();
    }
    return true;
}

bool DrawPanelTool::keyPress(viewport::ToolContext& ctx, QKeyEvent& e) {
    const int k = e.key();
    if (k == Qt::Key_Escape) {
        if (!anchored_ && !values_.anyTyped()) return false;
        reset();
        ctx.update();
        return true;
    }
    if (k == Qt::Key_Tab && !anchored_) {
        gridPlane_ = gridPlane_ == Axis::Z ? Axis::Y : gridPlane_ == Axis::Y ? Axis::X : Axis::Z;
        report(gridPlane_ == Axis::Z   ? tr("Grid plane: floor (Z = 0)")
               : gridPlane_ == Axis::Y ? tr("Grid plane: front (Y = 0)")
                                       : tr("Grid plane: side (X = 0)"));
        return true;
    }
    if ((k == Qt::Key_Return || k == Qt::Key_Enter) && anchored_ && values_.anyTyped()) {
        const auto size = values_.values();
        if (!size) {
            reportError(size.error());
            values_.clearTyped();
        } else if (!(size.value()[0] > 0) || !(size.value()[1] > 0)) {
            report(tr("Both sides of the panel must be greater than 0 mm (now %1 x %2 mm).")
                       .arg(mmText(size.value()[0]), mmText(size.value()[1])));
        } else {
            commit(typedRectangleCorner(plane_, anchor_, current_, size.value()[0], size.value()[1]));
        }
        emit hintChanged();
        ctx.update();
        return true;
    }
    if (anchored_ && feedEntry(e, true)) {
        ctx.update();
        return true;
    }
    return false;
}

void DrawPanelTool::commit(geometry::Vec3 corner) {
    const auto panel = planRectanglePanel(session_.project(), plane_, anchor_, corner, settings_.materialId);
    if (!panel) {
        reportError(panel.error());
    } else if (const auto id = applyRectanglePanel(session_, panel.value()); !id) {
        reportError(id.error());
    } else {
        report(tr("Drew panel %1: %2 x %3 x %4 mm")
                   .arg(QString::fromStdString(id.value()), mmText(panel.value().request.length),
                        mmText(panel.value().request.width), mmText(panel.value().plan.thickness)));
    }
    reset();
}

void DrawPanelTool::paintOverlay(viewport::ToolContext& ctx, QPainter& p) {
    if (!anchored_ && !hoverFace_ && hover_) {
        // On the grid plane: show WHICH plane (floor / front / side) a click will draw on, as a
        // tinted 1 m patch with 100 mm lines around the cursor (Tab switches it).
        const auto [u, v] = planeAxes(gridPlane_);
        const geometry::Vec3 c = hover_->point;
        const double cu = std::round(coord(c, u) / 100) * 100, cv = std::round(coord(c, v) / 100) * 100;
        auto at = [&](double du, double dv) {
            geometry::Vec3 w = c;
            setCoord(w, u, cu + du);
            setCoord(w, v, cv + dv);
            setCoord(w, gridPlane_, 0.0);
            return ctx.toScreen(w);
        };
        p.save();
        const QColor tint = gridPlane_ == Axis::Z ? QColor(40, 90, 230) : gridPlane_ == Axis::Y ? QColor(40, 170, 40)
                                                                                                : QColor(220, 40, 40);
        QPolygonF patch;
        for (const auto& [du, dv] : {std::pair{-500.0, -500.0}, {500.0, -500.0}, {500.0, 500.0}, {-500.0, 500.0}})
            if (const auto s = at(du, dv)) patch << *s;
        if (patch.size() == 4) {
            QColor fill = tint;
            fill.setAlpha(28);
            p.setBrush(fill);
            QColor line = tint;
            line.setAlpha(90);
            p.setPen(QPen(line, 1));
            p.drawPolygon(patch);
            for (double d = -400; d <= 400; d += 100) {
                const auto a1 = at(d, -500), b1 = at(d, 500), a2 = at(-500, d), b2 = at(500, d);
                if (a1 && b1) p.drawLine(*a1, *b1);
                if (a2 && b2) p.drawLine(*a2, *b2);
            }
        }
        p.restore();
        if (const auto s = ctx.toScreen(c))
            paintLabel(p, *s + QPointF(0, 18),
                       gridPlane_ == Axis::Z   ? tr("Floor plane (Z = 0), Tab: front plane")
                       : gridPlane_ == Axis::Y ? tr("Front plane (Y = 0), Tab: side plane")
                                               : tr("Side plane (X = 0), Tab: floor plane"));
    }
    if (!anchored_ && hoverFace_) {
        p.save();
        p.setPen(QPen(QColor(0, 160, 255, 160), 1, Qt::DotLine));
        QPolygonF poly;
        for (const auto& w : faceCorners(*hoverFace_))
            if (const auto s = ctx.toScreen(w)) poly << *s;
        p.drawPolygon(poly);
        p.restore();
    }
    if (anchored_) {
        paintPolygon(p, ctx, rectangleCorners(plane_, anchor_, current_));
        const auto [u, v] = planeAxes(plane_.axis);
        const double du = std::abs(coord(current_, u) - coord(anchor_, u));
        const double dv = std::abs(coord(current_, v) - coord(anchor_, v));
        if (const auto s = ctx.toScreen(current_)) {
            QString text = mmText(du) + QStringLiteral(" x ") + mmText(dv) + tr(" mm");
            if (hover_)
                if (const QString t = snapTypeText(hover_->type); !t.isEmpty()) text += QStringLiteral("  |  ") + t;
            paintLabel(p, *s, text);
        }
        paintValues(p, ctx, tr("Size"));
    }
    if (hover_)
        if (const auto s = ctx.toScreen(hover_->point)) {
            paintSnapMarker(p, *s, hover_->type);
            if (!anchored_) paintLabel(p, *s, snapTypeText(hover_->type));
        }
}

// --- PanelBetweenTool ------------------------------------------------------------------------

QString PanelBetweenTool::hint() const {
    const QString o = orientation_ ? orientationText(*orientation_) : tr("automatic");
    if (!first_)
        return tr("Panel between: click the first of two facing faces (Tab: orientation, now %1).").arg(o);
    return tr("Panel between: click the facing face of the other item; the panel is centred on that click "
              "(Tab: orientation, now %1). Esc cancels.")
        .arg(o);
}

void PanelBetweenTool::reset() {
    const bool was = first_.has_value();
    first_.reset();
    hover_.reset();
    if (was) emit hintChanged();
}

bool PanelBetweenTool::mousePress(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) {
    const project::Resolved* resolved = session_.resolved();
    const auto hit = ctx.pick(e.pos);
    if (!resolved || !hit) return true;
    const auto face = faceAt(*resolved, ctx.partId(hit->index), hit->point);
    if (!face) {
        report(tr("This face is not square to the project axes."));
        return true;
    }
    if (!first_) {
        first_ = face;
        emit hintChanged();
        ctx.update();
        return true;
    }
    const auto request = panelBetweenRequest(session_.project(), *resolved, *first_, *face, hit->point,
                                             settings_.materialId, orientation_,
                                             settings_.snap && !(e.modifiers & Qt::AltModifier) ? settings_.grid : 0.0);
    if (!request) {
        reportError(request.error());
    } else if (const auto id = applyAddPanel(session_, request.value()); !id) {
        reportError(id.error());
    } else {
        report(tr("Added panel %1 between the two faces").arg(QString::fromStdString(id.value())));
    }
    reset();
    ctx.update();
    return true;
}

bool PanelBetweenTool::mouseMove(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) {
    hover_.reset();
    if (session_.resolved())
        if (const auto hit = ctx.pick(e.pos)) hover_ = faceAt(*session_.resolved(), ctx.partId(hit->index), hit->point);
    ctx.update();
    return true;
}

bool PanelBetweenTool::keyPress(viewport::ToolContext& ctx, QKeyEvent& e) {
    if (e.key() == Qt::Key_Escape) {
        if (!first_) return false;
        reset();
        ctx.update();
        return true;
    }
    if (e.key() == Qt::Key_Tab) {
        using O = furniture::PanelOrientation;
        orientation_ = !orientation_                   ? std::optional<O>(O::Horizontal)
                       : *orientation_ == O::Horizontal ? std::optional<O>(O::VerticalSide)
                       : *orientation_ == O::VerticalSide ? std::optional<O>(O::VerticalFront)
                                                          : std::nullopt;
        emit hintChanged();
        return true;
    }
    return false;
}

void PanelBetweenTool::paintOverlay(viewport::ToolContext& ctx, QPainter& p) {
    if (first_) paintPolygon(p, ctx, faceCorners(*first_));
    if (hover_) {
        p.save();
        p.setPen(QPen(QColor(0, 160, 255), 1, Qt::DashLine));
        QPolygonF poly;
        for (const auto& w : faceCorners(*hover_))
            if (const auto s = ctx.toScreen(w)) poly << *s;
        p.drawPolygon(poly);
        p.restore();
    }
}

} // namespace fos::app::gui
