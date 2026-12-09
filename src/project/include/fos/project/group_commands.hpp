// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Undoable commands on GROUPS (group_types.hpp, group.hpp). Each is one project::Command, so
/// one user action = one undo step (Document::execute). A group parameter change applies every
/// binding of the group (and, through bound nested-group parameters, of nested groups) inside
/// the SAME command: all bound items change together or nothing changes.
/// Label keys (English, {n} placeholders) are listed in the app's translation table.
#include "fos/project/commands.hpp"
#include "fos/project/group.hpp"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace fos::project::commands {

/// Creates group `groupId` named `name` holding `memberIds` (items and/or groups, in this order)
/// with the given group parameters. All members must exist, be distinct and share the same
/// parent group (or none); the new group takes the place of the first member in that parent
/// (nesting). Errors: InvalidArgument (no members, empty / used id, members from different
/// groups, invalid parameters), NotFound (unknown member). Label "Group {0}" ({0} = name).
Command createGroup(std::vector<std::string> memberIds, std::string groupId, std::string name,
                    std::vector<parametric::ParameterDef> parameters = {});
/// Dissolves the group: its members take its place in its parent (or become top level); its
/// bindings and the bindings of ancestors that target the group are dropped. Item values stay.
/// Label "Ungroup {0}".
Command ungroup(std::string groupId);
/// Label "Rename group {0} to {1}".
Command renameGroup(std::string groupId, std::string name);
/// Removes the group, every nested group and every member item (with their assembly-drawing
/// edits), as one step. Label "Delete group {0}".
Command removeGroupWithMembers(std::string groupId);

/// Defines a new group parameter or replaces the definition of an existing one (constant or
/// expression, bounds, kind), then applies the group's bindings. Graph errors (unknown names,
/// cycles, bounds) and binding errors refuse the change. mergeKey "group-parameter:<g>:<name>".
/// Label "Set {1} of group {0} to {2}".
Command setGroupParameter(std::string groupId, parametric::ParameterDef definition);
/// Constant value of an existing group parameter (keeps its metadata), then applies bindings.
/// mergeKey "group-parameter:<g>:<name>" (slider drags merge into one undo step).
Command setGroupParameterValue(std::string groupId, std::string name, double value);
/// Removes a group parameter. Fails naming the users when other group parameters or bindings
/// reference it. Label "Remove parameter {1} of group {0}".
Command removeGroupParameter(std::string groupId, std::string name);

/// Adds or replaces (same target and parameter) a binding, then applies all bindings of the
/// group. Errors: the target is not inside the group, has no such parameter, the expression does
/// not parse / references a non-group name / cannot be evaluated, or the bound item cannot take
/// the value (e.g. a panel length <= 0). Label "Bind {2} of {1} in group {0}".
Command setGroupBinding(std::string groupId, GroupBinding binding);
/// Removes the binding (the target keeps its current value). NotFound when absent.
/// Label "Unbind {2} of {1} in group {0}".
Command removeGroupBinding(std::string groupId, std::string target, std::string parameter);
/// Re-applies every binding of the group (after edits made outside the group).
/// Label "Apply parameters of group {0}".
Command applyGroupParameters(std::string groupId);

/// After a copy tool created item copies, groups the copies like their originals. Each map of
/// `generations` is one complete copy (source item id -> copy item id); for every group whose
/// items are ALL copied in that generation (outermost such groups; nested groups follow) a
/// group copy is created with a fresh id (freeGroupId), name "<name> <n>" (first unused n >= 2),
/// the same parameters, and its bindings retargeted to the copies. Groups not fully copied are
/// ignored. Label "Group copies". Applies to the project state after the copies were added.
Command copyGroups(std::vector<std::map<std::string, std::string>> generations);

/// Appends items / groups that belong to no group yet to the members of group `groupId` (e.g. a
/// copy of one panel of a converted cabinet joins that cabinet's group). Errors: NotFound (group
/// or member), InvalidArgument (empty list, duplicates, a member already in a group, a member that
/// contains the group). Label "Add to group {0}".
Command addGroupMembers(std::string groupId, std::vector<std::string> memberIds);

} // namespace fos::project::commands
