// SPDX-License-Identifier: AGPL-3.0-only
// Projections view: array, rotate, align, distribute and base-point moves in view coordinates.
#include "fos/app/projection_transform.hpp"

#include "edit_tools_detail.hpp"
#include "projection_edit_detail.hpp"

#include "fos/app/tools3d_edit.hpp"

#include <cmath>

namespace fos::app {

using projection_detail::invalid;

namespace {

bool finite(geometry::Vec2 v) { return std::isfinite(v.x) && std::isfinite(v.y); }

} // namespace

core::Result<CopyPlan> arrayInViewCommand(const project::Project& project, ProjectionView view,
                                          const std::vector<std::string>& itemIds, int count, geometry::Vec2 step) {
    if (!finite(step)) return invalid("The array step is not a finite number.");
    return arrayItemsCommand(project, itemIds, count, viewDeltaToModel(view, step));
}

core::Result<CopyPlan> arrayBetweenCommand(const project::Project& project, ProjectionView view,
                                           const std::vector<std::string>& itemIds, geometry::Vec2 totalDistance,
                                           int count) {
    if (!finite(totalDistance)) return invalid("The array distance is not a finite number.");
    if (count < 1) return invalid("An array needs at least one copy (got " + std::to_string(count) + ").");
    const geometry::Vec2 step{totalDistance.x / count, totalDistance.y / count};
    return arrayItemsCommand(project, itemIds, count, viewDeltaToModel(view, step));
}

core::Result<project::Command> rotateInViewCommand(const project::Project& project,
                                                   const project::Resolved& resolved, ProjectionView view,
                                                   const std::vector<std::string>& itemIds, geometry::Vec2 centre,
                                                   int quarterTurns) {
    if (!finite(centre)) return invalid("The rotation centre is not a finite point.");
    if (quarterTurns % 4 == 0) return invalid("A rotation by a whole number of full turns changes nothing.");
    const auto box = itemsBounds(resolved, itemIds);
    if (!box) return box.error();
    const ViewAxes axes = viewAxes(view);
    // Counter-clockwise as seen in the view = positive about the direction towards the viewer,
    // which is depthSign x the depth axis.
    const int turns = ((quarterTurns % 4) + 4) % 4;                 // 1, 2 or 3
    const double degrees = axes.depthSign * 90.0 * (turns == 3 ? -1 : turns);
    const double depth = viewDepth(view, box.value().center());
    const geometry::Vec3 pivot = fromView(view, centre, depth);
    return rotateItemsAboutCommand(project, resolved, itemIds, axes.depthAxis, degrees, pivot);
}

core::Result<project::Command> rotateInViewDegreesCommand(const project::Project& project,
                                                          const project::Resolved& resolved, ProjectionView view,
                                                          const std::vector<std::string>& itemIds,
                                                          geometry::Vec2 centre, double degrees) {
    if (!std::isfinite(degrees)) return invalid("The rotation angle is not a finite number.");
    const double turns = degrees / 90.0;
    if (std::abs(turns - std::round(turns)) > 1e-9)
        return invalid("Only exact quarter turns (90, 180, 270 degrees) are supported; " +
                       std::to_string(degrees) + " degrees is not.");
    return rotateInViewCommand(project, resolved, view, itemIds, centre, static_cast<int>(std::lround(turns)));
}

core::Result<project::Command> alignInViewCommand(const project::Project& project, const project::Resolved& resolved,
                                                  ProjectionView view, const std::vector<std::string>& itemIds,
                                                  ViewAlign edge, AlignReference reference) {
    if (auto r = detail::checkItemIds(project, itemIds); !r) return r.error();
    const auto* value = std::get_if<AlignToValue>(&reference);
    if (value && !std::isfinite(value->value)) return invalid("The alignment line is not a finite number.");
    if (!value && itemIds.size() < 2)
        return invalid("Align needs at least two items: the first selected one is the reference.");
    std::vector<geometry::Rect2> rects;
    for (const auto& id : itemIds) {
        const auto b = itemBounds(resolved, id);
        if (!b) return core::Error{core::ErrorCode::NotFound, "Item '" + id + "' has no generated geometry to align.", {}};
        rects.push_back(viewRect(view, *b));
    }
    const bool vertical = edge == ViewAlign::Left || edge == ViewAlign::Right || edge == ViewAlign::CentreH;
    const auto coordinate = [&](const geometry::Rect2& r) {
        switch (edge) {
        case ViewAlign::Left: return r.min.x;
        case ViewAlign::Right: return r.max.x;
        case ViewAlign::Bottom: return r.min.y;
        case ViewAlign::Top: return r.max.y;
        case ViewAlign::CentreH: return 0.5 * (r.min.x + r.max.x);
        case ViewAlign::CentreV: break;
        }
        return 0.5 * (r.min.y + r.max.y);
    };
    const double target = value ? value->value : coordinate(rects.front());
    std::vector<project::Command> list;
    for (std::size_t i = value ? 0 : 1; i < itemIds.size(); ++i) {
        const double d = target - coordinate(rects[i]);
        if (std::abs(d) < 1e-9) continue;
        const geometry::Vec2 delta = vertical ? geometry::Vec2{d, 0} : geometry::Vec2{0, d};
        auto move = translateItemsCommand(project, {itemIds[i]}, viewDeltaToModel(view, delta));
        if (!move) return move.error();
        list.push_back(std::move(move).value());
    }
    return groupCommands({"Align {0} items", {std::to_string(itemIds.size())}}, std::move(list));
}

core::Result<project::Command> distributeInViewCommand(const project::Project& project,
                                                       const project::Resolved& resolved, ProjectionView view,
                                                       const std::vector<std::string>& itemIds, bool alongU) {
    const ViewAxes axes = viewAxes(view);
    // Equal gaps do not depend on the direction of the axis, so the project axis is enough.
    return distributeItemsCommand(project, resolved, itemIds, alongU ? axes.uAxis : axes.vAxis);
}

core::Result<CopyPlan> moveByPointsCommand(const project::Project& project, ProjectionView view,
                                           const std::vector<std::string>& itemIds, geometry::Vec2 base,
                                           geometry::Vec2 target, bool copy) {
    if (!finite(base) || !finite(target)) return invalid("The base or target point is not a finite point.");
    return moveInViewCommand(project, itemIds, view, {target.x - base.x, target.y - base.y}, copy);
}

} // namespace fos::app
