// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/tools3d_gaps.hpp"

#include "edit_tools_detail.hpp"
#include "fos/app/session.hpp"
#include "fos/app/templates.hpp"

#include <QCoreApplication>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>

namespace fos::app {

namespace {

constexpr double kEps = 1e-6;
constexpr double kInf = std::numeric_limits<double>::infinity();

core::Error invalid(std::string message) { return core::makeError(core::ErrorCode::InvalidArgument, std::move(message)); }

double get(geometry::Vec3 v, Axis a) { return detail::axisValue(v, a); }
void set(geometry::Vec3& v, Axis a, double value) { (a == Axis::X ? v.x : a == Axis::Y ? v.y : v.z) = value; }

std::string mm(double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1f", v);
    return buf;
}

char letter(Axis a) { return a == Axis::X ? 'X' : a == Axis::Y ? 'Y' : 'Z'; }
std::string side(Axis a, bool positive) { return std::string(positive ? "+" : "-") + letter(a); }

/// English base name for core messages (panelBaseText() is the translated one).
std::string baseWord(PanelBase base, Axis a) {
    if (base == PanelBase::Centre) return "centre";
    const bool min = base == PanelBase::Min;
    return a == Axis::Z ? (min ? "bottom" : "top") : a == Axis::X ? (min ? "left" : "right") : (min ? "front" : "back");
}

std::array<Axis, 2> others(Axis a) {
    switch (a) {
    case Axis::X: return {Axis::Y, Axis::Z};
    case Axis::Y: return {Axis::X, Axis::Z};
    case Axis::Z: return {Axis::X, Axis::Y};
    }
    return {Axis::X, Axis::Y};
}

double overlap(const geometry::Aabb& a, const geometry::Aabb& b, Axis axis) {
    return std::min(get(a.max, axis), get(b.max, axis)) - std::max(get(a.min, axis), get(b.min, axis));
}

/// Union box of the item's parts among `all` (empty when none).
geometry::Aabb itemBox(const std::vector<SnapBox>& all, const std::string& itemId) {
    geometry::Aabb box;
    for (const auto& b : all)
        if (b.itemId == itemId) box.expand(b.box);
    return box;
}

struct Nearest {
    double gap = kInf;
    const SnapBox* box = nullptr;
};

/// Nearest box on side (axis, positive) of `panel` among `targets` overlapping it on both other
/// axes by more than kMinGapDimension; gap may be 0 (touching).
Nearest nearestOnSide(const geometry::Aabb& panel, const std::vector<SnapBox>& targets, Axis axis, bool positive) {
    Nearest best;
    const auto [u, v] = others(axis);
    for (const auto& t : targets) {
        if (overlap(panel, t.box, u) <= kMinGapDimension || overlap(panel, t.box, v) <= kMinGapDimension) continue;
        const double gap = positive ? get(t.box.min, axis) - get(panel.max, axis)
                                    : get(panel.min, axis) - get(t.box.max, axis);
        if (gap < -kEps) continue; // overlaps along the axis or lies on the other side
        if (gap < best.gap) best = {std::max(gap, 0.0), &t};
    }
    return best;
}

} // namespace

// --- gap dimensions ---------------------------------------------------------------------------

std::vector<GapDimension> gapDimensions(const project::Resolved& resolved, const std::string& itemId) {
    std::vector<GapDimension> out;
    const auto all = partSnapBoxes(resolved);
    const geometry::Aabb panel = itemBox(all, itemId);
    if (panel.empty()) return out;
    std::vector<SnapBox> targets;
    for (const auto& b : all)
        if (b.itemId != itemId) targets.push_back(b);
    for (Axis axis : {Axis::X, Axis::Y, Axis::Z})
        for (bool positive : {false, true}) {
            const Nearest n = nearestOnSide(panel, targets, axis, positive);
            if (!n.box || n.gap <= kMinGapDimension) continue;
            GapDimension g;
            g.itemId = itemId;
            g.axis = axis;
            g.positive = positive;
            g.gap = n.gap;
            g.neighbourPartId = n.box->partId;
            g.neighbourItemId = n.box->itemId;
            for (Axis o : others(axis)) {
                const double lo = std::max(get(panel.min, o), get(n.box->box.min, o));
                const double hi = std::min(get(panel.max, o), get(n.box->box.max, o));
                set(g.from, o, (lo + hi) / 2);
                set(g.to, o, (lo + hi) / 2);
            }
            set(g.from, axis, positive ? get(panel.max, axis) : get(panel.min, axis));
            set(g.to, axis, positive ? get(n.box->box.min, axis) : get(n.box->box.max, axis));
            out.push_back(std::move(g));
        }
    return out;
}

core::Result<project::Command> gapMoveCommand(const project::Project& project, const project::Resolved& resolved,
                                              const GapDimension& gap, double newGap) {
    if (!std::isfinite(newGap) || newGap < 0)
        return invalid("The gap must be a number of mm >= 0 (typed " + mm(newGap) + ").");
    const auto all = partSnapBoxes(resolved);
    const geometry::Aabb panel = itemBox(all, gap.itemId);
    if (panel.empty())
        return core::makeError(core::ErrorCode::NotFound, "Item '" + gap.itemId + "' has no generated geometry.",
                               gap.itemId);
    // Moving towards the neighbour (+1 along `positive`) shrinks the gap.
    const double towards = gap.gap - newGap;
    const double delta = gap.positive ? towards : -towards;
    if (towards < 0) { // moving away: the nearest part on the far side must leave room
        std::vector<SnapBox> targets;
        for (const auto& b : all)
            if (b.itemId != gap.itemId) targets.push_back(b);
        const Nearest far = nearestOnSide(panel, targets, gap.axis, !gap.positive);
        if (far.box && -towards > far.gap + kEps)
            return invalid("A gap of " + mm(newGap) + " mm moves '" + gap.itemId + "' by " + mm(-towards) +
                           " mm towards " + side(gap.axis, !gap.positive) + ", but part '" + far.box->partId +
                           "' is only " + mm(far.gap) + " mm away on that side (largest possible gap " +
                           mm(gap.gap + far.gap) + " mm).");
    }
    geometry::Vec3 move;
    set(move, gap.axis, delta);
    return translateItemsCommand(project, {gap.itemId}, move);
}

QString gapCaption(const GapDimension& gap) {
    return QCoreApplication::translate("fos::app::Tools3dGaps", "Gap %1")
        .arg(QString::fromStdString(side(gap.axis, gap.positive)));
}

// --- oriented panels ----------------------------------------------------------------------------

PanelBase nextPanelBase(PanelBase base) noexcept {
    switch (base) {
    case PanelBase::Min: return PanelBase::Centre;
    case PanelBase::Centre: return PanelBase::Max;
    case PanelBase::Max: return PanelBase::Min;
    }
    return PanelBase::Min;
}

QString panelBaseText(PanelBase base, Axis thicknessAxis) {
    if (base == PanelBase::Centre) return QCoreApplication::translate("fos::app::Tools3dGaps", "centre");
    const bool min = base == PanelBase::Min;
    switch (thicknessAxis) {
    case Axis::Z:
        return min ? QCoreApplication::translate("fos::app::Tools3dGaps", "bottom")
                   : QCoreApplication::translate("fos::app::Tools3dGaps", "top");
    case Axis::X:
        return min ? QCoreApplication::translate("fos::app::Tools3dGaps", "left")
                   : QCoreApplication::translate("fos::app::Tools3dGaps", "right");
    case Axis::Y:
        return min ? QCoreApplication::translate("fos::app::Tools3dGaps", "front")
                   : QCoreApplication::translate("fos::app::Tools3dGaps", "back");
    }
    return {};
}

Axis panelThicknessAxis(furniture::PanelOrientation orientation) noexcept {
    switch (orientation) {
    case furniture::PanelOrientation::Horizontal: return Axis::Z;
    case furniture::PanelOrientation::VerticalSide: return Axis::X;
    case furniture::PanelOrientation::VerticalFront: return Axis::Y;
    }
    return Axis::Z;
}

core::Result<geometry::Aabb> cavityAt(const std::vector<SnapBox>& boxes, geometry::Vec3 point) {
    const auto within = [&](const geometry::Aabb& b, Axis a) {
        return get(b.min, a) - kEps <= get(point, a) && get(point, a) <= get(b.max, a) + kEps;
    };
    const auto inside = [&](const geometry::Aabb& b) {
        for (Axis a : {Axis::X, Axis::Y, Axis::Z})
            if (!(get(point, a) > get(b.min, a) + kEps && get(point, a) < get(b.max, a) - kEps)) return false;
        return true;
    };
    for (const auto& b : boxes)
        if (inside(b.box))
            return invalid("The point is inside part '" + b.partId + "': point at free space between panels.");
    std::array<double, 3> lo{-kInf, -kInf, -kInf}, hi{kInf, kInf, kInf};
    std::array<std::vector<const SnapBox*>, 3> bounding;
    for (Axis a : {Axis::X, Axis::Y, Axis::Z}) {
        const auto i = static_cast<std::size_t>(a);
        const auto [u, v] = others(a);
        const SnapBox* loBox = nullptr;
        const SnapBox* hiBox = nullptr;
        for (const auto& b : boxes) {
            if (!within(b.box, u) || !within(b.box, v)) continue;
            if (get(b.box.max, a) <= get(point, a) + kEps && get(b.box.max, a) > lo[i]) {
                lo[i] = get(b.box.max, a);
                loBox = &b;
            }
            if (get(b.box.min, a) >= get(point, a) - kEps && get(b.box.min, a) < hi[i]) {
                hi[i] = get(b.box.min, a);
                hiBox = &b;
            }
        }
        if (loBox) bounding[i].push_back(loBox);
        if (hiBox) bounding[i].push_back(hiBox);
    }
    geometry::Aabb out;
    for (Axis a : {Axis::X, Axis::Y, Axis::Z}) {
        const auto i = static_cast<std::size_t>(a);
        // Open side: the envelope of the boxes bounding the other axes (heuristic, see header).
        if (!std::isfinite(lo[i])) {
            double best = kInf;
            for (Axis o : others(a))
                for (const SnapBox* b : bounding[static_cast<std::size_t>(o)])
                    if (get(b->box.min, a) <= get(point, a) + kEps) best = std::min(best, get(b->box.min, a));
            if (best < kInf) lo[i] = best;
        }
        if (!std::isfinite(hi[i])) {
            double best = -kInf;
            for (Axis o : others(a))
                for (const SnapBox* b : bounding[static_cast<std::size_t>(o)])
                    if (get(b->box.max, a) >= get(point, a) - kEps) best = std::max(best, get(b->box.max, a));
            if (best > -kInf) hi[i] = best;
        }
        if (!std::isfinite(lo[i]) || !std::isfinite(hi[i]))
            return invalid(std::string("The free space at (") + mm(point.x) + ", " + mm(point.y) + ", " + mm(point.z) +
                           ") is open towards " + side(a, std::isfinite(lo[i])) +
                           ": no panel bounds it there. Point inside a carcass or between panels.");
        set(out.min, a, lo[i]);
        set(out.max, a, hi[i]);
    }
    return out;
}

std::optional<RayCavity> cavityAlongRay(const std::vector<SnapBox>& boxes, const geometry::Ray3& ray, double step) {
    if (boxes.empty() || !(step > 0)) return std::nullopt;
    geometry::Aabb all;
    for (const auto& b : boxes) all.expand(b.box);
    const auto range = geometry::intersectRayAabb(ray, all);
    const double len = geometry::length(ray.direction);
    if (!range || !(len > 0)) return std::nullopt;
    const double dt = step / len;
    const double span = range->tMax - range->tMin;
    const int samples = static_cast<int>(std::min(2000.0, std::floor(span / dt)));
    for (int i = 1; i <= samples; ++i) {
        const geometry::Vec3 p = ray.at(range->tMin + dt * i);
        if (auto cavity = cavityAt(boxes, p)) return RayCavity{cavity.value(), p};
    }
    return std::nullopt;
}

geometry::Vec3 pointInFrontOf(const PickedFace& face, geometry::Vec3 hit, double clearance) {
    set(hit, face.axis, face.offset + (face.positive ? clearance : -clearance));
    return hit;
}

double offsetFromCursor(const geometry::Aabb& cavity, Axis thicknessAxis, PanelBase base, double cursor,
                        double thickness, double step) {
    const double lo = get(cavity.min, thicknessAxis), hi = get(cavity.max, thicknessAxis);
    double offset = 0, maxOffset = 0, minOffset = 0;
    switch (base) {
    case PanelBase::Min:
        offset = cursor - lo;
        maxOffset = hi - lo - thickness;
        break;
    case PanelBase::Centre:
        offset = cursor - (lo + hi) / 2;
        maxOffset = (hi - lo - thickness) / 2;
        minOffset = -maxOffset;
        break;
    case PanelBase::Max:
        offset = hi - cursor;
        maxOffset = hi - lo - thickness;
        break;
    }
    if (step > 0) offset = std::round(offset / step) * step;
    if (maxOffset < minOffset) return 0;
    return std::clamp(offset, minOffset, maxOffset);
}

core::Result<RectanglePanel> planOrientedPanel(const project::Project& project, const geometry::Aabb& cavity,
                                               furniture::PanelOrientation orientation, PanelBase base, double offset,
                                               const std::string& materialId) {
    if (!std::isfinite(offset)) return invalid("The offset must be a finite number of mm.");
    const domain::Material* material = project.libraries.findMaterial(domain::MaterialId(materialId));
    if (!material)
        return core::makeError(core::ErrorCode::NotFound, "Material '" + materialId + "' is not in the project libraries.",
                               materialId);
    const double t = material->thickness;
    const Axis ta = panelThicknessAxis(orientation);
    const double lo = get(cavity.min, ta), hi = get(cavity.max, ta);
    double start = 0;
    switch (base) {
    case PanelBase::Min: start = lo + offset; break;
    case PanelBase::Centre: start = (lo + hi) / 2 + offset - t / 2; break;
    case PanelBase::Max: start = hi - offset - t; break;
    }
    if (start < lo - kEps || start + t > hi + kEps)
        return invalid("A " + mm(t) + " mm panel at " + mm(offset) + " mm from the " +
                       baseWord(base, ta) + " does not fit the free space " + mm(lo) + " - " +
                       mm(hi) + " mm along " + letter(ta) + ".");
    const geometry::Vec3 ext = cavity.max - cavity.min;
    RectanglePanel out;
    AddPanelRequest& r = out.request;
    r.materialId = materialId;
    r.orientation = orientation;
    r.placement = PanelPlacement::Origin;
    switch (orientation) {
    case furniture::PanelOrientation::Horizontal: r.length = ext.x; r.width = ext.y; break;
    case furniture::PanelOrientation::VerticalSide: r.length = ext.z; r.width = ext.y; break;
    case furniture::PanelOrientation::VerticalFront: r.length = ext.x; r.width = ext.z; break;
    }
    if (!(r.length >= 1.0) || !(r.width >= 1.0))
        return invalid("The free space is " + mm(r.length) + " x " + mm(r.width) + " mm: too small for a panel.");
    auto plan = planAddPanel(project, nullptr, r);
    if (!plan) return plan.error();
    out.plan = plan.value();
    geometry::Vec3 corner = cavity.min;
    set(corner, ta, start);
    out.plan.minCorner = corner;
    return out;
}

core::Result<std::string> materialForThickness(const project::Project& project, const std::string& preferredId,
                                               double thickness) {
    if (!std::isfinite(thickness) || thickness <= 0)
        return invalid("The thickness must be a number of mm > 0 (typed " + mm(thickness) + ").");
    constexpr double tol = 0.01;
    if (const auto* m = project.libraries.findMaterial(domain::MaterialId(preferredId)))
        if (std::abs(m->thickness - thickness) <= tol) return preferredId;
    for (const auto& m : project.libraries.materials)
        if (std::abs(m.thickness - thickness) <= tol) return m.id.str();
    return core::makeError(core::ErrorCode::NotFound,
                           "No material of " + mm(thickness) +
                               " mm thickness in the project library: add one (Library) or pick another thickness.");
}

core::Result<std::string> applyOrientedPanel(Session& session, const RectanglePanel& panel) {
    const std::string id = nextItemId(session.project(), "panel");
    auto item = makePanelItem(session.project(), id, panel.request, panel.plan);
    if (!item) return item.error();
    auto command = project::commands::addItem(std::move(item).value());
    command.label = {"Add panel {0}", {id}};
    if (auto r = session.execute(command); !r) return r.error();
    session.selectItem(id);
    return id;
}

} // namespace fos::app
