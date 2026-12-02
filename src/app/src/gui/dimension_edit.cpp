// SPDX-License-Identifier: AGPL-3.0-only
#include "dimension_edit.hpp"

#include "fos/app/resize.hpp"
#include "fos/app/session.hpp"
#include "fos/viewport/viewport_widget.hpp"

#include <QKeyEvent>
#include <QPainter>
#include <QStatusBar>

#include <cmath>

namespace fos::app::gui {

// --- ValueEditTool -------------------------------------------------------------------------------

void ValueEditTool::start(const QString& caption, const QString& label, double current, QPointF anchor,
                          std::optional<std::pair<geometry::Vec3, geometry::Vec3>> line, Apply apply) {
    caption_ = caption;
    line_ = std::move(line);
    apply_ = std::move(apply);
    values_.define({{label, ValueKind::Length, current, {}}});
    noteCursor(anchor);
    emit hintChanged();
}

QString ValueEditTool::hint() const {
    return tr("%1: type the new value in mm and press Enter (or click); Esc cancels.").arg(caption_);
}

void ValueEditTool::reset() {
    if (applying_) return; // the project changes under apply(); the tool closes afterwards
    values_.clearTyped();
    apply_ = nullptr;
    line_.reset();
}

void ValueEditTool::commit() {
    if (!apply_) {
        emit finished();
        return;
    }
    if (!values_.anyTyped()) { // nothing typed: the value stays as it is
        emit finished();
        return;
    }
    const auto v = values_.values();
    if (!v) {
        reportError(v.error());
        values_.clearTyped();
        return;
    }
    const Apply apply = apply_; // the callback may reset this tool through a project change
    applying_ = true;
    const auto r = apply(v.value()[0]);
    applying_ = false;
    if (!r) {
        reportError(r.error());
        values_.clearTyped();
        return;
    }
    emit finished();
}

bool ValueEditTool::mousePress(viewport::ToolContext& ctx, const viewport::ToolMouseEvent&) {
    commit();
    ctx.update();
    return true;
}

bool ValueEditTool::keyPress(viewport::ToolContext& ctx, QKeyEvent& e) {
    const int k = e.key();
    if (k == Qt::Key_Escape) return false; // the viewport deactivates the tool
    if (k == Qt::Key_Return || k == Qt::Key_Enter) {
        commit();
        ctx.update();
        return true;
    }
    if (feedEntry(e, false)) {
        ctx.update();
        return true;
    }
    return false;
}

void ValueEditTool::paintOverlay(viewport::ToolContext& ctx, QPainter& p) {
    if (line_) {
        const auto a = ctx.toScreen(line_->first);
        const auto b = ctx.toScreen(line_->second);
        if (a && b) {
            p.save();
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(QColor(240, 140, 0), 2.5));
            p.drawLine(*a, *b);
            p.restore();
        }
    }
    paintValues(p, ctx, caption_);
}

// --- DimensionEditController ---------------------------------------------------------------------

namespace {
QString gapLabel(double mm) {
    const bool whole = std::abs(mm - std::round(mm)) < 1e-6;
    return QString::number(mm, 'f', whole ? 0 : 1);
}
} // namespace

