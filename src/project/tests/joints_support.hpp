// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
// Panel scenes for the joint tests (all pb18, T = 18, identity item placement).
#include "fos/furniture/panel.hpp"
#include "fos/project/joint_commands.hpp"
#include "test_support.hpp"

namespace fos::project::test {

/// Panel item `id` (part "<id>/panel") whose box starts at (x, y, z); see furniture panel.hpp:
/// Horizontal = length along X, width along Y, 18 along Z; VerticalSide = 18 along X, width
/// along Y, length along Z.
inline Item panelItem(const std::string& id, furniture::PanelOrientation o, double length, double width, double x,
                      double y, double z) {
    PanelItem p;
    p.id = domain::AssemblyId(id);
    p.panel = furniture::makePanel(domain::PartId(id + "/panel"), id, domain::MaterialId(defaults::kParticleboard18));
    p.panel.orientation = o;
    for (auto [k, v] : {std::pair{"length", length}, std::pair{"width", width}, std::pair{"x", x}, std::pair{"y", y},
                        std::pair{"z", z}})
        EXPECT_TRUE(p.panel.parameters.setValue(k, v).ok()) << k;
    Item item;
    item.definition = std::move(p);
    return item;
}

/// Side x 0..18, y 0..560, z 0..720; top x 0..800, y 0..560, z 720..738 (resting on the side).
inline Project sideAndTop() {
    Project p = newProject(meta());
    p.items.push_back(panelItem("side", furniture::PanelOrientation::VerticalSide, 720, 560, 0, 0, 0));
    p.items.push_back(panelItem("top", furniture::PanelOrientation::Horizontal, 800, 560, 0, 0, 720));
    return p;
}

inline std::vector<const domain::Hole*> holesOf(const domain::Part& part) {
    std::vector<const domain::Hole*> out;
    for (const auto& op : part.operations)
        if (const auto* h = std::get_if<domain::Hole>(&op.shape)) out.push_back(h);
    return out;
}

} // namespace fos::project::test
