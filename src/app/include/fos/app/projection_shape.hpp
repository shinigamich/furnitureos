// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Shaping a FREE PANEL directly in a Projections view (widget-free): round or chamfer a
/// corner, notch a side or corner, add and remove through openings, back to a rectangle.
///
/// All points, rectangles and tolerances are in VIEW coordinates (projection_edit.hpp toView),
/// mm. The panel must be flat and seen face-on with its sides square to the view; cabinet
/// parts, profiles, bent, edge-on and tilted panels are refused. Every function returns ONE
/// command (commands::setPanel = one undo step); a refusal changes nothing.
///
/// The result is written into the panel's ContourSpec. New coordinates near the far side of the
/// part are written as "contour.length - d" / "contour.width - d", so that notches and openings
/// keep their size and their distance from the nearest edge when the panel is resized. An
/// existing Custom outline keeps the expressions of its untouched vertices. New notch walls are
/// not edge-banded; a rounded or chamfered corner takes the band of an adjacent side (the L side
/// first), like the RoundedCorners outline. A change that puts machining of the panel into a
/// removed area is refused with the engine's message.
#include "fos/app/projection_edit.hpp"
#include "fos/core/result.hpp"
#include "fos/geometry/rect.hpp"
#include "fos/geometry/vec.hpp"
#include "fos/project/commands.hpp"
#include "fos/project/resolve.hpp"

#include <cstddef>
#include <optional>
#include <string>

namespace fos::app {

/// A vertex of a free panel's outline.
struct ShapeCorner {
    std::string itemId;
    std::size_t vertex = 0; ///< Index in the generated outline (rectangle: (0,0),(L,0),(L,W),(0,W)).
    geometry::Vec2 point;   ///< View coordinates.
};

/// A through opening of a free panel.
struct ShapeCutout {
    std::string itemId;
    std::size_t index = 0; ///< Index in ContourSpec::cutouts.
};

/// The outline corner of a shapeable panel of `projection` nearest to `viewPoint`, at most
/// `tolerance` away (of equally near ones the panel nearest to the viewer). Vertices in the
/// middle of a straight run are not corners.
std::optional<ShapeCorner> cornerAt(const project::Resolved& resolved, const Projection& projection,
                                    geometry::Vec2 viewPoint, double tolerance);

/// Rounds a corner between two straight segments (convex or concave) with `radius`.
core::Result<project::Command> roundCornerCommand(const project::Project& project, const project::Resolved& resolved,
                                                  ProjectionView view, const ShapeCorner& corner, double radius);

/// Chamfers a corner between two straight segments. `distanceA` is measured from the corner
/// along the adjacent side that is closer to horizontal in the view, `distanceB` along the other.
core::Result<project::Command> chamferCornerCommand(const project::Project& project, const project::Resolved& resolved,
                                                    ProjectionView view, const ShapeCorner& corner, double distanceA,
                                                    double distanceB);

/// Removes the part of `viewRect` that overlaps a side or corner of the panel. Refused: a
/// rectangle inside the panel (use an opening) or outside it, one that splits the panel, makes
/// it smaller than its length x width, or cuts an arc.
core::Result<project::Command> notchCommand(const project::Project& project, const project::Resolved& resolved,
                                            ProjectionView view, const std::string& itemId,
                                            const geometry::Rect2& viewRect);

/// A rectangular through opening, strictly inside the outline and apart from other openings.
core::Result<project::Command> cutoutRectCommand(const project::Project& project, const project::Resolved& resolved,
                                                 ProjectionView view, const std::string& itemId,
                                                 const geometry::Rect2& viewRect, double cornerRadius = 0.0);

/// A round through opening (same rules).
core::Result<project::Command> cutoutCircleCommand(const project::Project& project, const project::Resolved& resolved,
                                                   ProjectionView view, const std::string& itemId,
                                                   geometry::Vec2 viewCentre, double radius);

/// The opening under `viewPoint` (inside it or within `tolerance` of its edge), nearest panel first.
std::optional<ShapeCutout> cutoutAt(const project::Resolved& resolved, const Projection& projection,
                                    geometry::Vec2 viewPoint, double tolerance = 0.0);

core::Result<project::Command> removeCutoutCommand(const project::Project& project, const ShapeCutout& cutout);

/// Removes the whole contour (corners, notches and openings).
core::Result<project::Command> resetShapeCommand(const project::Project& project, const std::string& itemId);

} // namespace fos::app
