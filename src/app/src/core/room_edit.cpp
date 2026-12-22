// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/room_edit.hpp"

#include "fos/app/plan_view.hpp"
#include "fos/app/session.hpp"
#include "fos/core/units.hpp"
#include "fos/geometry/polygon.hpp"
#include "fos/project/commands.hpp"
#include "fos/project/room_geometry.hpp"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

namespace fos::app {
namespace {

using geometry::Vec2;
using project::RoomOpening;
using project::RoomSettings;

double segmentDistance(Vec2 p, Vec2 a, Vec2 b) {
    const double dx = b.x - a.x, dy = b.y - a.y, l2 = dx * dx + dy * dy;
    const double t = l2 <= 0 ? 0.0 : std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / l2, 0.0, 1.0);
    return std::hypot(p.x - (a.x + t * dx), p.y - (a.y + t * dy));
}

double quadDistance(Vec2 p, const std::array<Vec2, 4>& q) {
    const geometry::Polygon2 poly{{q[0], q[1], q[2], q[3]}};
    if (geometry::locatePoint(poly, p) != geometry::PointLocation::Outside) return 0.0;
    double d = 1e300;
    for (std::size_t i = 0; i < 4; ++i) d = std::min(d, segmentDistance(p, q[i], q[(i + 1) % 4]));
    return d;
}

bool isHidden(const RoomSettings& r, int wall) {
    return std::binary_search(r.hiddenWalls.begin(), r.hiddenWalls.end(), wall);
}

const RoomOpening* findOpening(const RoomSettings& r, const std::string& id) {
    for (const auto& o : r.openings)
        if (o.id == id) return &o;
    return nullptr;
}

core::Result<void> editRoom(Session& session, const std::function<core::Result<void>(RoomSettings&)>& edit) {
    const auto& current = planRoom(session);
    if (!current) return core::makeError(core::ErrorCode::NotFound, "The project has no room; add one first.");
    RoomSettings room = *current;
    if (auto ok = edit(room); !ok) return ok;
    return applyPlanRoom(session, room);
}

std::string mm(double v) { return core::formatLength(v, 1) + " mm"; }

core::Error refused(std::string message) { return core::makeError(core::ErrorCode::InvalidArgument, std::move(message)); }

bool validWall(const RoomSettings& r, int wall) {
    return wall >= 0 && static_cast<std::size_t>(wall) < r.wallCount();
}

std::string noWall(const RoomSettings& r, int wall) {
    return "Wall " + std::to_string(wall + 1) + " does not exist (the room has walls 1 to " +
           std::to_string(r.wallCount()) + ").";
}

/// Separating-axis test of two convex quads (also degenerate ones): true when they share area.
bool quadsOverlap(const std::array<Vec2, 4>& a, const std::array<Vec2, 4>& b) {
    for (const auto* q : {&a, &b}) {
        for (std::size_t i = 0; i < 4; ++i) {
            const Vec2 p = (*q)[i], n = (*q)[(i + 1) % 4];
            const double len = std::hypot(n.x - p.x, n.y - p.y);
            if (len < 1e-9) continue;
            const Vec2 axis{(n.y - p.y) / len, (p.x - n.x) / len};
            double a0 = 1e300, a1 = -1e300, b0 = 1e300, b1 = -1e300;
            for (const auto& v : a) a0 = std::min(a0, dot(v, axis)), a1 = std::max(a1, dot(v, axis));
            for (const auto& v : b) b0 = std::min(b0, dot(v, axis)), b1 = std::max(b1, dot(v, axis));
            if (a1 <= b0 + 1e-6 || b1 <= a0 + 1e-6) return false;
        }
    }
    return true;
}

/// Checks that `o` lies on its wall of length `length` without touching another opening.
core::Result<void> openingFits(const RoomSettings& room, const RoomOpening& o, double length) {
    const std::string what = "Opening '" + o.id + "' (" + mm(o.width) + " wide)";
    const std::string wall = "wall " + std::to_string(o.wall + 1);
    if (o.offset < -0.01)
        return refused(what + " does not fit: it would start " + mm(-o.offset) + " before the start of " + wall + ".");
    if (o.offset + o.width > length + 0.01)
        return refused(what + " does not fit: it needs " + mm(o.offset + o.width) + " from the start of " + wall +
                       ", which is " + mm(length) + " long.");
    for (const auto& other : room.openings)
        if (other.id != o.id && other.wall == o.wall && o.offset < other.offset + other.width - 0.01 &&
            other.offset < o.offset + o.width - 0.01)
            return refused(what + " would overlap opening '" + other.id + "' on " + wall + ".");
    return {};
}

} // namespace

