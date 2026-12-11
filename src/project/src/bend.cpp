// SPDX-License-Identifier: AGPL-3.0-only
// Bent free panels (bend.hpp, ADR-0009).
#include "fos/project/bend.hpp"

#include "fos/furniture/panel.hpp"

#include <cmath>

namespace fos::project {
namespace {

core::Error noItem(const std::string& id) {
    return core::makeError(core::ErrorCode::NotFound, "The project has no furniture item \"" + id + "\".", id);
}

core::Error notPanel(const std::string& id) {
    return core::makeError(core::ErrorCode::InvalidArgument, "Item \"" + id + "\" is a cabinet, not a panel.", id);
}

core::Result<double> thicknessOf(const Project& project, const furniture::PanelDefinition& panel) {
    const domain::Material* m = project.libraries.findMaterial(panel.material);
    if (m == nullptr)
        return core::makeError(core::ErrorCode::NotFound,
                               "Material \"" + panel.material.str() + "\" is not in the project library.",
                               panel.material.str());
    return m->thickness;
}

} // namespace

core::Result<std::optional<PanelBendInfo>> panelBend(const Project& project, const std::string& itemId) {
    const Item* item = project.findItem(itemId);
    if (item == nullptr) return noItem(itemId);
    const PanelItem* panel = item->panel();
    if (panel == nullptr) return notPanel(itemId);
    if (!panel->panel.bend) return std::optional<PanelBendInfo>{};
    auto thickness = thicknessOf(project, panel->panel);
    if (!thickness) return thickness.error();
    PanelBendInfo info;
    info.bend = *panel->panel.bend;
    info.thickness = thickness.value();
    if (auto length = panel->panel.parameters.value(furniture::panel_param::kLength); length) info.length = length.value();
    const parametric::ParameterDef* def = panel->panel.parameters.find(furniture::panel_param::kLength);
    info.lengthIsExpression = def != nullptr && def->isExpression();
    info.arcLength = domain::bendArcLength(info.bend, info.thickness);
    info.straightAfter = domain::bendStraightAfter(info.bend, info.length, info.thickness);
    return std::optional<PanelBendInfo>(info);
}

namespace commands {

Command setPanelBend(std::string itemId, std::optional<domain::PartBend> bend, std::optional<double> straightAfter) {
    Command c;
    c.label = {bend ? "Bend panel {0}" : "Remove bend of panel {0}", {itemId}};
    c.apply = [itemId, bend, straightAfter](Project& p) -> core::Result<Affected> {
        Item* item = p.findItem(itemId);
        if (item == nullptr) return noItem(itemId);
        if (item->panel() == nullptr) return notPanel(itemId);
        furniture::PanelDefinition panel = item->panel()->panel;
        panel.bend = bend;
        if (bend && straightAfter) {
            if (!std::isfinite(*straightAfter) || *straightAfter < 0)
                return core::makeError(core::ErrorCode::InvalidArgument,
                                       "The straight part after the bend must be 0 or more (is " +
                                           core::formatLength(*straightAfter, 3) + " mm).",
                                       itemId);
            const parametric::ParameterDef* def = panel.parameters.find(furniture::panel_param::kLength);
            if (def != nullptr && def->isExpression())
                return core::makeError(core::ErrorCode::InvalidArgument,
                                       "The length of panel \"" + itemId +
                                           "\" is an expression; set the straight parts through the length expression.",
                                       itemId);
            auto thickness = thicknessOf(p, panel);
            if (!thickness) return thickness.error();
            const double length = domain::bendDevelopedLength(*bend, thickness.value(), *straightAfter);
            if (auto r = panel.parameters.setValue(furniture::panel_param::kLength, length); !r) return r.error();
        }
        if (auto generated = furniture::generatePanel(panel, p.libraries); !generated) return generated.error();
        item->panel()->panel = std::move(panel);
        Affected a;
        a.items = {itemId};
        return a;
    };
    return c;
}

} // namespace commands
} // namespace fos::project
