// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Snapping of the interactive 3D modelling tools (Move, Draw panel, Push/pull): widget-free
/// math on the generated parts' boxes.
///
/// Frame and units: PROJECT frame (X right, Y depth away from the front, Z up), mm. Targets are
/// the axis-aligned bounding boxes of generated parts in the project frame (a part rotated by a
/// non-quarter angle snaps by its enclosing box: a heuristic, stated here). Tolerances are in mm;
/// the GUI converts its pixel radius to mm at the cursor depth.
///
/// Snapping is LOCAL: only targets whose box is within the tolerance of the moving box / point
/// are considered, so far-away parts never pull a drag.
#include "fos/geometry/aabb.hpp"
#include "fos/project/resolve.hpp"

#include <QString>

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace fos::app {

/// What a drag snapped to, for the on-screen overlay. Ordered by how specific the snap is.
enum class SnapType {
    None,     ///< No snapping (free value).
    Grid,     ///< Rounded to the grid.
    Face,     ///< One coordinate aligned with a part face plane.
    Edge,     ///< Two coordinates aligned (an edge line of a part).
    Midpoint, ///< At least one coordinate on a part's centre plane (edge midpoint / face centre).
    Corner,   ///< Three coordinates aligned (a corner of a part), or a corner point.
};

/// Translated name of a snap type for the overlay ("Corner", "Edge", ...); empty for None.
QString snapTypeText(SnapType type);

/// One snap target: a generated part's box in the project frame.
struct SnapBox {
    std::string partId;
    std::string itemId;
    geometry::Aabb box;
};

/// Boxes of every generated part (model order: assemblies, then parts), skipping the parts of
/// `excludeItemIds` (the items being moved) and empty boxes.
std::vector<SnapBox> partSnapBoxes(const project::Resolved& resolved,
                                   const std::vector<std::string>& excludeItemIds = {});

/// Snapping settings. `tolerance` <= 0 turns part snapping off; `grid` <= 0 turns the grid off.
struct SnapSettings {
    double tolerance = 10; ///< mm.
    double grid = 10;      ///< mm.
};

/// Result of snapping a move.
struct MoveSnap {
    geometry::Vec3 delta;                          ///< Translation to apply, mm.
    SnapType type = SnapType::None;
    std::array<std::optional<double>, 3> guides{}; ///< Per axis: coordinate snapped to (part plane).
    std::string partId;                            ///< First part snapped to (empty for grid / none).
};

/// Snaps the translation `rawDelta` of a box `moving` (project frame, before the move).
/// Only the axes with `freeAxes[a]` true move (a locked axis keeps delta 0). Along each free
/// axis the moved box's min / centre / max snaps to the min / centre / max of every target box
/// within `tolerance` of the moved box (AABB distance), choosing the smallest correction
/// <= tolerance (ties: min, max before centre, then target order). A free axis that does not snap
/// moves the box's min corner onto a multiple of `grid` (absolute grid of the project frame).
/// Type: 3 axes snapped = Corner, 2 = Edge, 1 = Face (Midpoint when any snapped feature is a
/// centre); otherwise Grid when the grid rounded, else None.
MoveSnap snapMoveDelta(const geometry::Aabb& moving, geometry::Vec3 rawDelta, const std::vector<SnapBox>& targets,
                       const SnapSettings& settings, std::array<bool, 3> freeAxes = {true, true, true});

/// Result of snapping a point.
struct PointSnap {
    geometry::Vec3 point;
    SnapType type = SnapType::None;
    std::string partId;
};

/// Snaps a point on a drawing plane (`planeAxis` 0/1/2 = the plane's normal X/Y/Z; the point's
/// coordinate along it never changes). Candidates, in priority order:
/// 1. corners (Corner) of target boxes, projected onto the plane, nearest within `tolerance`
///    (in-plane distance; ties: target order); only when no corner is in tolerance, the nearest
///    edge midpoint / face centre (Midpoint) (endpoint priority: on an 18 mm edge face the short
///    edge's midpoint is always next to the corner aimed at);
/// 2. per in-plane axis, alignment with a box min / max plane of a target whose box, projected
///    onto the plane, is within `tolerance` of the point (Edge when at least one axis aligns);
///    so a panel drawn in a plane away from the others still lines up with their edges;
/// 3. the grid on the in-plane axes (Grid).
PointSnap snapPlanePoint(geometry::Vec3 raw, int planeAxis, const std::vector<SnapBox>& targets,
                         const SnapSettings& settings);

} // namespace fos::app
