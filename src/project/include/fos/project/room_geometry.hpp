// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/domain/material.hpp"
#include "fos/geometry/mesh.hpp"
#include "fos/project/project.hpp"

#include <array>
#include <optional>
#include <string>
#include <vector>

/// Display solids of the room (ProjectSettings::room), for the 3D viewport and the renderer.
/// DERIVED presentation geometry: nothing here is saved or used for manufacturing.
namespace fos::project {

/// Height used for walls / ceiling when RoomSettings::height is not set (heuristic default), mm.
inline constexpr double kDefaultRoomHeight = 2500.0;
/// Thickness of the floor slab (below z = 0) and of the ceiling slab (above the ceiling height), mm.
inline constexpr double kRoomSlabThickness = 50.0;
/// Skirting board thickness (measured from the wall face into the room), mm.
inline constexpr double kRoomSkirtingThickness = 12.0;

/// One closed convex-or-prism solid of the room. Frame: project/world frame (plan x, y; z up
/// from the finished floor), units mm. `mesh` is flat shaded (geometry::TriangleMesh: duplicated
/// vertices, unit normal per vertex, triangles counter-clockwise seen from outside), already in
/// world coordinates: render it as it is, no placement transform.
struct RoomSolid {
    enum class Kind {
        Floor,    ///< Slab z in [-kRoomSlabThickness, 0] under the interior.
        Wall,     ///< A piece of a wall: whole wall, or the part beside / below / above an opening.
        Ceiling,  ///< Slab above the room, only with RoomSettings::ceiling and a height.
        Opening,  ///< The cut-out volume of a window or door through its wall: NOT material; draw it
                  ///< as glass / door leaf / outline (`id` = RoomOpening::id).
        Skirting  ///< Skirting board strip along a wall (not across door openings).
    };
    Kind kind = Kind::Wall;
    std::string id;           ///< "floor", "ceiling", "wall-<i>[-<piece>]", "skirting-<i>[-<piece>]" or the opening id.
    int wall = -1;            ///< Wall index for Wall / Opening / Skirting, else -1.
    geometry::TriangleMesh mesh;
    domain::Color color;      ///< Finish colour (room colours, or built-in defaults when unset).
    std::string surfaceName;  ///< Finish name ("Oak parquet"), or "" / "Window" / "Door".
};

/// Solids of the project's room in a stable order: floor, then per wall in index order its
/// wall pieces (left to right along the wall, below / above an opening bottom to top), its
/// openings and skirting pieces, then the ceiling. Hidden walls (RoomSettings::hiddenWalls) and
/// their openings are left out; walls are left out entirely when wallThickness is 0. Walls lie
/// outside the interior with mitred corners. Empty when the project has no room or the room is
/// invalid (checkRoomSettings fails). Deterministic.
std::vector<RoomSolid> roomSolids(const Project& project);
/// The same for a room value.
std::vector<RoomSolid> roomSolids(const RoomSettings& room);

/// Wall `wall` of the room as a plan segment of the INTERIOR face: start, end, unit direction
/// and unit normal pointing out of the room (into the wall), for a valid wall index.
struct RoomWallSegment {
    geometry::Vec2 a, b;   ///< Start / end corner (interior face), mm.
    geometry::Vec2 dir;    ///< Unit vector a -> b.
    geometry::Vec2 outward;///< Unit vector pointing into the wall (away from the room).
    double length = 0.0;
};
std::vector<RoomWallSegment> roomWallSegments(const RoomSettings& room);

/// Plan footprint (4 corners, project XY, mm) of the part of wall `wall` between the distances
/// `u0` and `u1` along it (0 <= u0 < u1 <= wall length): inner face to outer face, with the
/// mitred corner lines at the wall ends. Used by the Plan view; needs a valid room (nullopt
/// otherwise, also for a bad wall index or range).
std::optional<std::array<geometry::Vec2, 4>> roomWallFootprint(const RoomSettings& room, int wall, double u0, double u1);

} // namespace fos::project
