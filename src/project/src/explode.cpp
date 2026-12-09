// SPDX-License-Identifier: AGPL-3.0-only
// "Convert to panels" of a whole item (explode.hpp): panel items, the group, hardware, joints,
// bindings of enclosing groups, and the undoable command.
#include "fos/project/explode.hpp"

#include "fos/project/group.hpp"
#include "fos/project/resolve.hpp"

#include <algorithm>
#include <set>

namespace fos::project {
namespace {

std::set<std::string> usedIds(const Project& p) {
    std::set<std::string> used;
    for (const Item& i : p.items) used.insert(i.id());
    for (const Group& g : p.groups) used.insert(g.id);
    return used;
}

std::string freshId(const std::string& base, std::size_t& next, std::set<std::string>& used) {
    for (;; ++next) {
        std::string id = base + "." + std::to_string(next);
        if (used.insert(id).second) {
            ++next;
            return id;
        }
    }
}

} // namespace

bool canExplode(const Project& project, const std::string& itemId) {
    const Item* item = project.findItem(itemId);
    return item != nullptr && item->isCabinet();
}

core::Result<ExplodeResult> explodeItem(Project& project, const std::string& itemId) {
    const Item* item = project.findItem(itemId);
    if (item == nullptr)
        return core::makeError(core::ErrorCode::NotFound, "The project has no furniture item \"" + itemId + "\".", itemId);
    if (!item->isCabinet())
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "\"" + item->name() + "\" is already a free panel; there is nothing to convert.", itemId);
    const std::string name = item->name();
    auto assembly = generateItem(project, itemId);
    if (!assembly)
        return core::makeError(assembly.error().code,
                               "\"" + name + "\" cannot be converted to panels because it cannot be generated: " +
                                   assembly.error().message,
                               itemId);
    const domain::Assembly& a = assembly.value();
    if (a.parts.empty())
        return core::makeError(core::ErrorCode::InvalidArgument, "\"" + name + "\" has no parts to convert.", itemId);

    ExplodeResult out;
    out.groupId = itemId;
    std::set<std::string> used = usedIds(project);
    std::size_t next = 1;
    std::vector<Item> panels;
    for (const domain::Part& part : a.parts) {
        auto panel = panelFromPart(part, a.placement, project.libraries, freshId(itemId, next, used));
        if (!panel) return panel.error();
        out.itemOfPart[part.id.str()] = panel.value().id.str();
        out.panelItemIds.push_back(panel.value().id.str());
        out.convertedOperations += static_cast<int>(part.operations.size());
        panels.push_back(Item{std::move(panel.value()), {}});
    }
    // Fittings: carried by the first new panel they name (positions into that panel's frame).
    for (const domain::HardwareInstance& hw : a.hardware) {
        std::size_t owner = 0;
        for (const auto& pid : hw.parts)
            if (const auto it = out.itemOfPart.find(pid.str()); it != out.itemOfPart.end()) {
                owner = static_cast<std::size_t>(
                    std::find(out.panelItemIds.begin(), out.panelItemIds.end(), it->second) - out.panelItemIds.begin());
                break;
            }
        PanelItem& carrier = *panels[owner].panel();
        domain::HardwareInstance copy = hw;
        copy.position = carrier.placement.inverse().applyPoint(a.placement.applyPoint(hw.position));
        carrier.hardware.push_back(std::move(copy));
        ++out.carriedHardware;
    }

    // Items: the panels take the cabinet's place.
    const auto at = std::find_if(project.items.begin(), project.items.end(), [&](const Item& i) { return i.id() == itemId; });
    const auto pos = at - project.items.begin();
    project.items.erase(at);
    project.items.insert(project.items.begin() + pos, std::make_move_iterator(panels.begin()),
                         std::make_move_iterator(panels.end()));

    // Bindings of enclosing groups that drove the cabinet cannot drive free panels.
    for (Group& g : project.groups) {
        auto& list = g.bindings;
        for (const GroupBinding& b : list)
            if (b.target == itemId) out.droppedBindings.push_back({g.id, b});
        list.erase(std::remove_if(list.begin(), list.end(), [&](const GroupBinding& b) { return b.target == itemId; }),
                   list.end());
    }
    // The group takes the cabinet's id, so an enclosing group's member list stays valid as it is.
    Group group;
    group.id = itemId;
    group.name = name;
    group.members = out.panelItemIds;
    project.groups.push_back(std::move(group));

    // Joints on parts of the cabinet now join the panel items.
    for (Joint& j : project.joints)
        for (JointEnd* end : {&j.a, &j.b})
            if (end->item == itemId)
                if (const auto it = out.itemOfPart.find(end->part); it != out.itemOfPart.end()) end->item = it->second;
    return out;
}

namespace commands {

Command explodeToPanels(std::string itemId) {
    Command c;
    c.label = {"Convert {0} to panels", {itemId}};
    c.apply = [itemId](Project& p) -> core::Result<Affected> {
        auto r = explodeItem(p, itemId);
        if (!r) return r.error();
        Affected a;
        a.items.push_back(itemId);
        for (const auto& id : r.value().panelItemIds) a.items.push_back(id);
        return a;
    };
    return c;
}

} // namespace commands
} // namespace fos::project
