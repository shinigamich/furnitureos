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

namespace {

QString planeName(Axis a) {
    return a == Axis::Z   ? QCoreApplication::translate("fos::app::gui::DrawPanelTool", "floor")
           : a == Axis::Y ? QCoreApplication::translate("fos::app::gui::DrawPanelTool", "front")
                          : QCoreApplication::translate("fos::app::gui::DrawPanelTool", "side");
}

QColor planeTint(Axis a) {
    return a == Axis::Z ? QColor(40, 90, 230) : a == Axis::Y ? QColor(40, 170, 40) : QColor(220, 40, 40);
}

/// Axis the ray runs most along (the plane facing the viewer best).
Axis dominantAxis(geometry::Vec3 d) {
    const double x = std::abs(d.x), y = std::abs(d.y), z = std::abs(d.z);
    return z >= x && z >= y ? Axis::Z : y >= x ? Axis::Y : Axis::X;
}

} // namespace

QString DrawPanelTool::hint() const {
    if (anchored_)
        return tr("Draw panel: drag or click the opposite corner, or type the size in the value box (e.g. 600x400 or "
                  "600 Tab 400) and press Enter; Space flips the thickness side; Esc cancels.");
    return tr("Draw panel: click a panel face or the floor and drag a rectangle. Tab turns the plane (floor / front / "
              "side) through the point under the cursor, Space flips the side the thickness grows to.");
}

void DrawPanelTool::activated(viewport::ToolContext&) {
    planeOverride_.reset();
    flip_ = false;
}

void DrawPanelTool::reset() {
    const bool was = anchored_ || values_.anyTyped();
    anchored_ = dragging_ = false;
    values_.clearTyped();
    if (was) emit hintChanged();
}

std::optional<DrawPanelTool::Track> DrawPanelTool::track(viewport::ToolContext& ctx,
                                                         const viewport::ToolMouseEvent& e) const {
    const project::Resolved* resolved = session_.resolved();
    if (!resolved) return std::nullopt;
    const auto boxes = partSnapBoxes(*resolved);
    if (anchored_) {
        const auto raw = intersectAxisPlane(e.ray, plane_.axis, plane_.offset);
        if (!raw) return std::nullopt;
        const auto snapped = snapPlanePoint(*raw, static_cast<int>(plane_.axis), boxes,
                                            snapSettings(ctx, *raw, e.modifiers));
        return Track{plane_, snapped, std::nullopt, plane_.axis};
    }
    // The surface under the cursor (a face, else the floor) gives the point; the plane goes
    // through it with the face's normal, or the one chosen with Tab.
    Track t;
    std::optional<geometry::Vec3> raw;
    if (const auto pick = pickFace(ctx, e.pos)) {
        t.face = pick->face;
        t.base = pick->face.axis;
        raw = pick->point;
        setCoord(*raw, t.base, pick->face.offset);
    } else if (const auto floor = intersectAxisPlane(e.ray, Axis::Z, 0.0)) {
        t.base = Axis::Z;
        raw = floor;
    } else { // looking level or up: the plane facing the viewer through the origin
        t.base = planeOverride_.value_or(dominantAxis(e.ray.direction));
        raw = intersectAxisPlane(e.ray, t.base, 0.0);
    }
    if (!raw) return std::nullopt;
    t.snap = snapPlanePoint(*raw, static_cast<int>(t.base), boxes, snapSettings(ctx, *raw, e.modifiers));
    t.plane = drawPlaneThrough(t.snap.point, planeOverride_.value_or(t.base), t.face ? &*t.face : nullptr, flip_);
    return t;
}

bool DrawPanelTool::beginAt(const geometry::Ray3& ray, const std::string& partId) {
    const project::Resolved* resolved = session_.resolved();
    if (!resolved) return false;
    const auto start = drawStartFromRay(*resolved, ray, partId, settings_.snap ? settings_.grid : 0.0);
    if (!start) return false;
    anchor(start->first, start->second);
    dragging_ = false; // click-click: the next click (or typed size) sets the opposite corner
    return true;
}

void DrawPanelTool::anchor(const DrawPlane& plane, geometry::Vec3 point) {
    plane_ = plane;
    anchor_ = current_ = point;
    const auto [u, v] = planeAxes(plane_.axis);
    values_.define({{axisLetter(u), ValueKind::Length, 0, {}}, {axisLetter(v), ValueKind::Length, 0, {}}});
    anchored_ = true;
    hoverTrack_.reset();
    emit hintChanged();
}

bool DrawPanelTool::mousePress(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) {
    const auto t = track(ctx, e);
    if (!t) return true;
    if (anchored_) { // second click
        commit(t->snap.point);
        ctx.update();
        return true;
    }
    noteCursor(e.pos);
    anchor(t->plane, t->snap.point);
    dragging_ = true;
    pressPos_ = e.pos;
    ctx.update();
    return true;
}

