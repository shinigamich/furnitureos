// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// bCAD-style transform tools of the Projections view, working in VIEW coordinates (u, v of
/// projection_edit.hpp, mm) and wrapping the whole-item commands of edit_tools.hpp: array, rotate,
/// align, distribute and "base point -> target point" move / copy. Widget-free core.
///
/// Every function builds ONE project::Command (one undo step) and mutates nothing; a refused
/// edit returns a core::Error naming the item / value. Items are whole ITEMS (free panels and
/// cabinets), as everywhere in the projection editor; boxes are the generated assemblies' boxes in
/// the project frame (project::Resolved).
#include "fos/app/edit_tools.hpp"
#include "fos/app/projection_edit.hpp"
#include "fos/core/result.hpp"
#include "fos/geometry/vec.hpp"

#include <string>
#include <variant>
#include <vector>

namespace fos::app {

// --- array ------------------------------------------------------------------------------------

/// Linear array in a view, bCAD semantics: `count` (1 ..= 500) COPIES are made in addition to the
/// originals, copy k (k = 1 .. count) shifted by k * step (view mm). The originals stay. Errors
/// as arrayItemsCommand (bad count, zero / non-finite step, unknown id).
core::Result<CopyPlan> arrayInViewCommand(const project::Project& project, ProjectionView view,
                                          const std::vector<std::string>& itemIds, int count, geometry::Vec2 step);
/// Array between: `count` copies spread evenly over `totalDistance` (view mm): copy k is shifted
/// by k / count * totalDistance, so the LAST copy lies exactly `totalDistance` from the original.
core::Result<CopyPlan> arrayBetweenCommand(const project::Project& project, ProjectionView view,
                                           const std::vector<std::string>& itemIds, geometry::Vec2 totalDistance,
                                           int count);

// --- rotate -----------------------------------------------------------------------------------

/// Rotates the items rigidly about the view's depth axis through `centre` (view mm; the depth of
/// the pivot is the centre of the items' box) by `quarterTurns` x 90 degrees, positive =
/// counter-clockwise AS SEEN IN THE VIEW (Front / Back rotate about Y, Top / Bottom about Z,
/// Left / Right about X, with the sign of the viewer direction). Only exact quarter turns
/// (quarterTurns not a multiple of 4, else InvalidArgument "nothing to change"); refused with
/// rotateItemsCommand's reason for items it refuses (a cabinet rotated about X or Y).
core::Result<project::Command> rotateInViewCommand(const project::Project& project,
                                                   const project::Resolved& resolved, ProjectionView view,
                                                   const std::vector<std::string>& itemIds, geometry::Vec2 centre,
                                                   int quarterTurns);
/// Same from an angle in degrees: only multiples of 90 are accepted (InvalidArgument otherwise).
core::Result<project::Command> rotateInViewDegreesCommand(const project::Project& project,
                                                          const project::Resolved& resolved, ProjectionView view,
                                                          const std::vector<std::string>& itemIds,
                                                          geometry::Vec2 centre, double degrees);

// --- align / distribute -----------------------------------------------------------------------

/// Which side / centre line of the items' view rectangles is aligned.
enum class ViewAlign { Left, Right, Bottom, Top, CentreH, CentreV };

/// Reference of an alignment: the FIRST selected item, or a view coordinate (u for Left / Right /
/// CentreH-as-vertical-line, v for Bottom / Top / CentreV: the value of the line aligned to).
struct AlignToFirst {};
struct AlignToValue {
    double value = 0;  ///< u for Left / Right / CentreH, v for Bottom / Top / CentreV, mm.
};
using AlignReference = std::variant<AlignToFirst, AlignToValue>;

/// Aligns the items' view rectangles: Left = u min, Right = u max, Bottom = v min, Top = v max,
/// CentreH = the horizontal centre (u centre line), CentreV = the vertical centre (v centre line).
/// Items move in the view plane only (depth unchanged). With AlignToFirst the first item stays and
/// >= 2 items are required (InvalidArgument); with AlignToValue every item moves (>= 1 item).
/// Items already in place are left alone. Works in all six views (the view side is mapped through
/// viewRect()).
core::Result<project::Command> alignInViewCommand(const project::Project& project, const project::Resolved& resolved,
                                                  ProjectionView view, const std::vector<std::string>& itemIds,
                                                  ViewAlign edge, AlignReference reference = AlignToFirst{});

/// Distributes >= 3 items with equal gaps along u (`alongU`) or v, outer items fixed
/// (distributeItemsCommand on the project axis of u / v).
core::Result<project::Command> distributeInViewCommand(const project::Project& project,
                                                       const project::Resolved& resolved, ProjectionView view,
                                                       const std::vector<std::string>& itemIds, bool alongU);

// --- move by points ---------------------------------------------------------------------------

/// bCAD "base point -> target point" move (copy false) or copy (copy true, ids in newIds): the
/// items shift by target - base (view mm). InvalidArgument for equal points / non-finite values.
core::Result<CopyPlan> moveByPointsCommand(const project::Project& project, ProjectionView view,
                                           const std::vector<std::string>& itemIds, geometry::Vec2 base,
                                           geometry::Vec2 target, bool copy);

} // namespace fos::app
