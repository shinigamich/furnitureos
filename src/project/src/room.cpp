// SPDX-License-Identifier: AGPL-3.0-only
// Room / plan settings of the project (README section 2.7): validation and the setRoom command.
#include "fos/core/units.hpp"
#include "fos/project/commands.hpp"
#include "fos/project/project.hpp"

#include "fos/geometry/polygon.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace fos::project {
namespace {

core::Result<void> outOfRange(const std::string& field, double value, const std::string& rule) {
    return core::makeError(core::ErrorCode::InvalidArgument, "Room " + field + " is " +
                                                                 core::formatLength(value, 3) + " mm; it must be " +
                                                                 rule + ".");
}

core::Result<void> checkOutline(const RoomSettings& room) {
    if (room.outline.empty()) return {};
    if (room.outline.size() < 3 || room.outline.size() > 512)
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "Room outline has " + std::to_string(room.outline.size()) +
                                   " corners; it needs from 3 to 512.");
    geometry::Polygon2 poly{room.outline};
    for (const auto& v : room.outline)
        if (!std::isfinite(v.x) || !std::isfinite(v.y) || std::abs(v.x) > kMaxRoomDimension ||
            std::abs(v.y) > kMaxRoomDimension)
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "Room outline corner (" + core::formatLength(v.x, 3) + ", " +
                                       core::formatLength(v.y, 3) + ") is not finite or lies beyond " +
                                       core::formatLength(kMaxRoomDimension, 0) + " mm.");
    if (!geometry::isSimple(poly, 0.01))
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "Room outline is not a simple polygon (edges cross, touch or repeat a corner).");
    const auto b = geometry::bounds(poly);
    const auto near = [](double a, double c) { return std::abs(a - c) <= 0.01; };
    if (!near(b.min.x, room.origin.x) || !near(b.min.y, room.origin.y) || !near(b.max.x - b.min.x, room.width) ||
        !near(b.max.y - b.min.y, room.depth))
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "Room outline spans " + core::formatLength(b.max.x - b.min.x, 3) + " x " +
                                   core::formatLength(b.max.y - b.min.y, 3) + " mm at (" +
                                   core::formatLength(b.min.x, 3) + ", " + core::formatLength(b.min.y, 3) +
                                   ") but width / depth / origin say " + core::formatLength(room.width, 3) +
                                   " x " + core::formatLength(room.depth, 3) + " at (" +
                                   core::formatLength(room.origin.x, 3) + ", " + core::formatLength(room.origin.y, 3) +
                                   "); they must equal the outline's bounding box.");
    return {};
}

core::Result<void> checkOpenings(const RoomSettings& room) {
    const double ceilingH = room.height.value_or(0.0);
    std::set<std::string> ids;
    for (const auto& o : room.openings) {
        const std::string what = std::string(o.kind == RoomOpening::Kind::Door ? "Door" : "Window") + " '" + o.id + "'";
        const auto bad = [&](const std::string& why) {
            return core::makeError(core::ErrorCode::InvalidArgument, what + " " + why);
        };
        if (o.id.empty()) return bad("has no id.");
        if (!ids.insert(o.id).second) return bad("duplicates another opening id.");
        if (o.wall < 0 || static_cast<std::size_t>(o.wall) >= room.wallCount())
            return bad("is on wall " + std::to_string(o.wall) + " but the room has walls 0 to " +
                       std::to_string(room.wallCount() - 1) + ".");
        for (const auto& [f, v] : {std::pair{"offset", o.offset}, std::pair{"width", o.width},
                                   std::pair{"height", o.height}, std::pair{"sill", o.sill}})
            if (!std::isfinite(v)) return bad(std::string(f) + " is not a finite number.");
        if (o.width <= 0.0 || o.height <= 0.0 || o.offset < 0.0 || o.sill < 0.0)
            return bad("needs width and height above 0 and offset and sill of at least 0 (width " +
                       core::formatLength(o.width, 3) + ", height " + core::formatLength(o.height, 3) + ", offset " +
                       core::formatLength(o.offset, 3) + ", sill " + core::formatLength(o.sill, 3) + " mm).");
        if (o.kind == RoomOpening::Kind::Door && o.sill != 0.0) return bad("must have sill 0 (it reaches the floor).");
        const double len = roomWallLength(room, o.wall);
        if (o.offset + o.width > len + 0.01)
            return bad("reaches " + core::formatLength(o.offset + o.width, 3) + " mm along wall " +
                       std::to_string(o.wall) + " which is only " + core::formatLength(len, 3) + " mm long.");
        if (ceilingH > 0.0 && o.sill + o.height > ceilingH + 0.01)
            return bad("top is at " + core::formatLength(o.sill + o.height, 3) + " mm but the room is " +
                       core::formatLength(ceilingH, 3) + " mm high.");
    }
    for (std::size_t i = 0; i < room.openings.size(); ++i)
        for (std::size_t j = i + 1; j < room.openings.size(); ++j) {
            const auto& a = room.openings[i];
            const auto& b = room.openings[j];
            if (a.wall != b.wall) continue;
            if (a.offset < b.offset + b.width - 0.01 && b.offset < a.offset + a.width - 0.01)
                return core::makeError(core::ErrorCode::InvalidArgument,
                                       "Openings '" + a.id + "' and '" + b.id + "' overlap on wall " +
                                           std::to_string(a.wall) + ".");
        }
    return {};
}

} // namespace

