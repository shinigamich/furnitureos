// SPDX-License-Identifier: AGPL-3.0-only
#include "tool_rotate.hpp"

#include "fos/app/session.hpp"
#include "fos/app/tools3d_edit.hpp"

#include <QKeyEvent>
#include <QPainter>

namespace fos::app::gui {

namespace {
QChar axisLetter(Axis a) { return QChar(a == Axis::X ? 'X' : a == Axis::Y ? 'Y' : 'Z'); }
} // namespace

QString RotateTool::hint() const {
    if (pickingPivot_) return tr("Rotate: click the pivot point (snaps to corners and midpoints); Esc cancels.");
    const QString pivot = pivot_ ? tr("the picked pivot (C clears it)") : tr("the selection centre");
    return tr("Rotate about %1 through %2: click the selection for +90°, Shift+click for -90°, or type an angle "
              "and press Enter. X/Y/Z choose the axis, P picks a pivot.")
        .arg(axisLetter(axis_))
        .arg(pivot);
}

void RotateTool::reset() {
    const bool was = pickingPivot_ || !entry_.empty();
    pickingPivot_ = false;
    hover_.reset();
    entry_.clear();
    if (was) emit hintChanged();
}

void RotateTool::rotate(double degrees) {
    const auto items = selectedItems();
    if (items.empty() || !session_.resolved()) {
        report(tr("Select the items to rotate first."));
        return;
    }
    const auto c = rotateItemsAboutCommand(session_.project(), *session_.resolved(), items, axis_, degrees, pivot_);
    const auto r = c ? session_.execute(c.value()) : core::Result<void>(c.error());
    if (!r) reportError(r.error());
    else report(tr("Rotated %1 item(s) by %2° about %3").arg(items.size()).arg(degrees).arg(axisLetter(axis_)));
}

bool RotateTool::mousePress(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) {
    if (pickingPivot_) {
        if (const auto s = ctx.snap(e.pos)) {
            pivot_ = s->point;
            pickingPivot_ = false;
            emit hintChanged();
            ctx.update();
        }
        return true;
    }
    const auto hit = ctx.pick(e.pos);
    if (!hit) return false;
    const std::string item = itemOfPart(ctx, hit->index);
    const auto sel = selectedItems();
    if (std::find(sel.begin(), sel.end(), item) == sel.end()) {
        session_.selectItem(item); // first click selects, the next one rotates
        return true;
    }
    rotate(e.modifiers & Qt::ShiftModifier ? -90.0 : 90.0);
    return true;
}

bool RotateTool::mouseMove(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) {
    if (!pickingPivot_) return false;
    hover_ = ctx.snap(e.pos);
    ctx.update();
    return true;
}

bool RotateTool::keyPress(viewport::ToolContext& ctx, QKeyEvent& e) {
    const int k = e.key();
    const bool plain = !(e.modifiers() & (Qt::ControlModifier | Qt::AltModifier));
    if (k == Qt::Key_Escape) {
        if (!pickingPivot_ && entry_.empty()) return false;
        reset();
        ctx.update();
        return true;
    }
    if ((k == Qt::Key_Return || k == Qt::Key_Enter) && !entry_.empty()) {
        const auto angle = parseTypedAngle(entry_.text());
        entry_.clear();
        if (!angle) reportError(angle.error());
        else rotate(angle.value());
        emit hintChanged();
        ctx.update();
        return true;
    }
    if (plain && entry_.empty() && (k == Qt::Key_X || k == Qt::Key_Y || k == Qt::Key_Z)) {
        axis_ = k == Qt::Key_X ? Axis::X : k == Qt::Key_Y ? Axis::Y : Axis::Z;
        emit hintChanged();
        return true;
    }
    if (plain && entry_.empty() && k == Qt::Key_P) {
        pickingPivot_ = true;
        emit hintChanged();
        return true;
    }
    if (plain && entry_.empty() && k == Qt::Key_C) {
        pivot_.reset();
        emit hintChanged();
        ctx.update();
        return true;
    }
    if (feedEntry(e, false)) {
        ctx.update();
        return true;
    }
    return false;
}

void RotateTool::paintOverlay(viewport::ToolContext& ctx, QPainter& p) {
    if (pickingPivot_ && hover_)
        if (const auto s = ctx.toScreen(hover_->point)) paintSnapMarker(p, *s, SnapType::Corner);
    if (pivot_)
        if (const auto s = ctx.toScreen(*pivot_)) {
            p.save();
            p.setPen(QPen(QColor(220, 0, 120), 2));
            p.drawEllipse(*s, 7, 7);
            p.drawLine(*s - QPointF(10, 0), *s + QPointF(10, 0));
            p.drawLine(*s - QPointF(0, 10), *s + QPointF(0, 10));
            p.restore();
            paintLabel(p, *s, tr("Pivot"));
        }
    if (!entry_.empty()) paintEntry(p, ctx, tr("Angle about %1").arg(axisLetter(axis_)));
}

} // namespace fos::app::gui
