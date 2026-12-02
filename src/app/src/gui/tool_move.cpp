// SPDX-License-Identifier: AGPL-3.0-only
#include "tool_move.hpp"

#include "fos/app/session.hpp"
#include "fos/app/tools3d_edit.hpp"

#include <QKeyEvent>
#include <QPainter>

#include <cmath>

namespace fos::app::gui {

namespace {

geometry::Vec3 unitOf(Axis a) {
    return a == Axis::X ? geometry::Vec3{1, 0, 0} : a == Axis::Y ? geometry::Vec3{0, 1, 0} : geometry::Vec3{0, 0, 1};
}

QColor axisColor(Axis a) {
    return a == Axis::X ? QColor(220, 40, 40) : a == Axis::Y ? QColor(40, 170, 40) : QColor(40, 90, 230);
}

double segmentDistance(QPointF p, QPointF a, QPointF b) {
    const QPointF ab = b - a;
    const double len2 = ab.x() * ab.x() + ab.y() * ab.y();
    double t = len2 > 0 ? ((p - a).x() * ab.x() + (p - a).y() * ab.y()) / len2 : 0;
    t = std::clamp(t, 0.0, 1.0);
    const QPointF q = a + ab * t - p;
    return std::hypot(q.x(), q.y());
}

constexpr double kGizmoPx = 70;

} // namespace

QString MoveTool::hint() const {
    const QString lock = lock_ ? tr(" Locked to %1.").arg(QChar(lock_ == Axis::X ? 'X' : lock_ == Axis::Y ? 'Y' : 'Z'))
                               : QString();
    if (!active_)
        return tr("Move: drag a part of the selection (or click a base point, then the destination); drag a gizmo "
                  "arrow to move along it. X/Y/Z lock an axis, Ctrl copies, Alt turns snapping off.") + lock;
    return tr("Move: release or click to place, or type a distance (Tab: ΔX / ΔY / ΔZ) and press Enter; Esc "
              "cancels.") + lock;
}

void MoveTool::reset() {
    const bool was = active_ || values_.anyTyped();
    active_ = dragging_ = copy_ = false;
    items_.clear();
    targets_.clear();
    values_.clearTyped();
    rawDelta_ = delta_ = {};
    snap_ = {};
    if (was) emit hintChanged();
}

std::optional<Axis> MoveTool::gizmoAxisAt(viewport::ToolContext& ctx, QPointF pos) const {
    if (!session_.resolved()) return std::nullopt;
    const auto box = itemsBounds(*session_.resolved(), selectedItems());
    if (!box) return std::nullopt;
    const auto c = box.value().center();
    const auto sc = ctx.toScreen(c);
    if (!sc) return std::nullopt;
    const double len = kGizmoPx * mmPerPixel(ctx, c);
    for (Axis a : {Axis::X, Axis::Y, Axis::Z})
        if (const auto tip = ctx.toScreen(c + unitOf(a) * len); tip && segmentDistance(pos, *sc, *tip) <= 6)
            return a;
    return std::nullopt;
}

void MoveTool::begin(viewport::ToolContext& ctx, geometry::Vec3 base, Axis planeNormal, std::optional<Axis> lock) {
    (void)ctx;
    items_ = selectedItems();
    const auto box = itemsBounds(*session_.resolved(), items_);
    if (!box) {
        reportError(box.error());
        items_.clear();
        return;
    }
    box_ = box.value();
    base_ = base;
    plane_ = planeNormal;
    if (lock) lock_ = lock;
    targets_ = partSnapBoxes(*session_.resolved(), items_);
    rawDelta_ = delta_ = {};
    snap_ = {};
    values_.define({{tr("Distance"), ValueKind::Length, 0, {}},
                    {QStringLiteral("ΔX"), ValueKind::Length, 0, {}},
                    {QStringLiteral("ΔY"), ValueKind::Length, 0, {}},
                    {QStringLiteral("ΔZ"), ValueKind::Length, 0, {}}});
    active_ = dragging_ = true;
    emit hintChanged();
}

bool MoveTool::mousePress(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) {
    if (active_) { // second click of click-click mode
        update(ctx, e);
        commit(delta_, e.modifiers & Qt::ControlModifier);
        return true;
    }
    if (!session_.resolved()) return false;
    pressPos_ = e.pos;
    noteCursor(e.pos);
    if (const auto axis = gizmoAxisAt(ctx, e.pos)) {
        const auto box = itemsBounds(*session_.resolved(), selectedItems());
        begin(ctx, box.value().center(), *axis == Axis::Z ? Axis::X : Axis::Z, axis);
        return true;
    }
    const auto hit = ctx.pick(e.pos);
    if (!hit) return false; // empty space: orbit as usual
    const std::string item = itemOfPart(ctx, hit->index);
    if (item.empty()) return false;
    const auto sel = selectedItems();
    if (std::find(sel.begin(), sel.end(), item) == sel.end()) session_.selectItem(item);
    const auto face = faceAt(*session_.resolved(), ctx.partId(hit->index), hit->point);
    begin(ctx, hit->point, face ? face->axis : Axis::Z, std::nullopt);
    return true;
}

void MoveTool::update(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) {
    std::optional<geometry::Vec3> p;
    if (lock_) p = closestPointOnLine(e.ray, base_, unitOf(*lock_));
    else p = intersectAxisPlane(e.ray, plane_, base_.x * (plane_ == Axis::X) + base_.y * (plane_ == Axis::Y) +
                                                   base_.z * (plane_ == Axis::Z));
    if (p) rawDelta_ = constrainToAxis(*p - base_, lock_);
    std::array<bool, 3> free{true, true, true};
    if (lock_) free = {lock_ == Axis::X, lock_ == Axis::Y, lock_ == Axis::Z};
    else free[static_cast<std::size_t>(plane_)] = false;
    snap_ = snapMoveDelta(box_, rawDelta_, targets_, snapSettings(ctx, base_ + rawDelta_, e.modifiers), free);
    delta_ = snap_.delta;
    copy_ = e.modifiers & Qt::ControlModifier;
    values_.setLive(0, geometry::length(delta_));
    values_.setLive(1, delta_.x);
    values_.setLive(2, delta_.y);
    values_.setLive(3, delta_.z);
}

bool MoveTool::mouseMove(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) {
    noteCursor(e.pos);
    if (!active_) return false;
    update(ctx, e);
    ctx.update();
    return true;
}

bool MoveTool::mouseRelease(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) {
    if (!active_ || !dragging_) return active_;
    dragging_ = false;
    const QPointF moved = e.pos - pressPos_;
    if (std::hypot(moved.x(), moved.y()) < 4) {
        emit hintChanged(); // click: wait for the destination click
        return true;
    }
    update(ctx, e);
    commit(delta_, e.modifiers & Qt::ControlModifier);
    return true;
}

bool MoveTool::keyPress(viewport::ToolContext& ctx, QKeyEvent& e) {
    const int k = e.key();
    if (k == Qt::Key_Escape) {
        if (!active_ && !values_.anyTyped()) return false;
        reset();
        ctx.update();
        return true;
    }
    if ((k == Qt::Key_Return || k == Qt::Key_Enter) && active_ && values_.anyTyped()) {
        const auto typed = values_.typedValues();
        if (!typed) {
            reportError(typed.error());
            values_.clearTyped();
            emit hintChanged();
            return true;
        }
        const auto delta = typedDelta(typed.value());
        if (!delta) reportError(delta.error());
        else commit(delta.value(), copy_ || (e.modifiers() & Qt::ControlModifier));
        ctx.update();
        return true;
    }
    if (k == Qt::Key_Control) {
        copy_ = true;
        ctx.update();
        return false;
    }
    if (!values_.anyTyped() && (k == Qt::Key_X || k == Qt::Key_Y || k == Qt::Key_Z) &&
        !(e.modifiers() & (Qt::ControlModifier | Qt::AltModifier))) {
        const Axis a = k == Qt::Key_X ? Axis::X : k == Qt::Key_Y ? Axis::Y : Axis::Z;
        lock_ = lock_ == a ? std::nullopt : std::optional<Axis>(a);
        emit hintChanged();
        ctx.update();
        return true;
    }
    if (active_ && feedEntry(e, false)) {
        ctx.update();
        return true;
    }
    return false;
}

core::Result<geometry::Vec3> MoveTool::typedDelta(const std::vector<std::optional<double>>& typed) const {
    // Typed ΔX / ΔY / ΔZ replace those components of the current (snapped) drag; otherwise a
    // typed distance moves exactly that far along the drag direction / locked axis.
    if (typed.size() == 4 && (typed[1] || typed[2] || typed[3]))
        return geometry::Vec3{typed[1].value_or(delta_.x), typed[2].value_or(delta_.y), typed[3].value_or(delta_.z)};
    if (!typed.empty() && typed[0]) return typedMoveDelta(rawDelta_, lock_, *typed[0]);
    return delta_;
}

void MoveTool::commit(geometry::Vec3 delta, bool copy) {
    const auto items = items_;
    if (items.empty()) {
        reset();
        return;
    }
    const auto r = applyMoveOrCopy(session_, items, delta, copy);
    if (!r) reportError(r.error());
    else
        report((copy ? tr("Copied %1 item(s) by (%2, %3, %4) mm") : tr("Moved %1 item(s) by (%2, %3, %4) mm"))
                   .arg(items.size())
                   .arg(mmText(delta.x), mmText(delta.y), mmText(delta.z)));
    reset();
}

void MoveTool::paintOverlay(viewport::ToolContext& ctx, QPainter& p) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    if (!active_) {
        // Axis gizmo at the selection centre.
        if (session_.resolved()) {
            if (const auto box = itemsBounds(*session_.resolved(), selectedItems())) {
                const auto c = box.value().center();
                const double len = kGizmoPx * mmPerPixel(ctx, c);
                const auto sc = ctx.toScreen(c);
                for (Axis a : {Axis::X, Axis::Y, Axis::Z}) {
                    const auto tip = ctx.toScreen(c + unitOf(a) * len);
                    if (!sc || !tip) continue;
                    p.setPen(QPen(axisColor(a), lock_ == a ? 5 : 3));
                    p.drawLine(*sc, *tip);
                    p.drawText(*tip + QPointF(4, -4), QString(QChar(a == Axis::X ? 'X' : a == Axis::Y ? 'Y' : 'Z')));
                }
            }
        }
        p.restore();
        return;
    }
    paintBox(p, ctx, {box_.min + delta_, box_.max + delta_});
    const auto a = ctx.toScreen(base_);
    const auto b = ctx.toScreen(base_ + delta_);
    if (a && b) {
        p.setPen(QPen(lock_ ? axisColor(*lock_) : QColor(0, 0, 0), 1.5, Qt::DashLine));
        p.drawLine(*a, *b);
        paintSnapMarker(p, *b, snap_.type);
        QString text = tr("ΔX %1  ΔY %2  ΔZ %3  |  %4 mm")
                           .arg(mmText(delta_.x), mmText(delta_.y), mmText(delta_.z), mmText(geometry::length(delta_)));
        if (const QString s = snapTypeText(snap_.type); !s.isEmpty()) text += QStringLiteral("  |  ") + s;
        if (copy_) text += QStringLiteral("  |  ") + tr("Copy");
        paintLabel(p, *b, text);
    }
    paintValues(p, ctx, tr("Move"));
    p.restore();
}

} // namespace fos::app::gui
