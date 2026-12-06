// SPDX-License-Identifier: AGPL-3.0-only
#include "tool_oriented_panel.hpp"

#include "fos/app/session.hpp"

#include <QKeyEvent>
#include <QPainter>

namespace fos::app::gui {

namespace {
double along(geometry::Vec3 v, Axis a) { return a == Axis::X ? v.x : a == Axis::Y ? v.y : v.z; }
} // namespace

OrientedPanelTool::OrientedPanelTool(Session& session, ToolSettings& settings, furniture::PanelOrientation orientation,
                                     QObject* parent)
    : ModelingTool(session, settings, parent), orientation_(orientation) {
    values_.define({{tr("Offset"), ValueKind::Length, 0, {}}, {tr("T"), ValueKind::Length, 0, {}}});
}

QString OrientedPanelTool::title() const {
    switch (orientation_) {
    case furniture::PanelOrientation::Horizontal: return tr("Horizontal panel");
    case furniture::PanelOrientation::VerticalSide: return tr("Vertical panel");
    case furniture::PanelOrientation::VerticalFront: return tr("Frontal panel");
    }
    return {};
}

QString OrientedPanelTool::hint() const {
    return tr("%1: point into the free space between panels. Space: base point (now %2). Type the offset from it "
              "(Tab: thickness) and press Enter, or click to add. Esc cancels.")
        .arg(title(), panelBaseText(base_, panelThicknessAxis(orientation_)));
}

void OrientedPanelTool::reset() {
    const bool was = values_.anyTyped() || cavity_.has_value();
    values_.clearTyped();
    cavity_.reset();
    preview_.reset();
    problem_.clear();
    if (was) emit hintChanged();
}

core::Result<std::pair<std::string, double>> OrientedPanelTool::material() const {
    const auto typed = values_.typedValues();
    if (!typed) return typed.error();
    std::string id = settings_.materialId;
    if (typed.value().size() > 1 && typed.value()[1]) {
        auto m = materialForThickness(session_.project(), id, *typed.value()[1]);
        if (!m) return m.error();
        id = m.value();
    }
    const auto* mat = session_.project().libraries.findMaterial(domain::MaterialId(id));
    if (!mat)
        return core::makeError(core::ErrorCode::NotFound, "Choose a material for new panels in the Model toolbar.");
    return std::pair{id, mat->thickness};
}

void OrientedPanelTool::updatePreview() {
    preview_.reset();
    problem_.clear();
    if (!cavity_) return;
    const auto mat = material();
    if (!mat) {
        problem_ = QString::fromStdString(mat.error().message);
        return;
    }
    const Axis t = panelThicknessAxis(orientation_);
    const bool snap = settings_.snap && !(mods_ & Qt::AltModifier);
    values_.setLive(0, offsetFromCursor(*cavity_, t, base_, cursorAlong_, mat.value().second, snap ? settings_.grid : 0));
    values_.setLive(1, mat.value().second);
    const auto v = values_.values();
    if (!v) {
        problem_ = QString::fromStdString(v.error().message);
        return;
    }
    auto plan = planOrientedPanel(session_.project(), *cavity_, orientation_, base_, v.value()[0], mat.value().first);
    if (!plan) problem_ = QString::fromStdString(plan.error().message);
    else preview_ = std::move(plan).value();
}

bool OrientedPanelTool::mouseMove(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) {
    noteCursor(e.pos);
    mods_ = e.modifiers;
    const project::Resolved* resolved = session_.resolved();
    // While something is typed the cavity stays where it was (the cursor only places the box).
    if (resolved && !values_.anyTyped()) {
        cavity_.reset();
        problem_.clear();
        const auto boxes = partSnapBoxes(*resolved);
        if (const auto hit = ctx.pick(e.pos)) {
            if (const auto face = faceAt(*resolved, ctx.partId(hit->index), hit->point)) {
                const auto cav = cavityAt(boxes, pointInFrontOf(*face, hit->point));
                if (cav) {
                    cavity_ = cav.value();
                    cursorAlong_ = along(hit->point, panelThicknessAxis(orientation_));
                } else {
                    problem_ = QString::fromStdString(cav.error().message);
                }
            }
        }
        // No inner face under the cursor (looking into the open front, or at the outside of a
        // closed box): the first cavity along the view ray.
        if (!cavity_)
            if (const auto along_ = cavityAlongRay(boxes, e.ray)) {
                cavity_ = along_->cavity;
                cursorAlong_ = along(along_->point, panelThicknessAxis(orientation_));
                problem_.clear();
            }
    }
    updatePreview();
    ctx.update();
    return true;
}

void OrientedPanelTool::hoverLeft(viewport::ToolContext& ctx) {
    if (values_.anyTyped()) return;
    cavity_.reset();
    preview_.reset();
    problem_.clear();
    ctx.update();
}

bool OrientedPanelTool::mousePress(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) {
    noteCursor(e.pos);
    commit(ctx);
    return true;
}

bool OrientedPanelTool::keyPress(viewport::ToolContext& ctx, QKeyEvent& e) {
    const int k = e.key();
    if (k == Qt::Key_Escape) {
        if (!values_.anyTyped()) return false;
        values_.clearTyped();
        updatePreview();
        emit hintChanged();
        ctx.update();
        return true;
    }
    if (k == Qt::Key_Space && !(e.modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
        base_ = nextPanelBase(base_);
        updatePreview();
        emit hintChanged();
        ctx.update();
        return true;
    }
    if (k == Qt::Key_Return || k == Qt::Key_Enter) {
        commit(ctx);
        return true;
    }
    if (feedEntry(e, true)) {
        updatePreview();
        ctx.update();
        return true;
    }
    return false;
}

void OrientedPanelTool::commit(viewport::ToolContext& ctx) {
    updatePreview();
    if (!preview_) {
        report(problem_.isEmpty() ? tr("Point into the free space between panels first.") : problem_);
        return;
    }
    const RectanglePanel panel = *preview_;
    if (const auto id = applyOrientedPanel(session_, panel); !id) {
        reportError(id.error());
    } else {
        report(tr("Added %1 %2: %3 x %4 x %5 mm")
                   .arg(title().toLower(), QString::fromStdString(id.value()), mmText(panel.request.length),
                        mmText(panel.request.width), mmText(panel.plan.thickness)));
    }
    reset();
    ctx.update();
}

void OrientedPanelTool::paintOverlay(viewport::ToolContext& ctx, QPainter& p) {
    if (cavity_) {
        p.save();
        p.setOpacity(0.45);
        paintBox(p, ctx, *cavity_);
        p.restore();
    }
    if (preview_) {
        const geometry::Aabb box{preview_->plan.minCorner, preview_->plan.minCorner + preview_->plan.size};
        paintBox(p, ctx, box);
        // The panel's faces across its thickness, filled.
        const Axis t = panelThicknessAxis(orientation_);
        const auto [u, v] = planeAxes(t);
        auto corner = [&](bool hiU, bool hiV, double at) {
            geometry::Vec3 c = box.min;
            auto set = [&](Axis a, double val) { (a == Axis::X ? c.x : a == Axis::Y ? c.y : c.z) = val; };
            set(u, hiU ? along(box.max, u) : along(box.min, u));
            set(v, hiV ? along(box.max, v) : along(box.min, v));
            set(t, at);
            return c;
        };
        for (double at : {along(box.min, t), along(box.max, t)})
            paintPolygon(p, ctx, {corner(false, false, at), corner(true, false, at), corner(true, true, at),
                                  corner(false, true, at)});
    }
    if (cursor_ && !problem_.isEmpty() && !preview_) paintLabel(p, *cursor_, problem_);
    if (cavity_)
        paintValues(p, ctx, tr("%1 from %2").arg(title(), panelBaseText(base_, panelThicknessAxis(orientation_))));
}

} // namespace fos::app::gui