bool DrawPanelTool::mouseMove(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) {
    noteCursor(e.pos);
    const auto t = track(ctx, e);
    hoverTrack_.reset();
    if (t) {
        hover_ = t->snap;
        if (anchored_) {
            current_ = t->snap.point;
            const auto [u, v] = planeAxes(plane_.axis);
            values_.setLive(0, std::abs(coord(current_, u) - coord(anchor_, u)));
            values_.setLive(1, std::abs(coord(current_, v) - coord(anchor_, v)));
        } else {
            hoverTrack_ = t;
            hoverBase_ = t->base;
        }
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
        // Turn the plane about the point under the cursor: floor -> front -> side -> back to
        // the plane of the surface under the cursor.
        const Axis current = planeOverride_.value_or(hoverBase_);
        const Axis next = nextDrawAxis(current);
        planeOverride_ = next == hoverBase_ ? std::nullopt : std::optional<Axis>(next);
        report(tr("Drawing plane: %1 (%2), through the point under the cursor")
                   .arg(planeName(next), axisLetter(next)));
        if (hoverTrack_) { // re-aim at once (no mouse move needed)
            hoverTrack_->plane = drawPlaneThrough(hoverTrack_->snap.point, next,
                                                  hoverTrack_->face ? &*hoverTrack_->face : nullptr, flip_);
        }
        ctx.update();
        return true;
    }
    if (k == Qt::Key_Space && !values_.anyTyped()) {
        flip_ = !flip_;
        if (anchored_) plane_.growPositive = !plane_.growPositive;
        if (hoverTrack_) hoverTrack_->plane.growPositive = !hoverTrack_->plane.growPositive;
        const DrawPlane& shown = anchored_ ? plane_ : hoverTrack_ ? hoverTrack_->plane : plane_;
        report(tr("The thickness grows towards %1%2").arg(shown.growPositive ? QStringLiteral("+") : QStringLiteral("-"),
                                                          axisLetter(shown.axis)));
        ctx.update();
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

void DrawPanelTool::paintPlaneMarker(viewport::ToolContext& ctx, QPainter& p, const Track& t) const {
    const DrawPlane& plane = t.plane;
    const geometry::Vec3 c = t.snap.point;
    const bool acrossFace = !t.face || t.face->axis != plane.axis;
    if (acrossFace) {
        // A tinted 1 m patch with 100 mm lines around the point: WHICH plane a click draws on.
        const auto [u, v] = planeAxes(plane.axis);
        auto at = [&](double du, double dv) {
            geometry::Vec3 w = c;
            setCoord(w, u, coord(c, u) + du);
            setCoord(w, v, coord(c, v) + dv);
            return ctx.toScreen(w);
        };
        p.save();
        const QColor tint = planeTint(plane.axis);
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
    }
    // The side the thickness grows to: an arrow from the point along the plane normal.
    if (const auto s = ctx.toScreen(c)) {
        geometry::Vec3 tip = c;
        setCoord(tip, plane.axis, coord(c, plane.axis) + (plane.growPositive ? 1 : -1) * 40 * mmPerPixel(ctx, c));
        if (const auto e = ctx.toScreen(tip)) {
            p.save();
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(planeTint(plane.axis), 2));
            p.drawLine(*s, *e);
            p.setBrush(planeTint(plane.axis));
            p.drawEllipse(*e, 3, 3);
            p.restore();
        }
        const QString where = tr("%1 plane %2 = %3").arg(planeName(plane.axis), axisLetter(plane.axis), mmText(plane.offset));
        const QString next = planeName(nextDrawAxis(plane.axis));
        paintLabel(p, *s + QPointF(0, 18),
                   acrossFace ? tr("%1 · Tab: %2 plane · Space: flip").arg(where, next)
                              : tr("On the face (%1) · Tab: %2 plane").arg(where, next));
    }
}

void DrawPanelTool::paintOverlay(viewport::ToolContext& ctx, QPainter& p) {
    if (!anchored_ && hoverTrack_) {
        if (hoverTrack_->face) paintFaceHighlight(p, ctx, *hoverTrack_->face);
        paintPlaneMarker(ctx, p, *hoverTrack_);
    }
    if (anchored_) {
        // Preview of the panel itself (thickness on the chosen side), else the bare rectangle.
        const auto panel = planRectanglePanel(session_.project(), plane_, anchor_, current_, settings_.materialId);
        if (panel) {
            const auto& plan = panel.value().plan;
            paintBox(p, ctx, {plan.minCorner, plan.minCorner + plan.size});
        } else {
            paintPolygon(p, ctx, rectangleCorners(plane_, anchor_, current_));
        }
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
    if (!resolved) return true;
    const auto pick = facingPick(ctx, e.pos);
    if (!pick) {
        if (ctx.pick(e.pos)) report(tr("This face is not square to the project axes."));
        return true;
    }
    const std::optional<PickedFace> face = pick->face;
    if (!first_) {
        first_ = face;
        emit hintChanged();
        ctx.update();
        return true;
    }
    const auto request = panelBetweenRequest(session_.project(), *resolved, *first_, *face, pick->point,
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
    if (const auto pick = facingPick(ctx, e.pos)) hover_ = pick->face;
    ctx.update();
    return true;
}

std::optional<FacePick> PanelBetweenTool::facingPick(viewport::ToolContext& ctx, QPointF pos) const {
    // The gap is between big faces: the surface under the cursor first; a nearby edge face
    // (6 px tolerance) only when nothing usable is hit or, for the second click, when it is the
    // one parallel to the first face.
    std::optional<FacePick> direct;
    if (session_.resolved())
        if (const auto hit = ctx.pick(pos))
            if (const auto f = faceAt(*session_.resolved(), ctx.partId(hit->index), hit->point))
                direct = FacePick{*f, hit->point};
    const bool directFits = direct && (!first_ || direct->face.axis == first_->axis);
    if (directFits) return direct;
    const auto tolerant = pickFace(ctx, pos);
    if (tolerant && (!first_ || tolerant->face.axis == first_->axis)) return tolerant;
    return direct ? direct : tolerant;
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
    if (hover_) paintFaceHighlight(p, ctx, *hover_);
}

} // namespace fos::app::gui