std::vector<geometry::Vec2> RoomSettings::interior() const {
    if (!outline.empty()) return outline;
    return {origin, {origin.x + width, origin.y}, {origin.x + width, origin.y + depth}, {origin.x, origin.y + depth}};
}

void setRoomOutline(RoomSettings& room, std::vector<geometry::Vec2> corners) {
    room.outline = std::move(corners);
    const auto b = geometry::bounds(geometry::Polygon2{room.outline});
    if (b.empty()) return;
    room.origin = b.min;
    room.width = b.max.x - b.min.x;
    room.depth = b.max.y - b.min.y;
}

double roomWallLength(const RoomSettings& room, int wall) {
    if (wall < 0 || static_cast<std::size_t>(wall) >= room.wallCount()) return 0.0;
    const auto ring = room.interior();
    const auto a = ring[static_cast<std::size_t>(wall)];
    const auto b = ring[(static_cast<std::size_t>(wall) + 1) % ring.size()];
    return std::hypot(b.x - a.x, b.y - a.y);
}

core::Result<void> checkRoomSettings(const RoomSettings& room) {
    const std::string max = core::formatLength(kMaxRoomDimension, 0);
    const std::string positive = "a finite number greater than 0 and at most " + max + " mm";
    for (const auto& [field, v] : {std::pair{"width", room.width}, std::pair{"depth", room.depth}})
        if (!std::isfinite(v) || v <= 0.0 || v > kMaxRoomDimension) return outOfRange(field, v, positive);
    if (room.height && (!std::isfinite(*room.height) || *room.height <= 0.0 || *room.height > kMaxRoomDimension))
        return outOfRange("height", *room.height, positive);
    if (!std::isfinite(room.wallThickness) || room.wallThickness < 0.0 || room.wallThickness > kMaxRoomDimension)
        return outOfRange("wallThickness", room.wallThickness, "from 0 to " + max + " mm");
    for (const auto& [field, v] : {std::pair{"origin x", room.origin.x}, std::pair{"origin y", room.origin.y}})
        if (!std::isfinite(v) || std::abs(v) > kMaxRoomDimension)
            return outOfRange(field, v, "finite and from -" + max + " to " + max + " mm");
    if (auto ok = checkOutline(room); !ok) return ok;
    if (room.skirtingHeight < 0.0 || !std::isfinite(room.skirtingHeight) || room.skirtingHeight > kMaxRoomDimension)
        return outOfRange("skirtingHeight", room.skirtingHeight, "from 0 to " + max + " mm");
    if (room.ceiling && !room.height)
        return core::makeError(core::ErrorCode::InvalidArgument, "Room has a ceiling but no height; set the room height.");
    for (std::size_t i = 0; i < room.hiddenWalls.size(); ++i) {
        const int w = room.hiddenWalls[i];
        if (w < 0 || static_cast<std::size_t>(w) >= room.wallCount())
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "Hidden wall " + std::to_string(w) + " does not exist (the room has walls 0 to " +
                                       std::to_string(room.wallCount() - 1) + ").");
        if (i > 0 && room.hiddenWalls[i - 1] >= w)
            return core::makeError(core::ErrorCode::InvalidArgument, "Hidden walls must be sorted and unique.");
    }
    return checkOpenings(room);
}

namespace commands {

Command setRoom(std::optional<RoomSettings> room) {
    Command c;
    c.label = CommandLabel{room ? "Change room" : "Remove room", {}};
    c.apply = [room](Project& p) -> core::Result<Affected> {
        if (room)
            if (auto ok = checkRoomSettings(*room); !ok) return ok.error();
        p.settings.room = room;
        Affected a;
        a.settings = true;
        return a;
    };
    return c;
}

} // namespace commands
} // namespace fos::project
