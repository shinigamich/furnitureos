// SPDX-License-Identifier: AGPL-3.0-only
#include "tool_push_pull.hpp"

#include "tool_draw_panel.hpp"

#include "fos/app/session.hpp"

#include <QKeyEvent>
#include <QPainter>

#include <cmath>

namespace fos::app::gui {

QString PushPullTool::hint() const {
    if (target_)
        return tr("Push/pull: release or click at the new position, or type the change in mm (negative pushes in; "
                  "Tab: the new size) and press Enter; Esc cancels.");
    if (!hoverProblem_.isEmpty()) return tr("Push/pull: %1").arg(hoverProblem_);
    return tr("Push/pull: drag an end or edge face of a free panel along its normal. Alt turns snapping off.");
}

void PushPullTool::reset() {
    const bool was = target_.has_value() || values_.anyTyped();
    face_.reset();
    target_.reset();
    dragging_ = false;
    distance_ = 0;
    snap_ = {};
    targets_.clear();
    values_.clearTyped();
    if (was) emit hintChanged();
}

bool PushPullTool::mousePress(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) {
    if (target_) { // second click
        mouseMove(ctx, e);
        commit(distance_);
        ctx.update();
        return true;
    }
    const project::Resolved* resolved = session_.resolved();
    const auto hit = ctx.pick(e.pos);
    if (!resolved || !hit) return false;
    const auto face = faceAt(*resolved, ctx.partId(hit->index), hit->point);
    if (!face) return true;
    const auto t = pushPullTarget(session_.project(), *face);
    if (!t) {
        reportError(t.error());
        return true;
    }
    face_ = face;
    target_ = t.value();
    values_.define({{tr("Change"), ValueKind::Length, 0, {}},
                    {resizeLabel(target_->parameter), ValueKind::Length, target_->value, {}}});
    noteCursor(e.pos);
    base_ = hit->point;
    distance_ = 0;
    dragging_ = true;
    pressPos_ = e.pos;
    targets_ = partSnapBoxes(*resolved, {face->itemId});
    emit hintChanged();
    return true;
}

bool PushPullTool::mouseMove(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) {
    noteCursor(e.pos);
    if (!target_) {
        hover_.reset();
        QString problem;
        if (session_.resolved())
            if (const auto hit = ctx.pick(e.pos)) {
                hover_ = faceAt(*session_.resolved(), ctx.partId(hit->index), hit->point);
                if (hover_)
                    if (const auto t = pushPullTarget(session_.project(), *hover_); !t)
                        problem = QString::fromStdString(t.error().message);
            }
        if (problem != hoverProblem_) {
            hoverProblem_ = problem;
            emit hintChanged();
        }
        ctx.update();
        return true;
    }
    const geometry::Vec3 n = target_->normal;
    if (const auto p = closestPointOnLine(e.ray, base_, n)) {
        const double raw = geometry::dot(*p - base_, n);
        // Snap the moved face (a flat box) along the normal axis only.
        std::array<bool, 3> free{std::abs(n.x) > 0.5, std::abs(n.y) > 0.5, std::abs(n.z) > 0.5};
        snap_ = snapMoveDelta(face_->rect, n * raw, targets_, snapSettings(ctx, *p, e.modifiers), free);
        distance_ = geometry::dot(snap_.delta, n);
        values_.setLive(0, distance_);
        values_.setLive(1, target_->value + distance_);
    }
    ctx.update();
    return true;
}

bool PushPullTool::mouseRelease(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) {
    if (!target_ || !dragging_) return target_.has_value();
    dragging_ = false;
    const QPointF d = e.pos - pressPos_;
    if (std::hypot(d.x(), d.y()) >= 4) {
        mouseMove(ctx, e);
        commit(distance_);
        ctx.update();
    }
    return true;
}

bool PushPullTool::keyPress(viewport::ToolContext& ctx, QKeyEvent& e) {
    const int k = e.key();
    if (k == Qt::Key_Escape) {
        if (!target_ && !values_.anyTyped()) return false;
        reset();
        ctx.update();
        return true;
    }
    if ((k == Qt::Key_Return || k == Qt::Key_Enter) && target_ && values_.anyTyped()) {
        const auto v = values_.typedValues();
        if (!v) {
            reportError(v.error());
            values_.clearTyped();
            emit hintChanged();
        } else {
            // A typed new size wins over the change (size - current value).
            const auto& typed = v.value();
            commit(typed[1] ? *typed[1] - target_->value : typed[0].value_or(distance_));
        }
        ctx.update();
        return true;
    }
    if (target_ && feedEntry(e, false)) {
        ctx.update();
        return true;
    }
    return false;
}

void PushPullTool::commit(double distance) {
    if (!target_) return;
    if (std::abs(distance) < 1e-9) {
        reset();
        return;
    }
    const auto c = pushPullCommand(session_.project(), *target_, distance);
    const auto r = c ? session_.execute(c.value()) : core::Result<void>(c.error());
    if (!r) reportError(r.error());
    else
        report(tr("%1 is now %2 mm (%3%4 mm)")
                   .arg(resizeLabel(target_->parameter), mmText(target_->value + distance),
                        distance > 0 ? QStringLiteral("+") : QString(), mmText(distance)));
    reset();
}

void PushPullTool::paintOverlay(viewport::ToolContext& ctx, QPainter& p) {
    if (!target_) {
        if (hover_ && hoverProblem_.isEmpty()) paintPolygon(p, ctx, faceCorners(*hover_));
        return;
    }
    PickedFace moved = *face_;
    const geometry::Vec3 d = target_->normal * distance_;
    moved.rect = {face_->rect.min + d, face_->rect.max + d};
    moved.offset += distance_ * (face_->positive ? 1.0 : -1.0);
    paintPolygon(p, ctx, faceCorners(moved));
    if (const auto s = ctx.toScreen(moved.rect.center())) {
        QString text = resizeLabel(target_->parameter) + QStringLiteral(" ") + mmText(target_->value + distance_) +
                       QStringLiteral(" (") + (distance_ >= 0 ? QStringLiteral("+") : QString()) + mmText(distance_) +
                       QStringLiteral(")");
        if (const QString t = snapTypeText(snap_.type); !t.isEmpty()) text += QStringLiteral("  |  ") + t;
        paintSnapMarker(p, *s, snap_.type);
        paintLabel(p, *s, text);
    }
    paintValues(p, ctx, tr("Push/pull"));
}

} // namespace fos::app::gui