core::Result<RoomSettings> movedRoomWall(const RoomSettings& room, int wall, double distance) {
    if (auto ok = project::checkRoomSettings(room); !ok) return ok.error();
    if (!validWall(room, wall)) return refused(noWall(room, wall));
    if (!std::isfinite(distance)) return refused("The wall movement is not a finite distance.");
    if (distance == 0.0) return room;
    const auto before = project::roomWallSegments(room);
    const std::size_t n = before.size(), i = static_cast<std::size_t>(wall);
    const std::size_t prev = (i + n - 1) % n, next = (i + 1) % n;
    const std::string name = "Wall " + std::to_string(wall + 1);
    const Vec2 out = before[i].outward;
    auto ring = room.interior();
    // Each end corner slides along the neighbouring wall's line until it reaches the new wall line.
    for (const auto& [neighbour, corner] : {std::pair{prev, i}, std::pair{next, next}}) {
        const Vec2 dir = before[neighbour].dir;
        const double across = dot(dir, out);
        if (std::abs(across) < 0.05)
            return refused(name + " cannot be moved on its own: wall " + std::to_string(neighbour + 1) +
                           " continues in the same line. Edit the outline in the Room dialog.");
        ring[corner] = {ring[corner].x + dir.x * distance / across, ring[corner].y + dir.y * distance / across};
    }
    for (std::size_t w : {prev, i, next}) {
        const Vec2 a = ring[w], b = ring[(w + 1) % n];
        const double length = dot({b.x - a.x, b.y - a.y}, before[w].dir);
        if (length < kMinRoomWallLength - 0.01 && length < before[w].length - 0.01)
            return refused(name + " cannot be moved that far: wall " + std::to_string(w + 1) + " would be " +
                           mm(std::max(0.0, length)) + " long (the minimum is " + mm(kMinRoomWallLength) + ").");
    }
    RoomSettings moved = room;
    if (room.outline.empty()) { // still a rectangle: corners 0 and 2 are the minimum and maximum
        moved.origin = ring[0];
        moved.width = ring[2].x - ring[0].x;
        moved.depth = ring[2].y - ring[0].y;
    } else {
        project::setRoomOutline(moved, ring);
    }
    // Openings stay where they are along the wall line, i.e. keep their distance from the fixed corner.
    for (auto& o : moved.openings) {
        const std::size_t w = static_cast<std::size_t>(o.wall);
        o.offset -= dot({ring[w].x - before[w].a.x, ring[w].y - before[w].a.y}, before[w].dir);
    }
    for (const auto& o : moved.openings)
        if (auto ok = openingFits(moved, o, project::roomWallLength(moved, o.wall)); !ok)
            return refused(name + " cannot be moved that far. " + ok.error().message);
    for (auto& o : moved.openings) o.offset = std::max(0.0, o.offset);
    if (auto ok = project::checkRoomSettings(moved); !ok)
        return refused(name + " cannot be moved that far: " + ok.error().message);
    return moved;
}

int roomWallResizeNeighbour(const RoomSettings& room, int wall) {
    if (!validWall(room, wall)) return -1;
    const auto segs = project::roomWallSegments(room);
    const auto& s = segs[static_cast<std::size_t>(wall)];
    const bool alongX = std::abs(s.dir.x) >= std::abs(s.dir.y);
    const bool endIsFar = alongX ? s.b.x > s.a.x : s.b.y > s.a.y;
    const int n = static_cast<int>(segs.size());
    return (wall + (endIsFar ? 1 : n - 1)) % n;
}

core::Result<RoomSettings> resizedRoomWall(const RoomSettings& room, int wall, double length) {
    if (auto ok = project::checkRoomSettings(room); !ok) return ok.error();
    if (!validWall(room, wall)) return refused(noWall(room, wall));
    if (!std::isfinite(length) || length < kMinRoomWallLength)
        return refused("Wall " + std::to_string(wall + 1) + " cannot be " + mm(length) + " long (the minimum is " +
                       mm(kMinRoomWallLength) + ").");
    const auto segs = project::roomWallSegments(room);
    const int other = roomWallResizeNeighbour(room, wall);
    const auto& self = segs[static_cast<std::size_t>(wall)];
    const bool atEnd = other == (wall + 1) % static_cast<int>(segs.size());
    const double grow = length - self.length;
    if (std::abs(grow) < 1e-9) return room;
    const double distance =
        (atEnd ? grow : -grow) * dot(self.dir, segs[static_cast<std::size_t>(other)].outward);
    return movedRoomWall(room, other, distance);
}

