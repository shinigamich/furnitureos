// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// "Close with edge band": one band on every edge of the chosen parts that has none yet.
/// Works on free panel items (PanelDefinition edges) and on cabinet parts (a part override of
/// the slot, furniture PartOverride::edges). Geometry in the PROJECT frame, lengths in mm.
#include "fos/core/result.hpp"
#include "fos/project/commands.hpp"

#include <string>
#include <vector>

namespace fos::project {

/// Which open edges get the band.
enum class EdgeFilter {
    All,     ///< Every edge without a band.
    Visible, ///< Only edges that no other part covers (see openEdges).
};

/// The parts to band: `part` empty = every part of item `item`.
struct EdgeTarget {
    std::string item;
    std::string part; ///< Part id in the generated model (a panel item: its PanelDefinition id).
    bool operator==(const EdgeTarget&) const = default;
};

/// Largest gap between an edge and the face of another part at which the edge still counts as
/// covered (hidden), mm: covers the 1 mm clearance of adjustable shelves at the sides.
inline constexpr double kCoveredEdgeGap = 2.0;

/// One edge without a band.
struct OpenEdge {
    std::string item;
    std::string part;
    domain::EdgeSide side = domain::EdgeSide::L1;
    bool covered = false; ///< Another part covers at least half of the edge (a hidden edge).
    bool operator==(const OpenEdge&) const = default;
};

/// The edges without an edge band of the target parts of `model` (normally
/// resolve(project).model), in target order, then part order, then L1, L2, W1, W2. Parts of
/// role Back and DrawerBottom (thin back and bottom boards) are skipped. An edge is `covered`
/// when the faces of other parts of the model (any item) lying within kCoveredEdgeGap in front
/// of it cover at least half of its area (contactBetween with that gap as the tolerance; the
/// covered areas are added up), and when it lies flat on the floor (every corner of the edge
/// face within kCoveredEdgeGap of z = 0 in the project frame). Unknown items or parts are skipped.
std::vector<OpenEdge> openEdges(const Project& project, const domain::Model& model,
                                const std::vector<EdgeTarget>& targets);

namespace commands {

/// Puts edge band `bandId` on the open edges of the targets (all of them, or with
/// EdgeFilter::Visible only those not covered) in ONE undo step: free panels get the band in
/// their PanelDefinition edges, cabinet parts an edge entry in the part override of their slot
/// (other override entries kept). Errors: unknown band (NotFound), no targets or unknown items
/// (InvalidArgument / NotFound), and ConstraintViolation when no edge is left to band.
/// Label "Edge band {0} on open edges" (band id).
Command bandOpenEdges(std::vector<EdgeTarget> targets, std::string bandId, EdgeFilter filter);

} // namespace commands
} // namespace fos::project