DimensionEditController::DimensionEditController(Session& session, viewport::ViewportWidget* viewport,
                                                 ToolSettings& settings, QStatusBar* statusBar, QObject* parent)
    : QObject(parent), session_(session), viewport_(viewport), statusBar_(statusBar) {
    edit_ = new ValueEditTool(session_, settings, this);
    connect(edit_, &ValueEditTool::finished, this, [this] {
        if (viewport_ && viewport_->activeTool() == static_cast<viewport::ViewportTool*>(edit_))
            viewport_->setActiveTool(nullptr);
    });
    connect(edit_, &ModelingTool::message, this, [this](const QString& text) {
        if (statusBar_) statusBar_->showMessage(text, 10000);
    });
    connect(viewport_, &viewport::ViewportWidget::handleClicked, this, &DimensionEditController::editHandle);
    connect(viewport_, &viewport::ViewportWidget::dimensionClicked, this, &DimensionEditController::editGap);
    const auto changed = [this] {
        // An edit opened on the previous state (undo, another edit) would apply stale numbers.
        if (viewport_ && viewport_->activeTool() == static_cast<viewport::ViewportTool*>(edit_) && !edit_->applying())
            viewport_->setActiveTool(nullptr);
        refreshGaps();
    };
    connect(&session_, &Session::projectChanged, this, changed);
    connect(&session_, &Session::documentReplaced, this, changed);
    connect(&session_, &Session::selectionChanged, this, &DimensionEditController::refreshGaps);
    refreshGaps();
}

void DimensionEditController::refreshGaps() {
    gaps_.clear();
    const Selection& sel = session_.selection();
    const project::Item* item = sel.itemId.empty() ? nullptr : session_.project().findItem(sel.itemId);
    if (item && item->panel() && sel.extraItemIds.empty() && session_.resolved())
        gaps_ = gapDimensions(*session_.resolved(), sel.itemId);
    std::vector<viewport::DimensionLine> lines;
    for (const auto& g : gaps_) lines.push_back({g.from, g.to, gapLabel(g.gap).toStdString()});
    if (viewport_) viewport_->setDimensionLines(lines);
}

void DimensionEditController::open(const QString& caption, const QString& label, double current,
                                   geometry::Vec3 anchor, std::optional<std::pair<geometry::Vec3, geometry::Vec3>> line,
                                   ValueEditTool::Apply apply) {
    if (!viewport_) return;
    QPointF at(viewport_->width() / 2.0, viewport_->height() / 2.0);
    if (const auto px = viewport_->camera().projectToPixel(anchor)) at = QPointF(px->x, px->y);
    if (viewport_->activeTool() != static_cast<viewport::ViewportTool*>(edit_)) viewport_->setActiveTool(edit_);
    edit_->start(caption, label, current, at, std::move(line), std::move(apply));
    viewport_->setFocus();
    viewport_->update();
    if (statusBar_) statusBar_->showMessage(edit_->hint(), 10000);
}

void DimensionEditController::editGap(int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= gaps_.size()) return;
    const GapDimension gap = gaps_[static_cast<std::size_t>(index)];
    open(gapCaption(gap), tr("Gap"), gap.gap, (gap.from + gap.to) * 0.5, std::pair{gap.from, gap.to},
         [this, gap](double value) -> core::Result<void> {
             const project::Resolved* resolved = session_.resolved();
             if (!resolved) return core::makeError(core::ErrorCode::InvalidArgument, "The model is not generated.");
             const auto command = gapMoveCommand(session_.project(), *resolved, gap, value);
             if (!command) return command.error();
             return session_.execute(command.value());
         });
}

void DimensionEditController::editHandle(const QString& itemId, viewport::HandleAxis axis, bool negative,
                                         double value) {
    if (!viewport_) return;
    const auto target = viewport_->resizeTarget();
    if (!target || target->itemId != itemId.toStdString()) return;
    QString letter;
    geometry::Vec3 anchor;
    for (std::size_t i = 0; i < target->handles.size(); ++i)
        if (target->handles[i].axis == axis && target->handles[i].negative == negative) {
            letter = QString::fromStdString(target->handles[i].label);
            anchor = viewport::handleAnchor(*target, i);
        }
    const auto a = axis == viewport::HandleAxis::X ? ResizeAxis::X
                   : axis == viewport::HandleAxis::Y ? ResizeAxis::Y
                                                     : ResizeAxis::Z;
    const std::string id = itemId.toStdString();
    open(tr("Size %1").arg(letter), letter, value, anchor, std::nullopt,
         [this, id, a, negative](double v) { return applyResize(session_, id, a, negative, v); });
}

} // namespace fos::app::gui
