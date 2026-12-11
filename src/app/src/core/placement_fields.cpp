// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/placement_fields.hpp"

#include "fos/app/edit_tools.hpp"
#include "fos/app/parameter_rows.hpp"
#include "fos/app/session.hpp"
#include "fos/project/profile_item.hpp"

#include <algorithm>
#include <cmath>

namespace fos::app {

namespace {

core::Error invalid(std::string message) { return core::makeError(core::ErrorCode::InvalidArgument, std::move(message)); }

constexpr double kPi = 3.14159265358979323846;

double degrees(double rad) {
    double d = rad * 180.0 / kPi;
    if (std::abs(d - std::round(d)) < 1e-9) d = std::round(d);
    if (d <= -180.0) d += 360.0;
    if (d > 180.0) d -= 360.0;
    if (d == 0.0) d = 0.0; // no "-0"
    return d;
}

const parametric::ParameterGraph* graphOf(const project::Item& item) {
    if (const auto* cab = item.cabinet()) return &cab->parameters;
    if (const auto* panel = item.panel()) return &panel->panel.parameters;
    return nullptr;
}

double parameterValue(const project::Item& item, const std::string& name) {
    const auto* g = graphOf(item);
    if (!g) return 0;
    const auto v = g->evaluate(name);
    return v ? v.value() : 0;
}

} // namespace

EulerAngles eulerAngles(const geometry::Transform& t) {
    // R = Rz(a) Ry(b) Rx(c); columns of R are the child axes: xAxis = (ca cb, sa cb, -sb),
    // yAxis.z = cb sc, zAxis.z = cb cc.
    EulerAngles e;
    const double sb = std::clamp(-t.xAxis.z, -1.0, 1.0);
    if (std::abs(sb) > 1 - 1e-12) {
        // Gimbal lock: only a + c (or a - c) is defined; put it into z.
        e.y = sb > 0 ? 90.0 : -90.0;
        e.x = 0;
        e.z = degrees(std::atan2(-t.yAxis.x, t.yAxis.y));
        return e;
    }
    e.y = degrees(std::asin(sb));
    e.z = degrees(std::atan2(t.xAxis.y, t.xAxis.x));
    e.x = degrees(std::atan2(t.yAxis.z, t.zAxis.z));
    return e;
}

geometry::Transform rotationFromEuler(EulerAngles a) {
    const geometry::Vec3 o{0, 0, 0};
    return rotationAbout(Axis::Z, a.z, o) * rotationAbout(Axis::Y, a.y, o) * rotationAbout(Axis::X, a.x, o);
}

std::optional<PlacementView> placementView(const project::Project& project, const project::Resolved& resolved,
                                           const std::string& itemId) {
    const project::Item* item = project.findItem(itemId);
    if (!item) return std::nullopt;
    const auto box = itemBounds(resolved, itemId);
    if (!box) return std::nullopt;
    PlacementView v;
    v.min = box->min;
    v.size = box->max - box->min;
    v.rotation = eulerAngles(item->placement());
    if (const auto* panel = item->panel()) {
        v.freePanel = true;
        v.length = parameterValue(*item, "length");
        v.width = parameterValue(*item, "width");
        if (const domain::Material* m = resolved.model.findMaterial(panel->panel.material)) v.thickness = m->thickness;
    } else if (const auto* prof = item->profile()) {
        v.profile = true;
        v.length = prof->length;
    }
    return v;
}

core::Result<double> evaluatePlacementInput(const project::Project& project, const std::string& itemId,
                                            const QString& text) {
    if (text.trimmed().isEmpty()) return invalid("Type a number or an expression such as 600-18.");
    if (const auto plain = parsePlainNumber(text)) return *plain;
    const project::Item* item = project.findItem(itemId);
    if (!item) return core::makeError(core::ErrorCode::NotFound, "Item '" + itemId + "' does not exist.", itemId);
    const auto* graph = graphOf(*item);
    if (!graph) return invalid("Item '" + itemId + "' has no parameters to evaluate '" + text.toStdString() + "'.");
    QString expr = text.trimmed();
    if (expr.endsWith(QStringLiteral("mm"), Qt::CaseInsensitive)) expr = expr.chopped(2).trimmed();
    return graph->evaluate(expr.toStdString());
}

core::Result<project::Command> placementCommand(const project::Project& project, const project::Resolved& resolved,
                                                const std::string& itemId, PlacementField field, double value) {
    const project::Item* item = project.findItem(itemId);
    if (!item) return core::makeError(core::ErrorCode::NotFound, "Item '" + itemId + "' does not exist.", itemId);
    if (!std::isfinite(value)) return invalid("The value must be a finite number.");
    const auto box = itemBounds(resolved, itemId);
    if (!box)
        return core::makeError(core::ErrorCode::NotFound,
                               "'" + item->name() + "' has no generated geometry to place; fix its errors first.",
                               itemId);
    switch (field) {
    case PlacementField::X:
    case PlacementField::Y:
    case PlacementField::Z: {
        geometry::Vec3 min = box->min;
        (field == PlacementField::X ? min.x : field == PlacementField::Y ? min.y : min.z) = value;
        return moveItemsToCommand(project, resolved, {itemId}, min);
    }
    case PlacementField::RotateX:
    case PlacementField::RotateY:
    case PlacementField::RotateZ: {
        if (field != PlacementField::RotateZ && item->isCabinet())
            return invalid("'" + item->name() +
                           "' is a cabinet: cabinets can only be rotated about the vertical (Z) axis; "
                           "rotation about X or Y is for free panels.");
        const geometry::Transform& old = item->placement();
        EulerAngles a = eulerAngles(old);
        (field == PlacementField::RotateX ? a.x : field == PlacementField::RotateY ? a.y : a.z) = value;
        geometry::Transform oldRotation = old;
        oldRotation.origin = {0, 0, 0};
        const geometry::Vec3 c = box->center();
        const geometry::Transform turn = geometry::Transform::translation(c) * rotationFromEuler(a) *
                                         oldRotation.inverse() * geometry::Transform::translation(-c);
        auto command = project::commands::setPlacement(itemId, turn * old);
        return groupCommands({"Rotate {0}", {itemId}}, {std::move(command)});
    }
    case PlacementField::Length:
    case PlacementField::Width:
        if (item->profile() && field == PlacementField::Length)
            return project::commands::setParameter(itemId, project::kProfileLengthParameter, value);
        if (item->profile())
            return invalid("'" + item->name() + "' is a profile: its section sets the width; change the section.");
        if (!item->panel())
            return invalid("'" + item->name() +
                           "' is a cabinet: change its width, height and depth in the parameters below.");
        return project::commands::setParameter(itemId, field == PlacementField::Length ? "length" : "width", value);
    }
    return invalid("Unknown placement field.");
}

core::Result<void> applyPlacementInput(Session& session, const std::string& itemId, PlacementField field,
                                       const QString& text) {
    const project::Resolved* resolved = session.resolved();
    if (!resolved) return invalid("The project cannot be resolved: " + session.resolveError());
    const auto value = evaluatePlacementInput(session.project(), itemId, text);
    if (!value) return value.error();
    if (const auto view = placementView(session.project(), *resolved, itemId)) {
        double current = 0;
        switch (field) {
        case PlacementField::X: current = view->min.x; break;
        case PlacementField::Y: current = view->min.y; break;
        case PlacementField::Z: current = view->min.z; break;
        case PlacementField::RotateX: current = view->rotation.x; break;
        case PlacementField::RotateY: current = view->rotation.y; break;
        case PlacementField::RotateZ: current = view->rotation.z; break;
        case PlacementField::Length: current = view->length; break;
        case PlacementField::Width: current = view->width; break;
        }
        if (std::abs(current - value.value()) < 1e-9) return {};
    }
    const auto command = placementCommand(session.project(), *resolved, itemId, field, value.value());
    if (!command) return command.error();
    return session.execute(command.value());
}

} // namespace fos::app
