// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Room editing view-model (Plan view and Project > Room dialog): widget-free geometry of the
/// room walls and openings in plan, hit testing, and the undoable edits. Every edit is ONE
/// commands::setRoom (one undo step) and is validated by project::checkRoomSettings; a refused
/// edit leaves the project unchanged. Frame / units: project XY plane, mm. Wall numbering and
/// opening offsets: see project::RoomSettings / RoomOpening.
#include "fos/app/plan_view.hpp"
#include "fos/core/result.hpp"
#include "fos/geometry/vec.hpp"
#include "fos/project/project.hpp"

#include <QString>

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace fos::app {

class Session;

/// A wall or an opening under a plan point.
struct PlanWallHit {
    int wall = 0;
    double offset = 0.0;    ///< Distance along the wall from its start corner to the point's projection, mm (clamped to the wall).
    double distance = 0.0;  ///< Distance from the point to the wall's footprint, mm (0 inside it).
};

/// The wall whose footprint (inner face to outer face, mitred) is nearest to `point` within
/// `tolerance` mm; nullopt when there is none (or the room has no walls drawn: thickness 0,
/// then the inner wall line is used). Hidden walls are not hit.
std::optional<PlanWallHit> planWallAt(const project::RoomSettings& room, geometry::Vec2 point, double tolerance);

/// The opening whose footprint contains `point` (within `tolerance`), its id; empty when none.
std::string planOpeningAt(const project::RoomSettings& room, geometry::Vec2 point, double tolerance);

/// One piece of drawn wall in plan.
struct PlanWallPiece {
    int wall = 0;
    bool hidden = false;                       ///< Wall is hidden in the 3D view (drawn dashed in plan).
    std::array<geometry::Vec2, 4> corners;     ///< Footprint, project XY.
};
/// One opening in plan: footprint plus the hinge / swing geometry of doors.
struct PlanOpeningShape {
    std::string id;
    project::RoomOpening::Kind kind = project::RoomOpening::Kind::Window;
    int wall = 0;
    bool hidden = false;
    std::array<geometry::Vec2, 4> corners;     ///< Footprint through the wall, project XY.
    geometry::Vec2 start, end;                 ///< Inner face points at offset and offset + width.
    geometry::Vec2 inward;                     ///< Unit vector into the room (door swing side).
};
/// Everything the Plan view draws for the walls of `room` (empty for an invalid room or thickness 0).
struct PlanRoomShapes {
    std::vector<PlanWallPiece> pieces;         ///< Wall material between the openings.
    std::vector<PlanOpeningShape> openings;
};
PlanRoomShapes planRoomShapes(const project::RoomSettings& room);

/// Default opening (window 1200 x 1200, sill 900; door 900 x 2050) centred at `offset` on `wall`
/// (offset clamped so it fits the wall; id generated unique within the room: "window-1", "door-2").
project::RoomOpening defaultOpening(const project::RoomSettings& room, project::RoomOpening::Kind kind, int wall,
                                    double centerOffset);

/// Nearest valid offset for opening `id` when its near edge is dragged to `offset`: clamped to
/// [0, wall length - width] and kept clear of the neighbouring openings of the same wall.
/// Returns `offset` unchanged for an unknown id.
double clampOpeningOffset(const project::RoomSettings& room, const std::string& id, double offset);

/// Adds `opening` (empty id -> generated). InvalidArgument with checkRoomSettings' message when refused.
core::Result<void> applyAddOpening(Session& session, project::RoomOpening opening);
/// Replaces the opening with the same id. NotFound for an unknown id.
core::Result<void> applyReplaceOpening(Session& session, const project::RoomOpening& opening);
/// Moves the opening along its wall (offset clamped with clampOpeningOffset). NotFound for an unknown id.
core::Result<void> applyMoveOpening(Session& session, const std::string& id, double offset);
core::Result<void> applyRemoveOpening(Session& session, const std::string& id);
/// Shows / hides wall `wall` in the 3D view and the plan walls. InvalidArgument for a missing wall.
core::Result<void> applySetWallHidden(Session& session, int wall, bool hidden);
/// Turns the room into a polygon room (corners in plan, mm; any winding; width / depth / origin
/// follow the bounding box) keeping the rest. Openings and hidden walls are dropped when the wall
/// count changes. Refused when the outline is not a simple polygon.
core::Result<void> applySetRoomOutline(Session& session, std::vector<geometry::Vec2> corners);
/// Replaces the whole room (nullopt removes it): the Project > Room dialog.
core::Result<void> applyRoomSettings(Session& session, std::optional<project::RoomSettings> room);

/// Shortest wall a wall edit may produce, mm (a wall that is already shorter may only grow).
inline constexpr double kMinRoomWallLength = 100.0;

/// `room` with wall `wall` moved `distance` mm perpendicular to itself (positive = outwards, the
/// room grows). The two neighbouring walls keep their direction and get longer or shorter; every
/// other wall, and therefore all furniture coordinates, stay where they are. Openings keep their
/// distance from the corner of their wall that did not move. InvalidArgument (walls numbered from
/// 1 in the message) when a wall would become shorter than kMinRoomWallLength, an opening would
/// no longer fit, a neighbouring wall is in line with the moved one, or the walls would cross.
core::Result<project::RoomSettings> movedRoomWall(const project::RoomSettings& room, int wall, double distance);

/// The wall that moves when the length of `wall` is typed: the neighbour at its right-hand end
/// (walls along X) or back end (walls along Y), so the left / front corner stays. -1 for a bad index.
int roomWallResizeNeighbour(const project::RoomSettings& room, int wall);
/// `room` with wall `wall` made `length` mm long by moving roomWallResizeNeighbour(); refusals as movedRoomWall().
core::Result<project::RoomSettings> resizedRoomWall(const project::RoomSettings& room, int wall, double length);

/// Result of snapping a dragged wall to furniture.
struct PlanWallSnap {
    double distance = 0.0;  ///< Wall movement to apply, mm (positive = outwards).
    std::string itemId;     ///< Item the wall becomes flush with; empty when nothing is in reach.
};
/// Snaps the movement `distance` of wall `wall` so that its inner face touches the side of an item
/// (bounding box) that faces the wall, when within `tolerance` mm. Only items in front of the wall
/// (overlapping it along its length) count; the closest wins, ties go to the earlier item.
PlanWallSnap snapRoomWall(const project::RoomSettings& room, int wall, double distance,
                          const std::vector<PlanFootprint>& footprints, double tolerance);

/// An item whose bounding box reaches into a wall.
struct PlanWallOverlap {
    std::string itemId;
    std::string name;
    int wall = 0;  ///< First such wall.
};
/// Items (footprint order, one entry each) whose bounding box reaches more than 0.5 mm past an
/// inner face into a wall (thickness 0: crosses the wall line). Hidden walls count; openings do
/// not make holes. An item completely beyond a wall is not listed. Empty for an invalid room.
std::vector<PlanWallOverlap> itemsOverlappingWalls(const project::RoomSettings& room,
                                                   const std::vector<PlanFootprint>& footprints);

/// Moves a wall (movedRoomWall) as ONE undo step; a zero movement does nothing.
core::Result<void> applyMoveWall(Session& session, int wall, double distance);
/// Types the length of a wall (resizedRoomWall) as ONE undo step.
core::Result<void> applySetWallLength(Session& session, int wall, double length);
/// Places opening `id` so that its near edge is `distance` mm from the start corner of its wall
/// (fromEnd: its far edge `distance` mm from the end corner). Refused, not clamped, when it does
/// not fit there.
core::Result<void> applySetOpeningDistance(Session& session, const std::string& id, bool fromEnd, double distance);
/// Sets the width of opening `id`, keeping its distance from the start corner. Refused when it does not fit.
core::Result<void> applySetOpeningWidth(Session& session, const std::string& id, double width);

/// "Window 1200 mm × 1200 mm, sill 900 mm, 300 mm from the start of wall 2" for lists (walls are
/// numbered from 1 in text, from 0 in the data).
QString describeOpening(const project::RoomOpening& opening);

} // namespace fos::app