PlanWallSnap snapRoomWall(const RoomSettings& room, int wall, double distance,
                          const std::vector<PlanFootprint>& footprints, double tolerance) {
    PlanWallSnap best{distance, {}};
    if (!validWall(room, wall) || !(tolerance >= 0)) return best;
    const auto segs = project::roomWallSegments(room);
    const auto& s = segs[static_cast<std::size_t>(wall)];
    double closest = std::numeric_limits<double>::infinity();
    for (const auto& f : footprints) {
        if (f.bounds.empty()) continue;
        const auto& b = f.bounds;
        double reach = -1e300, u0 = 1e300, u1 = -1e300;
        for (const Vec2 v : {b.min, Vec2{b.max.x, b.min.y}, b.max, Vec2{b.min.x, b.max.y}}) {
            const Vec2 rel{v.x - s.a.x, v.y - s.a.y};
            reach = std::max(reach, dot(rel, s.outward));
            u0 = std::min(u0, dot(rel, s.dir));
            u1 = std::max(u1, dot(rel, s.dir));
        }
        if (u1 <= 0.5 || u0 >= s.length - 0.5) continue;
        const double d = std::abs(reach - distance);
        if (d <= tolerance && d < closest - 1e-9) {
            closest = d;
            best = {reach, f.itemId};
        }
    }
    return best;
}

std::vector<PlanWallOverlap> itemsOverlappingWalls(const RoomSettings& room,
                                                   const std::vector<PlanFootprint>& footprints) {
    std::vector<PlanWallOverlap> out;
    if (!project::checkRoomSettings(room).ok()) return out;
    const auto segs = project::roomWallSegments(room);
    std::vector<std::optional<std::array<Vec2, 4>>> walls;
    for (std::size_t i = 0; i < segs.size(); ++i)
        walls.push_back(project::roomWallFootprint(room, static_cast<int>(i), 0.0, segs[i].length));
    for (const auto& f : footprints) {
        if (f.bounds.empty()) continue;
        const auto b = f.bounds.inflated(-0.5); // flush against a wall is not an overlap
        if (b.empty()) continue;
        const std::array<Vec2, 4> box{b.min, Vec2{b.max.x, b.min.y}, b.max, Vec2{b.min.x, b.max.y}};
        for (std::size_t i = 0; i < walls.size(); ++i)
            if (walls[i] && quadsOverlap(box, *walls[i])) {
                out.push_back({f.itemId, f.name, static_cast<int>(i)});
                break;
            }
    }
    return out;
}

core::Result<void> applyMoveWall(Session& session, int wall, double distance) {
    return editRoom(session, [&](RoomSettings& room) -> core::Result<void> {
        auto moved = movedRoomWall(room, wall, distance);
        if (!moved) return moved.error();
        room = std::move(moved.value());
        return {};
    });
}

core::Result<void> applySetWallLength(Session& session, int wall, double length) {
    return editRoom(session, [&](RoomSettings& room) -> core::Result<void> {
        auto resized = resizedRoomWall(room, wall, length);
        if (!resized) return resized.error();
        room = std::move(resized.value());
        return {};
    });
}

core::Result<void> applySetOpeningDistance(Session& session, const std::string& id, bool fromEnd, double distance) {
    return editRoom(session, [&](RoomSettings& room) -> core::Result<void> {
        for (auto& o : room.openings) {
            if (o.id != id) continue;
            if (!std::isfinite(distance) || distance < 0)
                return refused("Opening '" + id + "' cannot be " + mm(distance) + " from the end of its wall.");
            const double length = project::roomWallLength(room, o.wall);
            o.offset = fromEnd ? length - o.width - distance : distance;
            return openingFits(room, o, length);
        }
        return core::makeError(core::ErrorCode::NotFound, "The room has no opening '" + id + "'.", id);
    });
}

core::Result<void> applySetOpeningWidth(Session& session, const std::string& id, double width) {
    return editRoom(session, [&](RoomSettings& room) -> core::Result<void> {
        for (auto& o : room.openings) {
            if (o.id != id) continue;
            if (!std::isfinite(width) || width <= 0)
                return refused("Opening '" + id + "' cannot be " + mm(width) + " wide.");
            o.width = width;
            return openingFits(room, o, project::roomWallLength(room, o.wall));
        }
        return core::makeError(core::ErrorCode::NotFound, "The room has no opening '" + id + "'.", id);
    });
}


