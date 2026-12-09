// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/room_edit.hpp"

#include "fos/app/plan_view.hpp"
#include "fos/app/session.hpp"
#include "fos/geometry/polygon.hpp"
#include "fos/project/commands.hpp"
#include "fos/project/room_geometry.hpp"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>
#include <functional>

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

} // namespace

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
