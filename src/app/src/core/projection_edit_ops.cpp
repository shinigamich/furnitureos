// SPDX-License-Identifier: AGPL-3.0-only
// Projection editor: edge moves, item operations in a view, drawing panels.
#include "fos/app/projection_edit.hpp"

#include "edit_tools_detail.hpp"
#include "projection_edit_detail.hpp"

#include "fos/app/panel_tools.hpp"
#include "fos/app/templates.hpp"

#include <algorithm>
#include <cmath>

namespace fos::app {

using namespace projection_detail;

namespace {

constexpr double kMinSize = 1.0; // Smallest part size an edit may produce, mm.

/// A command whose inner command is built from the project copy at apply time (for steps that
/// address items created by an earlier step of the same group).
project::Command lazyCommand(project::CommandLabel label,
                             std::function<core::Result<project::Command>(const project::Project&)> build) {
    project::Command c;
    c.label = std::move(label);
    c.apply = [build = std::move(build)](project::Project& p) -> core::Result<project::Affected> {
        auto inner = build(p);
        if (!inner) return inner.error();
        return inner.value().apply(p);
    };
    return c;
}

/// Library thicknesses as "16, 18, 25" (sorted, unique).
std::string libraryThicknesses(const project::Project& project) {
    std::vector<double> t;
    for (const auto& m : project.libraries.materials) t.push_back(m.thickness);
    std::sort(t.begin(), t.end());
    std::string out;
    double last = -1;
    for (double v : t) {
        if (std::abs(v - last) <= 0.01) continue;
        if (!out.empty()) out += ", ";
        out += mmText(v);
        last = v;
    }
    return out.empty() ? "none" : out;
}

std::string edgeOwnerName(const project::Item& item, const ProjectionEdge& edge) {
    return "the " + std::string(sideName(edge.side)) + " edge of '" + item.name() + "'";
}

core::Result<project::Command> thicknessCommand(const project::Project& project, const project::Item& item,
                                                const ProjectionEdge& edge, double growth) {
    const project::PanelItem* panel = item.panel();
    if (!panel) return invalid("'" + item.name() + "' is not a free panel.", item.id());
    const double newThickness = edge.mapping.value + growth;
    auto material = materialForThickness(project, panel->panel.material.str(), newThickness);
    if (!material)
        return core::makeError(core::ErrorCode::NotFound,
                               "Moving " + edgeOwnerName(item, edge) + " makes the board " + mmText(newThickness) +
                                   " mm thick, but the project library has no material of that thickness "
                                   "(library thicknesses: " +
                                   libraryThicknesses(project) +
                                   " mm). Add such a material, or move the panel instead of its edge.",
                               item.id());
    furniture::PanelDefinition def = panel->panel;
    def.material = domain::MaterialId(material.value());
    std::vector<project::Command> list;
    list.push_back(project::commands::setPanel(item.id(), std::move(def)));
    if (edge.mapping.assemblyNegative)
        list.push_back(project::commands::setPlacement(
            item.id(), item.placement() * geometry::Transform::translation(resizeUnit(edge.mapping.assemblyAxis) * -growth)));
    return groupCommands({"Set thickness of {0} to {1}", {item.name(), mmText(newThickness)}}, std::move(list));
}

} // namespace

double edgeSizeAfterMove(const ProjectionEdge& edge, double newPosition) noexcept {
    return edge.mapping.value + outwardSign(edge.side) * (newPosition - edge.position);
}

core::Result<project::Command> moveEdgeCommand(const project::Project& project, const ProjectionEdge& edge,
                                               double newPosition) {
    const project::Item* item = project.findItem(edge.itemId);
    if (!item) return core::makeError(core::ErrorCode::NotFound, "Item '" + edge.itemId + "' does not exist.", edge.itemId);
    if (!edge.mapping.editable()) return invalid(edge.mapping.reason, edge.itemId);
    if (!std::isfinite(newPosition))
        return invalid("The new position of " + edgeOwnerName(*item, edge) + " is not a finite number.", edge.itemId);
    const double growth = outwardSign(edge.side) * (newPosition - edge.position);
    if (std::abs(growth) <= 1e-9)
        return invalid(edgeOwnerName(*item, edge) + " is already at " + mmText(newPosition) + " mm: nothing to change.",
                       edge.itemId);
    const double newValue = edge.mapping.value + growth;
    if (newValue < kMinSize)
        return invalid("Moving " + edgeOwnerName(*item, edge) + " to " + mmText(newPosition) + " mm would make its " +
                           edge.mapping.parameter + " " + mmText(newValue) + " mm; it must be at least 1 mm.",
                       edge.itemId);

    if (edge.mapping.kind == EdgeEditKind::PanelThickness) {
        const auto* panel = item->panel();
        const auto* material = panel ? project.libraries.findMaterial(panel->panel.material) : nullptr;
        if (!material || std::abs(material->thickness - edge.mapping.value) > 1e-6)
            return invalid("The view of '" + item->name() + "' is out of date (its thickness changed); try again.",
                           edge.itemId);
        return thicknessCommand(project, *item, edge, growth);
    }

    const auto current = itemParameter(*item, edge.mapping.parameter);
    if (!current || std::abs(*current - edge.mapping.value) > 1e-6)
        return invalid("The view of '" + item->name() + "' is out of date (its " + edge.mapping.parameter +
                           " changed); try again.",
                       edge.itemId);
    if (resizeParameter(*item, edge.mapping.assemblyAxis) == edge.mapping.parameter) {
        PushPullTarget target;
        target.itemId = edge.itemId;
        target.axis = edge.mapping.assemblyAxis;
        target.negative = edge.mapping.assemblyNegative;
        target.parameter = edge.mapping.parameter;
        target.value = edge.mapping.value;
        target.normal = outwardNormal(edge.view, edge.side);
        return pushPullCommand(project, target, growth);
    }
    // A parameter that is not the envelope size along the axis (plinth_height): the far side
    // of the cabinet stays, only the parameter changes.
    if (edge.mapping.assemblyNegative)
        return invalid("Moving " + edgeOwnerName(*item, edge) + " is not supported.", edge.itemId);
    return project::commands::setParameter(edge.itemId, edge.mapping.parameter, newValue);
}

core::Result<project::Command> moveEdgeByCommand(const project::Project& project, const ProjectionEdge& edge,
                                                 double delta) {
    return moveEdgeCommand(project, edge, edge.position + delta);
}

core::Result<project::Command> setEdgeSizeCommand(const project::Project& project, const ProjectionEdge& edge,
                                                  double size) {
    if (!std::isfinite(size)) return invalid("The typed size is not a finite number.", edge.itemId);
    return moveEdgeCommand(project, edge, edge.opposite + outwardSign(edge.side) * size);
}

// --- item operations -------------------------------------------------------------------------------

core::Result<CopyPlan> moveInViewCommand(const project::Project& project, const std::vector<std::string>& itemIds,
                                         ProjectionView view, geometry::Vec2 delta, bool copy) {
    if (!std::isfinite(delta.x) || !std::isfinite(delta.y)) return invalid("The move distance is not a finite number.");
    return moveOrCopyCommand(project, itemIds, viewDeltaToModel(view, delta), copy);
}

core::Result<CopyPlan> mirrorInViewCommand(const project::Project& project, const project::Resolved& resolved,
                                           const std::vector<std::string>& itemIds, ProjectionView view,
                                           MirrorLine line, bool keepOriginals) {
    if (!std::isfinite(line.position)) return invalid("The mirror line position is not a finite number.");
    const ViewAxes axes = viewAxes(view);
    const Axis axis = line.vertical ? axes.uAxis : axes.vAxis;
    const double lineModel = (line.vertical ? axes.uSign : axes.vSign) * line.position;
    auto box = itemsBounds(resolved, itemIds);
    if (!box) return box.error();
    auto plan = mirrorItemsCommand(project, resolved, itemIds, axis);
    if (!plan) return plan.error();
    // mirrorItemsCommand reflects about the box centre c: new min = 2c - max. About the line L:
    // new min = 2L - max, i.e. a further shift of 2 (L - c) along the axis.
    const double shift = 2.0 * (lineModel - detail::axisValue(box.value().center(), axis));
    CopyPlan out = std::move(plan).value();
    const auto label = out.command.label;
    std::vector<project::Command> list;
    list.push_back(std::move(out.command));
    if (std::abs(shift) > 1e-12) {
        const auto newIds = out.newIds;
        const geometry::Vec3 delta = detail::axisVector(axis, shift);
        list.push_back(lazyCommand(label, [newIds, delta](const project::Project& p) {
            return translateItemsCommand(p, newIds, delta);
        }));
    }
    if (!keepOriginals) {
        auto remove = removeItemsCommand(project, itemIds);
        if (!remove) return remove.error();
        list.push_back(std::move(remove).value());
    }
    out.command = groupCommands(label, std::move(list));
    return out;
}

core::Result<project::Command> scaleInViewCommand(const project::Project& project, const project::Resolved& resolved,
                                                  const std::vector<std::string>& itemIds, ProjectionView view,
                                                  geometry::Vec2 base, double factorU, double factorV) {
    if (auto ok = detail::checkItemIds(project, itemIds); !ok) return ok.error();
    if (!std::isfinite(factorU) || !std::isfinite(factorV) || !(factorU > 0) || !(factorV > 0))
        return invalid("Scale factors must be finite numbers > 0 (got " + mmText(factorU) + " and " + mmText(factorV) +
                       ").");
    if (!std::isfinite(base.x) || !std::isfinite(base.y)) return invalid("The scale base point is not finite.");
    const ViewAxes axes = viewAxes(view);
    struct Scaled {
        Axis axis;
        double factor;
        double base;
    };
    const std::array<Scaled, 2> scaled{{{axes.uAxis, factorU, axes.uSign * base.x},
                                        {axes.vAxis, factorV, axes.vSign * base.y}}};
    std::vector<project::Command> list;
    for (const auto& id : itemIds) {
        const project::Item& item = *project.findItem(id);
        if (item.isCabinet())
            return invalid("'" + item.name() +
                               "' is a cabinet: resize a cabinet by its width / height / depth (drag its outline "
                               "edges), it cannot be scaled.",
                           id);
        if (item.isProfile())
            return invalid("'" + item.name() + "' is a profile: change its length instead of scaling it.", id);
        if (item.panel()->panel.contour)
            return invalid("'" + item.name() + "' is a shaped panel: scaling would distort its contour; change its "
                                               "length / width or the contour instead.",
                           id);
        const auto box = itemBounds(resolved, id);
        if (!box)
            return core::makeError(core::ErrorCode::NotFound,
                                   "Item '" + id + "' has no generated geometry (see Diagnostics), so it cannot be scaled.",
                                   id);
        geometry::Vec3 targetMin = box->min;
        for (const auto& s : scaled) {
            const geometry::Vec3 local = item.placement().inverse().applyVector(detail::axisVector(s.axis, 1.0));
            std::optional<ResizeAxis> assemblyAxis;
            if (std::abs(std::abs(local.x) - 1) < 1e-9) assemblyAxis = ResizeAxis::X;
            if (std::abs(std::abs(local.y) - 1) < 1e-9) assemblyAxis = ResizeAxis::Y;
            if (std::abs(std::abs(local.z) - 1) < 1e-9) assemblyAxis = ResizeAxis::Z;
            if (!assemblyAxis)
                return invalid("'" + item.name() + "' is not placed square to the project axes; it cannot be scaled.", id);
            const double lo = detail::axisValue(box->min, s.axis), size = detail::axisValue(box->size(), s.axis);
            double newMin = s.base + (lo - s.base) * s.factor;
            if (const auto name = resizeParameter(item, *assemblyAxis)) {
                const auto value = itemParameter(item, *name);
                if (!value) return invalid("'" + item.name() + "' has no parameter '" + *name + "'.", id);
                const double newValue = *value * s.factor;
                if (newValue < kMinSize)
                    return invalid("Scaling '" + item.name() + "' by " + mmText(s.factor) + " would make its " + *name +
                                       " " + mmText(newValue) + " mm; it must be at least 1 mm.",
                                   id);
                if (std::abs(s.factor - 1.0) > 1e-12)
                    list.push_back(project::commands::setParameter(id, *name, newValue));
            } else {
                const double centre = s.base + (lo + size / 2 - s.base) * s.factor;
                newMin = centre - size / 2;
            }
            switch (s.axis) {
            case Axis::X: targetMin.x = newMin; break;
            case Axis::Y: targetMin.y = newMin; break;
            case Axis::Z: targetMin.z = newMin; break;
            }
        }
        // After the size changes, move the regenerated panel so its box minimum is targetMin.
        list.push_back(lazyCommand({"Scale {0}", {id}}, [id, targetMin](const project::Project& p)
                                                            -> core::Result<project::Command> {
            const project::Item* now = p.findItem(id);
            if (!now) return core::makeError(core::ErrorCode::NotFound, "Item '" + id + "' does not exist.", id);
            auto assembly = project::generateItem(p, id);
            if (!assembly) return assembly.error();
            const auto nowBox = assembly.value().bounds().transformed(now->placement());
            geometry::Transform placement = now->placement();
            placement.origin = placement.origin + (targetMin - nowBox.min);
            return project::commands::setPlacement(id, placement);
        }));
    }
    return groupCommands(detail::itemsLabel("Scale", itemIds), std::move(list));
}

// --- drawing panels ------------------------------------------------------------------------------

core::Result<DrawPanelPlan> drawPanelRectCommand(const project::Project& project, const DrawPanelRequest& request) {
    const geometry::Rect2& r = request.rect;
    if (r.empty() || !std::isfinite(r.min.x) || !std::isfinite(r.min.y) || !std::isfinite(r.max.x) ||
        !std::isfinite(r.max.y) || !std::isfinite(request.depth))
        return invalid("The drawn rectangle is empty or not finite.");
    if (r.width() < kMinSize || r.height() < kMinSize)
        return invalid("The drawn rectangle is " + mmText(r.width()) + " x " + mmText(r.height()) +
                       " mm; both sides must be at least 1 mm.");
    const domain::Material* material = project.libraries.findMaterial(domain::MaterialId(request.materialId));
    if (!material)
        return core::makeError(core::ErrorCode::NotFound,
                               "Material '" + request.materialId + "' is not in the project library.");
    const double t = material->thickness;
    const ViewAxes axes = viewAxes(request.view);
    const double shortSide = std::min(r.width(), r.height());
    bool edgeOn = request.mode == DrawPanelMode::EdgeOn;
    if (request.mode == DrawPanelMode::Auto) edgeOn = shortSide <= 2.0 * t;

    DrawPlane plane;
    geometry::Vec3 a, b;
    if (!edgeOn) {
        // Face parallel to the view; thickness over view depth [depth, depth + t].
        plane.axis = axes.depthAxis;
        plane.offset = axes.depthSign * request.depth;
        plane.growPositive = axes.depthSign > 0;
        a = fromView(request.view, r.min, request.depth);
        b = fromView(request.view, r.max, request.depth);
    } else {
        if (!std::isfinite(request.depthSize) || request.depthSize < kMinSize)
            return invalid("The panel's size along the view direction is " + mmText(request.depthSize) +
                           " mm; it must be at least 1 mm.");
        const bool alongU = r.width() <= r.height();
        const double s0 = alongU ? r.min.x : r.min.y;
        const int sign = alongU ? axes.uSign : axes.vSign;
        plane.axis = alongU ? axes.uAxis : axes.vAxis;
        plane.offset = sign * s0;
        plane.growPositive = sign > 0;
        const geometry::Vec2 p0 = alongU ? geometry::Vec2{s0, r.min.y} : geometry::Vec2{r.min.x, s0};
        const geometry::Vec2 p1 = alongU ? geometry::Vec2{s0, r.max.y} : geometry::Vec2{r.max.x, s0};
        a = fromView(request.view, p0, request.depth);
        b = fromView(request.view, p1, request.depth + request.depthSize);
    }
    auto panel = planRectanglePanel(project, plane, a, b, request.materialId);
    if (!panel) return panel.error();
    DrawPanelPlan out;
    out.newItemId = nextItemId(project, "panel");
    out.edgeOn = edgeOn;
    out.panel = std::move(panel).value();
    auto item = makePanelItem(project, out.newItemId, out.panel.request, out.panel.plan);
    if (!item) return item.error();
    out.command = project::commands::addItem(std::move(item).value());
    out.command.label = {"Draw panel {0}", {out.newItemId}};
    return out;
}

} // namespace fos::app
