// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// "Shelves / partitions between…" (context menu of two free panels): several new free panels
/// of one orientation placed in the gap between two selected items by a spacing rule
/// (furniture::SpacingRule: count, fixed step, as many as fit with a minimum gap, or explicit
/// positions) and added as ONE undo step.
///
/// The gap region is the one of Edit > Add panel… "Fill gap" (panel_tools.hpp planAddPanel):
/// separated along one axis, the overlap along the two others. The boards are spread along
/// their thickness axis over the region's extent on that axis (the "span"): horizontal boards
/// bottom to top, VerticalSide boards left to right, VerticalFront boards front to back; each
/// board takes the region's extents along its length and width. Offsets follow
/// furniture::spacingOffsets() (measured from the region's minimum on the thickness axis to
/// the board's near face).
///
/// The new panels are plain free panels: unlike shelves by rule inside a cabinet, the rule is
/// NOT saved and they do not follow when the two reference panels move or change size.
#include "fos/app/panel_tools.hpp"
#include "fos/furniture/definition.hpp"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace fos::app {

class Session;

struct DistributePanelsRequest {
    std::string name; ///< Base item name; empty = "Shelf" (horizontal) or "Partition" (vertical).
    furniture::PanelOrientation orientation = furniture::PanelOrientation::Horizontal;
    std::string materialId; ///< Must exist in the project libraries.
    /// Edge band ids indexed by domain::EdgeSide (L1, L2, W1, W2); nullopt = raw edge.
    std::array<std::optional<std::string>, 4> edges{};
    std::vector<std::string> referenceIds; ///< Exactly two items with a gap between them.
    furniture::SpacingRule rule;
};

struct DistributePanelsPlan {
    double span = 0;      ///< Region extent along the boards' thickness axis, mm.
    double thickness = 0; ///< Board thickness (material), mm.
    std::vector<AddPanelPlan> panels;
};

/// Plans the boards. Errors: those of planAddPanel (material, references, gap) and of
/// furniture::spacingOffsets (rule does not fit the span); ConstraintViolation when the rule
/// gives no board at all.
core::Result<DistributePanelsPlan> planDistributePanels(const project::Project& project,
                                                        const project::Resolved* resolved,
                                                        const DistributePanelsRequest& request);

/// ONE command adding all planned boards (items "panel.N", label "Add {0} panels between {1} and
/// {2}"). Ids and names are chosen against `project`.
core::Result<project::Command> distributePanelsCommand(const project::Project& project,
                                                       const project::Resolved* resolved,
                                                       const DistributePanelsRequest& request,
                                                       std::vector<std::string>* newIds = nullptr);

/// Executes distributePanelsCommand and selects the new panels; returns their ids.
core::Result<std::vector<std::string>> applyDistributePanels(Session& session, const DistributePanelsRequest& request);

/// Suggested board orientation for two references: boards parallel to the two reference
/// panels' faces are partitions between them, so the suggestion is the orientation whose
/// thickness axis is NOT the separation axis and that is not parallel to the references
/// (two sides -> Horizontal shelves; a bottom and a top -> VerticalSide partitions; a back and a
/// front -> Horizontal). nullopt when the two items have no gap between them.
std::optional<furniture::PanelOrientation> suggestedBoardOrientation(const project::Project& project,
                                                                     const project::Resolved& resolved,
                                                                     const std::vector<std::string>& referenceIds);

} // namespace fos::app
