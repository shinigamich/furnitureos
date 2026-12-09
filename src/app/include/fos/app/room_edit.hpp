// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Room editing view-model (Plan view and Project > Room dialog): widget-free geometry of the
/// room walls and openings in plan, hit testing, and the undoable edits. Every edit is ONE
/// commands::setRoom (one undo step) and is validated by project::checkRoomSettings; a refused
/// edit leaves the project unchanged. Frame / units: project XY plane, mm. Wall numbering and
/// opening offsets: see project::RoomSettings / RoomOpening.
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

/// "Window 1200 mm × 1200 mm, sill 900 mm, 300 mm from the start of wall 2" for lists (walls are
/// numbered from 1 in text, from 0 in the data).
QString describeOpening(const project::RoomOpening& opening);

} // namespace fos::app
