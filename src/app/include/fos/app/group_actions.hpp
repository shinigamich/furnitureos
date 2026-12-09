// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Widget-free group (custom assembly) actions of the application: Group (Ctrl+G), Ungroup
/// (Ctrl+Shift+G), group selection through the Session selection model (a group is selected
/// by selecting all its member items, so every existing item tool acts on the whole group),
/// group-aware copies, group components and per-group production reports.
/// See project/group.hpp for the data model. Lengths are mm, project frame.
#include "fos/app/edit_tools.hpp"
#include "fos/app/session.hpp"
#include "fos/project/assembly_component.hpp"
#include "fos/project/group_commands.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace fos::app {

/// Members a new group of the selected items gets: each selected item is replaced by its
/// outermost ancestor group whose items are all selected (so Ctrl+G on a selected group and
/// further items nests that group), duplicates removed, selection order.
std::vector<std::string> groupingMembers(const project::Project& project, const std::vector<std::string>& itemIds);

/// The smallest group whose items are exactly `itemIds` (order ignored); empty when none.
std::string selectedGroup(const project::Project& project, const std::vector<std::string>& itemIds);

/// Group the group inspector shows: selectedGroup(), else the innermost group containing all
/// selected items; empty when the selection is empty or not inside one group.
std::string contextGroup(const project::Project& project, const std::vector<std::string>& itemIds);

/// Default parameters of a new group: width, height, depth = size of the union box of the
/// items' generated assemblies along X, Z, Y (Length, mm). Empty without a resolved model.
std::vector<parametric::ParameterDef> defaultGroupParameters(const project::Resolved* resolved,
                                                             const std::vector<std::string>& itemIds);

/// Stretch bindings of a new group (a HEURISTIC, as the stretch rule of panel CAD programs), so
/// that changing the group's width / depth / height resizes a carcass built from free panels.
/// For each FREE PANEL among `itemIds` whose placement has no rotation and whose bound
/// parameters are constants, per axis (X width, Y depth, Z height) with the union box
/// [g0, g1] of the items (size G, middle c) and the panel's box [m0, m1]:
///  * the panel crosses the middle (m0 < c < m1) and has a size parameter along the axis
///    (length / width by orientation, never the thickness): that parameter = "<P> - (G - size)";
///  * otherwise, when its middle lies above c: its position parameter (x / y / z) =
///    "<P> - (G - position)" (it moves with the far side);
///  * otherwise nothing (it stays with the near side).
/// The expressions evaluate to the current values, so grouping changes nothing. Item order.
std::vector<project::GroupBinding> stretchBindings(const project::Project& project, const project::Resolved& resolved,
                                                   const std::vector<std::string>& itemIds);

/// Groups the selected items (one undo step) as "<name>" (empty name = "Group <n>") with
/// defaultGroupParameters() and stretchBindings(); the selection is kept. Returns the new
/// group id.
core::Result<std::string> groupSelection(Session& session, const std::string& name = {});
/// Ungroups selectedGroup() of the selection, else the group of the single selected item.
core::Result<void> ungroupSelection(Session& session);
/// Selects every item of the group (NotFound for an unknown group).
core::Result<void> selectGroup(Session& session, const std::string& groupId);

/// Wraps a copy plan (duplicate / mirror / array of `sourceIds`, plan.newIds in source order,
/// `newIds.size() / sourceIds.size()` copies per source) so that complete copies of groups
/// are grouped like the originals (project::commands::copyGroups) in the same undo step, and
/// copies of single members of a group (a part copied out of a converted cabinet) join their
/// source's group.
/// Returns the plan unchanged when no source is grouped or the sizes do not match.
CopyPlan withGroupCopies(const project::Project& project, const std::vector<std::string>& sourceIds, CopyPlan plan);

/// makeGroupComponent written to `folder`/componentFileName(id) (as saveItemAsComponent).
core::Result<std::filesystem::path> saveGroupAsComponent(const project::Project& project, const std::string& groupId,
                                                         formats::ComponentMeta meta,
                                                         const std::filesystem::path& folder, bool overwrite = false);
/// Inserts a group component at x = Session::rightEdge() as group freeGroupId(project) and
/// selects its items. Returns the new group id.
core::Result<std::string> insertGroupComponentIntoSession(Session& session, const project::Component& component,
                                                          formats::ConflictPolicy policy);

/// Plain-text production summary of one group (part list with finished and cut sizes, mm).
core::Result<QString> groupProductionText(const project::Project& project, const project::Resolved& resolved,
                                          const std::string& groupId);

} // namespace fos::app
