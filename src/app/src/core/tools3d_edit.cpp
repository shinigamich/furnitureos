// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/tools3d_edit.hpp"

#include "fos/app/group_actions.hpp"

#include "edit_tools_detail.hpp"
#include "fos/app/parameter_rows.hpp"
#include "fos/app/session.hpp"
#include "fos/app/templates.hpp"
#include "fos/project/profile_item.hpp"

#include <QtGlobal>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>

namespace fos::app {

namespace {

// Undo labels built here (translated by commandText()).
[[maybe_unused]] constexpr const char* kLabels[] = {
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Draw panel {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Copy {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Copy {0} items"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Rotate {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Rotate {0} items"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Move {0} items"),
};

core::Error invalid(std::string message) { return core::makeError(core::ErrorCode::InvalidArgument, std::move(message)); }

double get(geometry::Vec3 v, Axis a) { return detail::axisValue(v, a); }
void set(geometry::Vec3& v, Axis a, double value) {
    (a == Axis::X ? v.x : a == Axis::Y ? v.y : v.z) = value;
}
geometry::Vec3 unit(Axis a) { return detail::axisVector(a, 1.0); }

bool isUnitAxis(geometry::Vec3 v) {
    int ones = 0;
    for (double c : {v.x, v.y, v.z}) {
        if (std::abs(std::abs(c) - 1.0) < 1e-9) ++ones;
        else if (std::abs(c) > 1e-9) return false;
    }
    return ones == 1;
}

std::string mm(double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1f", v);
    return buf;
}

Axis thicknessAxis(furniture::PanelOrientation o) {
    switch (o) {
    case furniture::PanelOrientation::Horizontal: return Axis::Z;
    case furniture::PanelOrientation::VerticalSide: return Axis::X;
    case furniture::PanelOrientation::VerticalFront: return Axis::Y;
    }
    return Axis::Z;
}

std::optional<double> panelParameter(const project::Item& item, const std::string& name) {
    if (const auto* prof = item.profile()) // profile (ADR-0010): push/pull of an end changes the length
        return name == project::kProfileLengthParameter ? std::optional<double>(prof->length) : std::nullopt;
    if (!item.panel()) return std::nullopt;
    for (const auto& g : parameterGroups(item.panel()->panel))
        for (const auto& row : g.rows)
            if (row.name == name) return row.value;
    return std::nullopt;
}

} // namespace

std::optional<PickedFace> faceAt(const project::Resolved& resolved, const std::string& partId, geometry::Vec3 point) {
    for (const auto& assembly : resolved.model.assemblies)
        for (const auto& part : assembly.parts) {
            if (part.id.str() != partId) continue;
            const geometry::Transform world = assembly.placement * part.placement;
            if (!isUnitAxis(world.xAxis) || !isUnitAxis(world.yAxis) || !isUnitAxis(world.zAxis)) return std::nullopt;
            const geometry::Aabb box = part.localBounds().transformed(world);
            if (box.empty()) return std::nullopt;
            PickedFace face;
            face.partId = partId;
            face.itemId = assembly.id.str();
            face.partBox = box;
            double best = std::numeric_limits<double>::infinity();
            for (Axis a : {Axis::X, Axis::Y, Axis::Z})
                for (bool positive : {false, true}) {
                    const double plane = positive ? get(box.max, a) : get(box.min, a);
                    const double d = std::abs(get(point, a) - plane);
                    if (d < best) {
                        best = d;
                        face.axis = a;
                        face.positive = positive;
                        face.offset = plane;
                    }
                }
            face.rect = box;
            set(face.rect.min, face.axis, face.offset);
            set(face.rect.max, face.axis, face.offset);
            return face;
        }
    return std::nullopt;
}

std::pair<Axis, Axis> planeAxes(Axis normal) {
    switch (normal) {
    case Axis::X: return {Axis::Y, Axis::Z};
    case Axis::Y: return {Axis::X, Axis::Z};
    case Axis::Z: return {Axis::X, Axis::Y};
    }
    return {Axis::X, Axis::Y};
}

std::optional<geometry::Vec3> intersectAxisPlane(const geometry::Ray3& ray, Axis axis, double offset) {
    const double d = get(ray.direction, axis);
    if (std::abs(d) < 1e-12) return std::nullopt;
    const double t = (offset - get(ray.origin, axis)) / d;
    if (!(t >= 0) || !std::isfinite(t)) return std::nullopt;
    geometry::Vec3 p = ray.at(t);
    set(p, axis, offset); // exact on the plane
    return p;
}

DrawPlane drawPlaneOnFace(const PickedFace& face) { return {face.axis, face.offset, face.positive}; }

core::Result<RectanglePanel> planRectanglePanel(const project::Project& project, const DrawPlane& plane,
                                                geometry::Vec3 a, geometry::Vec3 b, const std::string& materialId) {
    const auto [u, v] = planeAxes(plane.axis);
    const double du = std::abs(get(b, u) - get(a, u));
    const double dv = std::abs(get(b, v) - get(a, v));
    if (!std::isfinite(du) || !std::isfinite(dv)) return invalid("The rectangle corners must be finite numbers of mm.");
    if (du < 1.0 || dv < 1.0)
        return invalid("The rectangle is " + mm(du) + " x " + mm(dv) +
                       " mm: drag at least 1 mm in both directions to draw a panel.");
    RectanglePanel out;
    AddPanelRequest& r = out.request;
    r.materialId = materialId;
    r.placement = PanelPlacement::Origin;
    switch (plane.axis) {
    case Axis::Z: // u = X, v = Y
        r.orientation = furniture::PanelOrientation::Horizontal;
        r.length = du;
        r.width = dv;
        break;
    case Axis::X: // u = Y, v = Z
        r.orientation = furniture::PanelOrientation::VerticalSide;
        r.length = dv;
        r.width = du;
        break;
    case Axis::Y: // u = X, v = Z
        r.orientation = furniture::PanelOrientation::VerticalFront;
        r.length = du;
        r.width = dv;
        break;
    }
    auto plan = planAddPanel(project, nullptr, r);
    if (!plan) return plan.error();
    out.plan = plan.value();
    geometry::Vec3 corner;
    set(corner, u, std::min(get(a, u), get(b, u)));
    set(corner, v, std::min(get(a, v), get(b, v)));
    set(corner, plane.axis, plane.growPositive ? plane.offset : plane.offset - out.plan.thickness);
    out.plan.minCorner = corner;
    return out;
}

geometry::Vec3 typedRectangleCorner(const DrawPlane& plane, geometry::Vec3 anchor, geometry::Vec3 current, double u,
                                    double v) {
    const auto [au, av] = planeAxes(plane.axis);
    geometry::Vec3 out = anchor;
    const double su = get(current, au) < get(anchor, au) ? -1.0 : 1.0;
    const double sv = get(current, av) < get(anchor, av) ? -1.0 : 1.0;
    set(out, au, get(anchor, au) + su * std::abs(u));
    set(out, av, get(anchor, av) + sv * std::abs(v));
    set(out, plane.axis, plane.offset);
    return out;
}

core::Result<std::string> applyRectanglePanel(Session& session, const RectanglePanel& panel) {
    const std::string id = nextItemId(session.project(), "panel");
    auto item = makePanelItem(session.project(), id, panel.request, panel.plan);
    if (!item) return item.error();
    auto command = project::commands::addItem(std::move(item).value());
    command.label = {"Draw panel {0}", {id}};
    if (auto r = session.execute(command); !r) return r.error();
    session.selectItem(id);
    return id;
}

core::Result<AddPanelRequest> panelBetweenRequest(const project::Project& project, const project::Resolved& resolved,
                                                  const PickedFace& first, const PickedFace& second,
                                                  geometry::Vec3 click, const std::string& materialId,
                                                  std::optional<furniture::PanelOrientation> orientation,
                                                  double step) {
    if (first.axis != second.axis)
        return invalid("The two faces are not parallel: pick two faces that look at each other across a gap.");
    if (first.itemId == second.itemId)
        return invalid("Both faces belong to the same item '" + first.itemId +
                       "': Panel between fills the gap between two items (use Draw panel inside one item).");
    const Axis gap = first.axis;
    const auto boxA = itemBounds(resolved, first.itemId);
    const auto boxB = itemBounds(resolved, second.itemId);
    if (!boxA || !boxB)
        return core::makeError(core::ErrorCode::NotFound, "An item of the picked faces has no generated geometry.");
    // Any face of each item along the same axis will do (from most views only one inner face is
    // visible): the gap is between the two items' boxes.
    const double gapLo = std::min(get(boxA->max, gap), get(boxB->max, gap));
    const double gapHi = std::max(get(boxA->min, gap), get(boxB->min, gap));
    if (!(gapHi > gapLo))
        return invalid("The two items overlap along " + std::string(gap == Axis::X ? "X" : gap == Axis::Y ? "Y" : "Z") + " (" + mm(gapHi) + " to " +
                       mm(gapLo) + " mm): there is no gap between them to fill.");
    const auto o = orientation.value_or(gap == Axis::Z ? furniture::PanelOrientation::VerticalSide
                                                       : furniture::PanelOrientation::Horizontal);
    const Axis t = thicknessAxis(o);
    if (t == gap) return invalid("A panel whose thickness runs along the gap cannot fill it; choose another orientation.");
    const domain::Material* material = project.libraries.findMaterial(domain::MaterialId(materialId));
    if (!material)
        return core::makeError(core::ErrorCode::NotFound, "Material '" + materialId + "' is not in the project libraries.",
                               materialId);
    const double overlapMin = std::max(get(boxA->min, t), get(boxB->min, t));
    const double overlapMax = std::min(get(boxA->max, t), get(boxB->max, t));
    const double room = std::max(0.0, overlapMax - overlapMin - material->thickness);

    AddPanelRequest r;
    r.materialId = materialId;
    r.orientation = o;
    r.placement = PanelPlacement::FillGap;
    r.referenceIds = {first.itemId, second.itemId};
    // Centred on the click; within one thickness of either end it is flush with that end (a
    // bottom / top is never left a few mm off), elsewhere rounded to `step`.
    double offset = std::clamp(get(click, t) - material->thickness / 2 - overlapMin, 0.0, room);
    if (offset <= material->thickness) offset = 0;
    else if (offset >= room - material->thickness) offset = room;
    else if (step > 0) offset = std::clamp(std::round(offset / step) * step, 0.0, room);
    r.thicknessOffset = offset;
    return r;
}

core::Result<PushPullTarget> pushPullTarget(const project::Project& project, const PickedFace& face) {
    const project::Item* item = project.findItem(face.itemId);
    if (!item)
        return core::makeError(core::ErrorCode::NotFound, "Item '" + face.itemId + "' does not exist.", face.itemId);
    if (item->isCabinet())
        return invalid("'" + item->name() +
                       "' is a cabinet: select it and drag its resize handles; push/pull works on free panels.");
    const geometry::Vec3 normal = unit(face.axis) * (face.positive ? 1.0 : -1.0);
    const geometry::Vec3 local = item->placement().inverse().applyVector(normal);
    PushPullTarget out;
    out.itemId = face.itemId;
    out.normal = normal;
    bool found = false;
    const std::array<std::pair<ResizeAxis, double>, 3> components{
        {{ResizeAxis::X, local.x}, {ResizeAxis::Y, local.y}, {ResizeAxis::Z, local.z}}};
    for (const auto& [axis, value] : components)
        if (std::abs(std::abs(value) - 1.0) < 1e-9) {
            out.axis = axis;
            out.negative = value < 0;
            found = true;
        }
    if (!found) return invalid("'" + item->name() + "' is not placed square to the project axes; push/pull is refused.");
    const auto name = resizeParameter(*item, out.axis);
    if (!name)
        return invalid("This face of '" + item->name() +
                       "' is a board face: the panel's thickness comes from its material and cannot be pulled.");
    const auto value = panelParameter(*item, *name);
    if (!value) return core::makeError(core::ErrorCode::NotFound, "'" + item->name() + "' has no parameter '" + *name + "'.");
    out.parameter = *name;
    out.value = *value;
    return out;
}

core::Result<project::Command> pushPullCommand(const project::Project& project, const PushPullTarget& target,
                                               double distance) {
    const project::Item* item = project.findItem(target.itemId);
    if (!item)
        return core::makeError(core::ErrorCode::NotFound, "Item '" + target.itemId + "' does not exist.", target.itemId);
    const double newValue = target.value + distance;
    if (!std::isfinite(newValue) || !(newValue > 0))
        return invalid("Pushing the face of '" + item->name() + "' by " + mm(distance) + " mm would make its " +
                       target.parameter + " " + mm(newValue) + " mm; it must stay above 0 mm.");
    if (!target.negative || target.axis != ResizeAxis::Z)
        return resizeCommand(project, target.itemId, target.axis, target.negative, newValue);
    // Bottom face: resize from the top, then move the panel down by the change (assembly frame).
    auto resize = resizeCommand(project, target.itemId, ResizeAxis::Z, false, newValue);
    if (!resize) return resize.error();
    auto label = resize.value().label;
    const auto placement = item->placement() * geometry::Transform::translation({0, 0, -distance});
    std::vector<project::Command> list;
    list.push_back(std::move(resize).value());
    list.push_back(project::commands::setPlacement(target.itemId, placement));
    return groupCommands(std::move(label), std::move(list));
}

geometry::Vec3 constrainToAxis(geometry::Vec3 delta, std::optional<Axis> lock) {
    if (!lock) return delta;
    return detail::axisVector(*lock, get(delta, *lock));
}

core::Result<geometry::Vec3> typedMoveDelta(geometry::Vec3 dragDelta, std::optional<Axis> lock, double distance) {
    if (!std::isfinite(distance)) return invalid("The typed distance must be a finite number of mm.");
    if (lock) {
        const double sign = get(dragDelta, *lock) < 0 ? -1.0 : 1.0;
        return detail::axisVector(*lock, sign * distance);
    }
    const double len = geometry::length(dragDelta);
    if (!(len > 1e-9))
        return invalid("Drag in the direction to move first (or lock an axis with X, Y or Z), then type the distance.");
    return dragDelta * (distance / len);
}

core::Result<CopyPlan> moveOrCopyCommand(const project::Project& project, const std::vector<std::string>& itemIds,
                                         geometry::Vec3 delta, bool copy) {
    if (delta.x == 0 && delta.y == 0 && delta.z == 0) return invalid("The move distance is 0 mm: nothing to do.");
    if (copy) {
        auto plan = arrayItemsCommand(project, itemIds, 1, delta);
        if (!plan) return plan.error();
        plan.value().command.label = detail::itemsLabel("Copy", itemIds);
        return plan;
    }
    auto command = translateItemsCommand(project, itemIds, delta);
    if (!command) return command.error();
    CopyPlan plan;
    plan.command = std::move(command).value();
    return plan;
}

core::Result<std::vector<std::string>> applyMoveOrCopy(Session& session, const std::vector<std::string>& itemIds,
                                                       geometry::Vec3 delta, bool copy) {
    auto plan = moveOrCopyCommand(session.project(), itemIds, delta, copy);
    if (!plan) return plan.error();
    // Copies of grouped items are grouped like their originals or join their group (group_actions.hpp).
    if (copy) plan = withGroupCopies(session.project(), itemIds, plan.value());
    if (auto r = session.execute(plan.value().command); !r) return r.error();
    if (!copy) return itemIds;
    session.selectItems(plan.value().newIds);
    return plan.value().newIds;
}

core::Result<project::Command> rotateItemsAboutCommand(const project::Project& project,
                                                       const project::Resolved& resolved,
                                                       const std::vector<std::string>& itemIds, Axis axis,
                                                       double degrees, std::optional<geometry::Vec3> pivot) {
    // Validation (ids, finite angle, cabinets only about Z, generated boxes) and the centre case.
    auto aboutCentre = rotateItemsCommand(project, resolved, itemIds, axis, degrees);
    if (!aboutCentre || !pivot) return aboutCentre;
    if (!std::isfinite(pivot->x) || !std::isfinite(pivot->y) || !std::isfinite(pivot->z))
        return invalid("The rotation pivot must be finite numbers of mm.");
    const auto rot = rotationAbout(axis, degrees, *pivot);
    std::vector<project::Command> list;
    for (const auto& id : itemIds)
        list.push_back(project::commands::setPlacement(id, rot * project.findItem(id)->placement()));
    return groupCommands(detail::itemsLabel("Rotate", itemIds), std::move(list));
}

std::vector<std::string> boxSelectItems(const std::vector<ScreenPartBox>& parts, geometry::Vec2 from,
                                        geometry::Vec2 to) {
    const bool window = to.x >= from.x;
    const geometry::Vec2 lo{std::min(from.x, to.x), std::min(from.y, to.y)};
    const geometry::Vec2 hi{std::max(from.x, to.x), std::max(from.y, to.y)};
    std::vector<std::string> order, rejected, out;
    for (const auto& p : parts) {
        const bool inside = p.min.x >= lo.x && p.min.y >= lo.y && p.max.x <= hi.x && p.max.y <= hi.y;
        const bool touching = p.max.x >= lo.x && p.min.x <= hi.x && p.max.y >= lo.y && p.min.y <= hi.y;
        if (std::find(order.begin(), order.end(), p.itemId) == order.end()) order.push_back(p.itemId);
        const bool hit = window ? inside : touching;
        if (window && !hit) rejected.push_back(p.itemId);
        if (hit && std::find(out.begin(), out.end(), p.itemId) == out.end()) out.push_back(p.itemId);
    }
    std::vector<std::string> result;
    for (const auto& id : order)
        if (std::find(out.begin(), out.end(), id) != out.end() &&
            std::find(rejected.begin(), rejected.end(), id) == rejected.end())
            result.push_back(id);
    return result;
}

} // namespace fos::app
