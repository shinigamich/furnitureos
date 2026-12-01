// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// GROUP COMPONENTS: a whole group (custom assembly with its items, nested groups, parameters
/// and bindings) saved in the existing component library (components.hpp, `.foscomp` files),
/// so a maker builds a parametric library of his own furniture from free panels.
///
/// STORAGE (no format change). A group component is an ordinary component record whose
///   * `definition` is the group's first item (older readers see a valid one-item component);
///   * `library` embeds the entries referenced by ALL its items;
///   * extensible component object carries the extra key "assembly" (kGroupComponentKey):
///     { "root": <group id>, "items": [Item...], "groups": [Group...] } with item placements
///     relative to the group origin (minimum corner of the group's bounding box, project axes).
/// Inserting it creates new items "<newGroupId>.<k>" (k = 1, 2, ... in stored order), nested
/// groups "<newGroupId>.g<k>" and the group `newGroupId`; parameters and bindings stay editable.
#include "fos/project/components.hpp"
#include "fos/project/group.hpp"

#include <string>
#include <vector>

namespace fos::project {

/// Component::extra key of the group content.
inline constexpr const char* kGroupComponentKey = "assembly";

/// True when `component.extra` holds a group (kGroupComponentKey).
bool isGroupComponent(const Component& component);

/// Decoded group content of a group component.
struct GroupComponentContent {
    std::string root;           ///< Id of the outermost group (as captured).
    std::vector<Item> items;    ///< Placements relative to the group origin.
    std::vector<Group> groups;  ///< root first, then nested groups.
};

/// Strict decode of extra["assembly"] (ParseError with a JSON pointer below `path`, e.g.
/// "/payload/components/0/assembly/items/2/..."), plus: every library id an item references is
/// embedded in component.library; group member / binding ids refer to stored items or groups.
core::Result<GroupComponentContent> groupComponentContent(const Component& component, std::string_view path = "");

/// Captures group `groupId` (any level; it becomes the root) as a component. `meta` defaults as
/// in makeComponent(): name = group name, id = "comp." + slug, preview size = group box size.
/// Errors: NotFound (no group, a referenced library entry missing), InvalidArgument (an item
/// of the group cannot be generated).
core::Result<Component> makeGroupComponent(const Project& project, const std::string& groupId,
                                           formats::ComponentMeta meta);

/// Undoable command inserting a group component: merges the embedded library once (same rules
/// and RenameWithNewId ids as insertComponent(component, "<newGroupId>.1", ...)), adds every
/// item with placement = `placement` * stored placement and the groups (root = `newGroupId`,
/// named component.meta.name). Errors: InvalidArgument (not a group component, empty id,
/// non-rigid placement, an item that cannot be generated), AlreadyExists (an id in use).
/// Label "Insert component {0} as {1}".
Command insertGroupComponent(Component component, std::string newGroupId, geometry::Transform placement,
                             formats::ConflictPolicy policy);

} // namespace fos::project