std::optional<PlanWallHit> planWallAt(const RoomSettings& room, Vec2 point, double tolerance) {
    if (!project::checkRoomSettings(room).ok()) return std::nullopt;
    std::optional<PlanWallHit> best;
    const auto segs = project::roomWallSegments(room);
    for (std::size_t i = 0; i < segs.size(); ++i) {
        const int wall = static_cast<int>(i);
        if (isHidden(room, wall) || segs[i].length <= 0) continue;
        const auto quad = project::roomWallFootprint(room, wall, 0.0, segs[i].length);
        if (!quad) continue;
        const double d = quadDistance(point, *quad);
        if (d > tolerance || (best && d >= best->distance)) continue;
        const double u = (point.x - segs[i].a.x) * segs[i].dir.x + (point.y - segs[i].a.y) * segs[i].dir.y;
        best = PlanWallHit{wall, std::clamp(u, 0.0, segs[i].length), d};
    }
    return best;
}

std::string planOpeningAt(const RoomSettings& room, Vec2 point, double tolerance) {
    if (!project::checkRoomSettings(room).ok()) return {};
    std::string best;
    double bestD = 1e300;
    for (const auto& o : room.openings) {
        if (isHidden(room, o.wall)) continue;
        const auto quad = project::roomWallFootprint(room, o.wall, o.offset, o.offset + o.width);
        if (!quad) continue;
        const double d = quadDistance(point, *quad);
        if (d <= tolerance && d < bestD) {
            bestD = d;
            best = o.id;
        }
    }
    return best;
}

PlanRoomShapes planRoomShapes(const RoomSettings& room) {
    PlanRoomShapes out;
    if (room.wallThickness <= 0.0 || !project::checkRoomSettings(room).ok()) return out;
    const auto segs = project::roomWallSegments(room);
    for (std::size_t i = 0; i < segs.size(); ++i) {
        const int wall = static_cast<int>(i);
        const bool hidden = isHidden(room, wall);
        std::vector<const RoomOpening*> ops;
        for (const auto& o : room.openings)
            if (o.wall == wall) ops.push_back(&o);
        std::sort(ops.begin(), ops.end(), [](const auto* a, const auto* b) { return a->offset < b->offset; });
        const auto piece = [&](double u0, double u1) {
            if (u1 - u0 < 0.01) return;
            if (const auto q = project::roomWallFootprint(room, wall, u0, u1)) out.pieces.push_back({wall, hidden, *q});
        };
        double cursor = 0.0;
        for (const auto* o : ops) {
            const double u0 = std::clamp(o->offset, 0.0, segs[i].length);
            const double u1 = std::clamp(o->offset + o->width, 0.0, segs[i].length);
            piece(cursor, u0);
            if (const auto q = project::roomWallFootprint(room, wall, u0, u1)) {
                PlanOpeningShape s;
                s.id = o->id;
                s.kind = o->kind;
                s.wall = wall;
                s.hidden = hidden;
                s.corners = *q;
                s.start = {segs[i].a.x + segs[i].dir.x * u0, segs[i].a.y + segs[i].dir.y * u0};
                s.end = {segs[i].a.x + segs[i].dir.x * u1, segs[i].a.y + segs[i].dir.y * u1};
                s.inward = {-segs[i].outward.x, -segs[i].outward.y};
                out.openings.push_back(std::move(s));
            }
            cursor = std::max(cursor, u1);
        }
        piece(cursor, segs[i].length);
    }
    return out;
}

RoomOpening defaultOpening(const RoomSettings& room, RoomOpening::Kind kind, int wall, double centerOffset) {
    RoomOpening o;
    o.kind = kind;
    o.wall = wall;
    const bool door = kind == RoomOpening::Kind::Door;
    o.width = door ? 900.0 : 1200.0;
    o.height = door ? 2050.0 : 1200.0;
    o.sill = door ? 0.0 : 900.0;
    const double len = project::roomWallLength(room, wall);
    if (len > 0 && o.width > len) o.width = len;
    if (room.height) {
        o.height = std::min(o.height, *room.height);
        o.sill = std::min(o.sill, std::max(0.0, *room.height - o.height));
    }
    o.offset = std::clamp(centerOffset - o.width / 2.0, 0.0, std::max(0.0, len - o.width));
    const std::string prefix = door ? "door-" : "window-";
    for (int n = 1;; ++n) {
        const std::string id = prefix + std::to_string(n);
        if (findOpening(room, id) == nullptr) {
            o.id = id;
            break;
        }
    }
    return o;
}

