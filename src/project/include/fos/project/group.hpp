// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Queries, structural checks and parameter propagation of GROUPS (custom assemblies,
/// group_types.hpp). Undoable commands are in group_commands.hpp, the grouped engineering model
/// (one assembly per group) in assembly_model.hpp, group components in assembly_component.hpp.
///
/// DESIGN. A group does not own geometry: its members stay ordinary project items with their
/// own placements, so every existing item tool (move, rotate, delete, mirror, array, inspectors,
/// viewport picking) keeps working and acts on a group by acting on all its member items.
/// resolve() still yields one assembly per ITEM (stable ids for selection and drawings);
/// assemblyModel() derives the model in which each top-level group is ONE assembly.
#include "fos/core/diagnostic.hpp"
#include "fos/core/result.hpp"
#include "fos/project/project.hpp"

#include <set>
#include <string>
#include <vector>

namespace fos::project {

/// Largest number of groups of one project, and of members of one group.
namespace limits {
inline constexpr std::size_t kMaxGroups = 1000;
inline constexpr std::size_t kMaxGroupMembers = 1000;
inline constexpr std::size_t kMaxGroupBindings = 2000;
} // namespace limits

/// Id of the group that lists `id` (an item or group id) as a direct member; empty when none.
std::string parentGroupOf(const Project& project, const std::string& id);
/// `groupId` and its ancestors, innermost first (empty when `groupId` is not a group).
std::vector<std::string> groupChain(const Project& project, const std::string& groupId);
/// Outermost group containing item / group `id` (directly or nested); empty when ungrouped.
/// For a top-level group it is the group itself.
std::string topLevelGroupOf(const Project& project, const std::string& id);
/// Every ITEM id inside the group, recursively, in member order (depth first).
std::vector<std::string> groupItems(const Project& project, const std::string& groupId);
/// Every nested group id inside the group, recursively (depth first, not the group itself).
std::vector<std::string> nestedGroups(const Project& project, const std::string& groupId);
/// True when `id` (item or group) is `groupId` itself or lies inside it at any depth.
bool isInsideGroup(const Project& project, const std::string& groupId, const std::string& id);
/// Groups that are nobody's member, project order.
std::vector<std::string> topLevelGroups(const Project& project);

/// Names of the parameters a binding may target on `target` (an item's graph or a group's
/// graph), sorted; empty when the id is unknown.
std::vector<std::string> bindableParameters(const Project& project, const std::string& target);

/// Structural rules (InvalidArgument / ConstraintViolation naming the group and the id):
/// group ids non-empty, unique and different from every item id; at most limits::kMaxGroups
/// groups, kMaxGroupMembers members, kMaxGroupBindings bindings per group; every member an
/// existing item or group id, listed once; nobody a member of two groups; no group inside
/// itself (cycle); every binding target inside its group, unique per (target, parameter), with
/// an expression that parses and references only parameters of its own group.
/// Called by validateStructure(), so every command and every loaded file obeys it.
core::Result<void> checkGroups(const Project& project);

/// Non-structural findings (Warning, entity = group id), e.g. a binding whose target parameter
/// no longer exists (project.group.binding_target_missing) or whose current value differs from
/// the bound expression (project.group.binding_stale, after an edit outside the group).
core::Diagnostics groupDiagnostics(const Project& project);

/// Value of `binding.expression` over the group's parameters (parse / reference / math errors
/// as InvalidArgument naming the group, target and parameter).
core::Result<double> evaluateBinding(const Group& group, const GroupBinding& binding);

/// Writes every binding of group `groupId` into its targets (items through the same rules as
/// commands::setParameter; nested groups as constant parameters, whose own bindings are then
/// applied recursively). Appends the ids of the changed items to `changedItems` (no duplicates).
/// The first failure aborts with an error naming the group, the target and the parameter; the
/// caller (a command) then discards the project copy, so nothing changes.
core::Result<void> applyGroupBindings(Project& project, const std::string& groupId,
                                      std::vector<std::string>& changedItems);

/// Removes item or group `id` from its parent group's member list and drops the bindings that
/// target it; a group left without members is removed as well (recursively up the chain).
/// No-op when `id` is in no group. Used by commands::removeItem (and ungroup / delete).
void detachFromGroups(Project& project, const std::string& id);

/// "<prefix><n>" with the smallest n >= 1 that is neither an item nor a group id.
std::string freeGroupId(const Project& project, const std::string& prefix = "group");

} // namespace fos::project
