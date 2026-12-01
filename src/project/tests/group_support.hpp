// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
// A box carcass built from four free panels and grouped with parameters (group tests).
#include "fos/furniture/panel.hpp"
#include "fos/project/group_commands.hpp"
#include "test_support.hpp"

namespace fos::project::test {

inline Item freePanel(const std::string& id, furniture::PanelOrientation orientation) {
    PanelItem p;
    p.id = domain::AssemblyId(id);
    p.panel = furniture::makePanel(domain::PartId(id + "/panel"), id, domain::MaterialId(defaults::kParticleboard18));
    p.panel.orientation = orientation;
    Item item;
    item.definition = std::move(p);
    return item;
}

/// Project with panels left, right (VerticalSide), bottom, top (Horizontal) and a loose shelf
/// "extra" (ungrouped), all at their makePanel defaults (600 x 300 at the origin).
inline Project boxPanels() {
    Project p = newProject(meta());
    p.items.push_back(freePanel("left", furniture::PanelOrientation::VerticalSide));
    p.items.push_back(freePanel("right", furniture::PanelOrientation::VerticalSide));
    p.items.push_back(freePanel("bottom", furniture::PanelOrientation::Horizontal));
    p.items.push_back(freePanel("top", furniture::PanelOrientation::Horizontal));
    p.items.push_back(freePanel("extra", furniture::PanelOrientation::Horizontal));
    return p;
}

inline std::vector<parametric::ParameterDef> boxParameters() {
    using parametric::ParameterDef;
    return {ParameterDef::constant("width", 600), ParameterDef::constant("height", 720),
            ParameterDef::constant("depth", 500), ParameterDef::constant("thickness", 18)};
}

/// Executes the grouping of the four carcass panels as "box" with the bindings
///   sides:  length = height, width = depth; right.x = width - thickness
///   bottom/top: length = width - 2 * thickness, width = depth, x = thickness; top.z = height - thickness
inline void groupBox(Document& doc) {
    auto r = doc.execute(commands::createGroup({"left", "right", "bottom", "top"}, "box", "Box", boxParameters()));
    ASSERT_TRUE(r.ok()) << r.error().message;
    const std::vector<GroupBinding> bindings = {
        {"left", "length", "height"},          {"left", "width", "depth"},
        {"right", "length", "height"},         {"right", "width", "depth"},
        {"right", "x", "width - thickness"},   {"bottom", "length", "width - 2 * thickness"},
        {"bottom", "width", "depth"},          {"bottom", "x", "thickness"},
        {"top", "length", "width - 2 * thickness"}, {"top", "width", "depth"},
        {"top", "x", "thickness"},             {"top", "z", "height - thickness"}};
    for (const auto& b : bindings) {
        auto rb = doc.execute(commands::setGroupBinding("box", b));
        ASSERT_TRUE(rb.ok()) << rb.error().message;
    }
}

inline double panelParameter(const Project& p, const std::string& id, const std::string& name) {
    auto v = p.findItem(id)->panel()->panel.parameters.value(name);
    EXPECT_TRUE(v.ok());
    return v.ok() ? v.value() : -1.0;
}

} // namespace fos::project::test
