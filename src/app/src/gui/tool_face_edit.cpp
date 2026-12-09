// SPDX-License-Identifier: AGPL-3.0-only
#include "tool_face_edit.hpp"

#include "tool_draw_panel.hpp"

#include "fos/app/resize.hpp"
#include "fos/app/session.hpp"
#include "fos/project/explode.hpp"

#include <QKeyEvent>
#include <QPainter>

#include <cmath>

namespace fos::app::gui {

QString FaceEditTool::hint() const {
    if (edit_)
        return edit_->kind == FaceEditKind::Resize
                   ? tr("Edges: release or click at the new position, or type the change in mm (negative pushes in; "
                        "Tab: the new size) and press Enter; Esc cancels.")
                   : tr("Edges: release or click at the new position, or type the distance in mm along the face "
                        "normal and press Enter; Esc cancels.");
    if (!hoverText_.isEmpty()) return tr("Edges: %1").arg(hoverText_);
    return tr("Edges: point at a face or edge of a part. Drag an edge to resize the panel, a face to move it along its "
              "normal (Shift: move by an edge); click, then type a value. Tab: next selection mode.");
}

void FaceEditTool::reset() {
    const bool was = edit_.has_value() || values_.anyTyped();
    face_.reset();
    edit_.reset();
    dragging_ = false;
    distance_ = 0;
    snap_ = {};
    targets_.clear();
    values_.clearTyped();
    if (was) emit hintChanged();
}

bool FaceEditTool::mousePress(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) {
    if (e.button != Qt::LeftButton) return false;
    if (edit_) { // second click
        mouseMove(ctx, e);
        commit(distance_);
        ctx.update();
        return true;
    }
    const project::Resolved* resolved = session_.resolved();
    if (!resolved) return false;
    const auto pick = pickFace(ctx, e.pos);
    if (!pick) return false; // empty space: the Select behaviour (box select / clear)
    const PickedFace face = pick->face;
    if (project::canExplode(session_.project(), face.itemId)) {
        session_.selectPart(face.partId);
        emit convertRequested(QString::fromStdString(face.itemId));
        return true;
    }
    if (session_.selection().itemId != face.itemId || session_.selection().partIds != std::vector<std::string>{face.partId})
        session_.setSelection(Selection{face.itemId, {face.partId}});
    const auto t = faceEditTarget(session_.project(), face, e.modifiers.testFlag(Qt::ShiftModifier));
    if (!t) {
        reportError(t.error());
        return true;
    }
    face_ = face;
    edit_ = t.value();
    if (edit_->kind == FaceEditKind::Resize)
        values_.define({{tr("Change"), ValueKind::Length, 0, {}},
                        {resizeLabel(edit_->resize->parameter), ValueKind::Length, edit_->value, {}}});
    else
        values_.define({{tr("Distance"), ValueKind::Length, 0, {}}});
    noteCursor(e.pos);
    base_ = pick->point;
    distance_ = 0;
    dragging_ = true;
    pressPos_ = e.pos;
    targets_ = partSnapBoxes(*resolved, {face.itemId});
    emit hintChanged();
    return true;
}

bool FaceEditTool::mouseMove(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) {
    noteCursor(e.pos);
    if (!edit_) {
        hover_.reset();
        QString text;
        if (const auto pick = pickFace(ctx, e.pos); pick && session_.resolved()) {
            hover_ = pick->face;
            text = faceDescription(*session_.resolved(), *hover_);
            if (project::canExplode(session_.project(), hover_->itemId))
                text += tr(" — part of a template cabinet: click to convert it to panels");
        }
        if (text != hoverText_) {
            hoverText_ = text;
            emit hintChanged();
        }
        ctx.update();
        return hover_.has_value();
    }
    const geometry::Vec3 n = edit_->normal;
    if (const auto p = closestPointOnLine(e.ray, base_, n)) {
        const double raw = geometry::dot(*p - base_, n);
        std::array<bool, 3> free{std::abs(n.x) > 0.5, std::abs(n.y) > 0.5, std::abs(n.z) > 0.5};
        // Resize snaps the moved face, a move snaps the whole panel.
        const geometry::Aabb& moving = edit_->kind == FaceEditKind::Resize ? face_->rect : face_->partBox;
        snap_ = snapMoveDelta(moving, n * raw, targets_, snapSettings(ctx, *p, e.modifiers), free);
        distance_ = geometry::dot(snap_.delta, n);
        values_.setLive(0, distance_);
        if (edit_->kind == FaceEditKind::Resize) values_.setLive(1, edit_->value + distance_);
    }
    ctx.update();
    return true;
}

bool FaceEditTool::mouseRelease(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) {
    if (!edit_ || !dragging_) return edit_.has_value();
    dragging_ = false;
    const QPointF d = e.pos - pressPos_;
    if (std::hypot(d.x(), d.y()) >= 4) {
        mouseMove(ctx, e);
        commit(distance_);
        ctx.update();
    }
    return true;
}

bool FaceEditTool::keyPress(viewport::ToolContext& ctx, QKeyEvent& e) {
    const int k = e.key();
    if (k == Qt::Key_Escape) {
        if (!edit_ && !values_.anyTyped()) return false;
        reset();
        ctx.update();
        return true;
    }
    if ((k == Qt::Key_Return || k == Qt::Key_Enter) && edit_ && values_.anyTyped()) {
        const auto v = values_.typedValues();
        if (!v) {
            reportError(v.error());
            values_.clearTyped();
            emit hintChanged();
        } else {
            const auto& typed = v.value();
            if (edit_->kind == FaceEditKind::Resize && typed.size() > 1 && typed[1])
                commit(*typed[1] - edit_->value); // a typed new size wins over the change
            else
                commit(typed[0].value_or(distance_));
        }
        ctx.update();
        return true;
    }
    if (edit_ && feedEntry(e, false)) {
        ctx.update();
        return true;
    }
    return false;
}

void FaceEditTool::commit(double distance) {
    if (!edit_) return;
    if (std::abs(distance) < 1e-9) {
        reset();
        return;
    }
    const FaceEdit edit = *edit_;
    const auto c = faceEditCommand(session_.project(), edit, distance);
    const auto r = c ? session_.execute(c.value()) : core::Result<void>(c.error());
    reset();
    if (!r) {
        reportError(r.error());
        return;
    }
    session_.setSelection(Selection{edit.itemId, {edit.partId}});
    const QString sign = distance > 0 ? QStringLiteral("+") : QString();
    if (edit.kind == FaceEditKind::Resize)
        report(tr("%1 is now %2 mm (%3%4 mm)")
                   .arg(resizeLabel(edit.resize->parameter), mmText(edit.value + distance), sign, mmText(distance)));
    else
        report(tr("Moved %1%2 mm along the face normal").arg(sign, mmText(distance)));
}

void FaceEditTool::paintOverlay(viewport::ToolContext& ctx, QPainter& p) {
    if (!edit_) {
        if (!hover_) return;
        const bool locked = project::canExplode(session_.project(), hover_->itemId);
        paintFaceHighlight(p, ctx, *hover_, locked ? QColor(230, 140, 0) : QColor(0, 140, 255));
        if (const auto s = ctx.toScreen(hover_->rect.center()); s && !hoverText_.isEmpty()) paintLabel(p, *s, hoverText_);
        return;
    }
    const geometry::Vec3 d = edit_->normal * distance_;
    if (edit_->kind == FaceEditKind::Resize) {
        PickedFace moved = *face_;
        moved.rect = {face_->rect.min + d, face_->rect.max + d};
        moved.offset += distance_ * (face_->positive ? 1.0 : -1.0);
        paintPolygon(p, ctx, faceCorners(moved));
    } else {
        paintBox(p, ctx, {face_->partBox.min + d, face_->partBox.max + d});
    }
    if (const auto s = ctx.toScreen(face_->rect.center() + d)) {
        QString text = edit_->kind == FaceEditKind::Resize
                           ? resizeLabel(edit_->resize->parameter) + QStringLiteral(" ") +
                                 mmText(edit_->value + distance_) + QStringLiteral(" (")
                           : tr("Move") + QStringLiteral(" (");
        text += (distance_ >= 0 ? QStringLiteral("+") : QString()) + mmText(distance_) + QStringLiteral(")");
        if (const QString t = snapTypeText(snap_.type); !t.isEmpty()) text += QStringLiteral("  |  ") + t;
        paintSnapMarker(p, *s, snap_.type);
        paintLabel(p, *s, text);
    }
    paintValues(p, ctx, edit_->kind == FaceEditKind::Resize ? tr("Push/pull") : tr("Move panel"));
}

} // namespace fos::app::gui