double clampOpeningOffset(const RoomSettings& room, const std::string& id, double offset) {
    const RoomOpening* self = findOpening(room, id);
    if (self == nullptr) return offset;
    double lo = 0.0, hi = project::roomWallLength(room, self->wall) - self->width;
    for (const auto& o : room.openings) {
        if (&o == self || o.wall != self->wall) continue;
        if (o.offset + o.width <= self->offset + 0.01) lo = std::max(lo, o.offset + o.width);
        else hi = std::min(hi, o.offset - self->width);
    }
    if (hi < lo) return self->offset;
    return std::clamp(offset, lo, hi);
}

core::Result<void> applyAddOpening(Session& session, RoomOpening opening) {
    return editRoom(session, [&](RoomSettings& room) -> core::Result<void> {
        if (opening.id.empty()) opening.id = defaultOpening(room, opening.kind, opening.wall, 0.0).id;
        room.openings.push_back(std::move(opening));
        return {};
    });
}

core::Result<void> applyReplaceOpening(Session& session, const RoomOpening& opening) {
    return editRoom(session, [&](RoomSettings& room) -> core::Result<void> {
        for (auto& o : room.openings)
            if (o.id == opening.id) {
                o = opening;
                return {};
            }
        return core::makeError(core::ErrorCode::NotFound, "The room has no opening '" + opening.id + "'.", opening.id);
    });
}

core::Result<void> applyMoveOpening(Session& session, const std::string& id, double offset) {
    return editRoom(session, [&](RoomSettings& room) -> core::Result<void> {
        const double clamped = clampOpeningOffset(room, id, offset);
        for (auto& o : room.openings)
            if (o.id == id) {
                o.offset = clamped;
                return {};
            }
        return core::makeError(core::ErrorCode::NotFound, "The room has no opening '" + id + "'.", id);
    });
}

core::Result<void> applyRemoveOpening(Session& session, const std::string& id) {
    return editRoom(session, [&](RoomSettings& room) -> core::Result<void> {
        const auto it = std::find_if(room.openings.begin(), room.openings.end(), [&](const auto& o) { return o.id == id; });
        if (it == room.openings.end())
            return core::makeError(core::ErrorCode::NotFound, "The room has no opening '" + id + "'.", id);
        room.openings.erase(it);
        return {};
    });
}

core::Result<void> applySetWallHidden(Session& session, int wall, bool hidden) {
    return editRoom(session, [&](RoomSettings& room) -> core::Result<void> {
        if (wall < 0 || static_cast<std::size_t>(wall) >= room.wallCount())
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "Wall " + std::to_string(wall) + " does not exist (the room has walls 0 to " +
                                       std::to_string(room.wallCount() - 1) + ").");
        auto& h = room.hiddenWalls;
        h.erase(std::remove(h.begin(), h.end(), wall), h.end());
        if (hidden) h.insert(std::upper_bound(h.begin(), h.end(), wall), wall);
        return {};
    });
}

core::Result<void> applySetRoomOutline(Session& session, std::vector<Vec2> corners) {
    return editRoom(session, [&](RoomSettings& room) -> core::Result<void> {
        const std::size_t before = room.wallCount();
        project::setRoomOutline(room, std::move(corners));
        if (room.wallCount() != before) {
            room.openings.clear();
            room.hiddenWalls.clear();
        }
        return {};
    });
}

core::Result<void> applyRoomSettings(Session& session, std::optional<RoomSettings> room) {
    return applyPlanRoom(session, std::move(room));
}

QString describeOpening(const RoomOpening& o) {
    const bool door = o.kind == RoomOpening::Kind::Door;
    const QString kind = QCoreApplication::translate("fos::app::RoomEdit", door ? "Door" : "Window");
    QString text = QCoreApplication::translate("fos::app::RoomEdit", "%1 %2 × %3").arg(kind, planLengthText(o.width),
                                                                                       planLengthText(o.height));
    if (!door && o.sill > 0)
        text += QCoreApplication::translate("fos::app::RoomEdit", ", sill %1").arg(planLengthText(o.sill));
    text += QCoreApplication::translate("fos::app::RoomEdit", ", %1 from the start of wall %2")
                .arg(planLengthText(o.offset))
                .arg(o.wall + 1);
    return text;
}

} // namespace fos::app
