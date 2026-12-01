// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// The engineering model seen through GROUPS (group.hpp): a group becomes ONE domain assembly,
/// so production reports, cut lists, labels and drawings can be made per group.
///
/// DESIGN (least invasive). resolve() keeps one assembly per item (ids = item ids: viewport
/// picking, item drawings and every existing tool rely on them). The functions here DERIVE a
/// model from resolve()'s output without regenerating anything:
///   * group assembly id = group id, name = group name;
///   * assembly frame: axes of the project frame, origin at the minimum corner of the group's
///     bounding box in the project frame (placement = translation(min corner)), so the group
///     envelope starts at (0, 0, 0) like any generated assembly;
///   * parts of every member item (nested groups flattened, member order), part ids unchanged,
///     part.placement = placement^-1 * itemPlacement * part.placement (part frame -> group frame);
///   * hardware instances likewise (positions transformed into the group frame);
///   * members that failed to generate are absent (resolve() already reported them).
/// Units mm.
#include "fos/core/result.hpp"
#include "fos/project/group.hpp"
#include "fos/project/outputs.hpp"

#include <string>

namespace fos::project {

/// One assembly for group `groupId` (any nesting level) built from `model` (resolve()'s model).
/// NotFound when there is no such group; InvalidArgument when none of its items was generated.
core::Result<domain::Assembly> groupAssembly(const Project& project, const domain::Model& model,
                                             const std::string& groupId);

/// `model` with every TOP-LEVEL group merged into one assembly (groupAssembly()) placed where
/// the group's first generated item was; ungrouped items stay their own assemblies. Libraries
/// are copied. Groups none of whose items generated are left out.
domain::Model assemblyModel(const Project& project, const domain::Model& model);

/// A model holding only group `groupId` as one assembly (libraries copied): the input of
/// per-group production reports, cutting plans and labels.
core::Result<domain::Model> groupModel(const Project& project, const domain::Model& model, const std::string& groupId);

/// Production reports of one group (productionReports(groupModel(...), options)).
core::Result<ProductionReports> groupProductionReports(const Project& project, const Resolved& resolved,
                                                       const std::string& groupId,
                                                       const ProductionOptions& options);

/// Assembly drawing of group `groupId` (its stored edits are those of assemblyDrawingId(groupId)).
core::Result<drawings::DrawingResult> groupAssemblyDrawing(const Project& project, const Resolved& resolved,
                                                           const std::string& groupId,
                                                           const drawings::AssemblyDrawingOptions& options = {});

} // namespace fos::project
