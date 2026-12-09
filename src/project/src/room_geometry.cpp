// SPDX-License-Identifier: AGPL-3.0-only
// Display solids of the room: floor, mitred walls with window / door cut-outs, skirting, ceiling.
#include "fos/project/room_geometry.hpp"

#include "fos/geometry/polygon.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace fos::project {
namespace {

using geometry::TriangleMesh;
using geometry::Vec2;
using geometry::Vec3;

constexpr double kEps = 0.01;  // mm: pieces narrower than this are dropped
constexpr domain::Color kDefaultFloor{196, 168, 135};
constexpr domain::Color kDefaultWall{232, 228, 220};
constexpr domain::Color kDefaultCeiling{244, 244, 240};
constexpr domain::Color kDefaultSkirting{250, 250, 248};
constexpr domain::Color kWindowColor{165, 205, 232};
constexpr domain::Color kDoorColor{150, 112, 72};

void addTri(TriangleMesh& m, Vec3 a, Vec3 b, Vec3 c, Vec3 n) {
    const auto base = static_cast<std::uint32_t>(m.positions.size());
    for (const Vec3 p : {a, b, c}) {
        m.positions.push_back(p);
        m.normals.push_back(n);
    }
    m.indices.insert(m.indices.end(), {base, base + 1, base + 2});
}

/// Vertical prism over a plan quad (any winding) from z0 to z1; flat normals, CCW from outside.
TriangleMesh quadPrism(std::array<Vec2, 4> r, double z0, double z1) {
    TriangleMesh m;
    double a2 = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        const Vec2 p = r[i], q = r[(i + 1) % 4];
        a2 += p.x * q.y - q.x * p.y;
    }
    if (a2 < 0) std::swap(r[1], r[3]);
    const auto v = [&](std::size_t i, double z) { return Vec3{r[i].x, r[i].y, z}; };
    addTri(m, v(0, z0), v(2, z0), v(1, z0), {0, 0, -1});
    addTri(m, v(0, z0), v(3, z0), v(2, z0), {0, 0, -1});
    addTri(m, v(0, z1), v(1, z1), v(2, z1), {0, 0, 1});
    addTri(m, v(0, z1), v(2, z1), v(3, z1), {0, 0, 1});
    for (std::size_t i = 0; i < 4; ++i) {
        const Vec2 p = r[i], q = r[(i + 1) % 4];
        const double dx = q.x - p.x, dy = q.y - p.y, len = std::hypot(dx, dy);
        if (len < 1e-9) continue;
        const Vec3 n{dy / len, -dx / len, 0};
        addTri(m, v(i, z0), v((i + 1) % 4, z0), v((i + 1) % 4, z1), n);
        addTri(m, v(i, z0), v((i + 1) % 4, z1), v(i, z1), n);
    }
    return m;
}

Vec2 plus(Vec2 a, Vec2 b, double s = 1.0) { return {a.x + b.x * s, a.y + b.y * s}; }

/// Flat slab over the interior polygon between z0 and z1.
TriangleMesh slab(const std::vector<Vec2>& ring, double z0, double z1) {
    auto r = geometry::makePrism(geometry::Polygon2{ring}, z1 - z0);
    if (!r) return {};
    TriangleMesh m = std::move(r.value());
    for (auto& p : m.positions) p.z += z0;
    return m;
}

struct Wall {
    RoomWallSegment seg;
    Vec2 outerStart, outerEnd;  // mitred outer corners (plan)
};

std::vector<Wall> buildWalls(const RoomSettings& room) {
    const auto segs = roomWallSegments(room);
    const double t = room.wallThickness;
    const std::size_t n = segs.size();
    std::vector<Wall> walls(n);
    for (std::size_t i = 0; i < n; ++i) walls[i].seg = segs[i];
    for (std::size_t i = 0; i < n; ++i) {
        const auto& prev = segs[(i + n - 1) % n];
        const auto& cur = segs[i];
        const double dot = prev.outward.x * cur.outward.x + prev.outward.y * cur.outward.y;
        Vec2 corner;
        if (1.0 + dot > 0.05) {
            const double k = t / (1.0 + dot);
            corner = {cur.a.x + (prev.outward.x + cur.outward.x) * k, cur.a.y + (prev.outward.y + cur.outward.y) * k};
        } else {
            corner = plus(cur.a, cur.outward, t);  // hairpin corner: no sensible mitre
        }
        walls[i].outerStart = corner;
        walls[(i + n - 1) % n].outerEnd = corner;
    }
    return walls;
}

struct Context {
    const RoomSettings& room;
    std::vector<Wall> walls;
    double height;
    domain::Color wallColor, skirtColor;
    std::vector<RoomSolid> out;

    void add(RoomSolid::Kind kind, std::string id, int wall, TriangleMesh mesh, domain::Color c, std::string name) {
        if (mesh.empty()) return;
        out.push_back({kind, std::move(id), wall, std::move(mesh), c, std::move(name)});
    }

    /// Plan quad of the wall column [u0, u1] (distances along the wall from its start): inner face
    /// to outer face, perpendicular to the wall except at the mitred ends of the wall.
    std::array<Vec2, 4> column(const Wall& w, double u0, double u1) const {
        const auto& s = w.seg;
        const double t = room.wallThickness;
        const Vec2 i0 = plus(s.a, s.dir, u0), i1 = plus(s.a, s.dir, u1);
        return {i0, i1, u1 >= s.length - kEps ? w.outerEnd : plus(i1, s.outward, t),
                u0 <= kEps ? w.outerStart : plus(i0, s.outward, t)};
    }

    void wall(int index) {
        const auto& w = walls[static_cast<std::size_t>(index)];
        const double len = w.seg.length;
        std::vector<const RoomOpening*> ops;
        for (const auto& o : room.openings)
            if (o.wall == index && o.sill < height - kEps) ops.push_back(&o);
        std::sort(ops.begin(), ops.end(), [](const auto* a, const auto* b) { return a->offset < b->offset; });
        const std::string base = "wall-" + std::to_string(index);
        int piece = 0;
        const auto emit = [&](double u0, double u1, double z0, double z1) {
            if (u1 - u0 < kEps || z1 - z0 < kEps) return;
            const bool single = ops.empty();
            std::string id = single ? base : base + "-" + std::to_string(++piece);
            add(RoomSolid::Kind::Wall, id, index, quadPrism(column(w, u0, u1), z0, z1), wallColor, room.wallName);
        };
        double cursor = 0.0;
        for (const auto* o : ops) {
            const double u0 = std::clamp(o->offset, 0.0, len), u1 = std::clamp(o->offset + o->width, 0.0, len);
            emit(cursor, u0, 0.0, height);
            const double top = std::min(o->sill + o->height, height);
            emit(u0, u1, 0.0, o->sill);
            emit(u0, u1, top, height);
            const bool door = o->kind == RoomOpening::Kind::Door;
            add(RoomSolid::Kind::Opening, o->id, index, quadPrism(column(w, u0, u1), o->sill, top),
                door ? kDoorColor : kWindowColor, door ? "Door" : "Window");
            cursor = std::max(cursor, u1);
        }
        emit(cursor, len, 0.0, height);
    }

    void skirting(int index) {
        const auto& w = walls[static_cast<std::size_t>(index)];
        const double len = w.seg.length;
        const double h = std::min(room.skirtingHeight, height);
        std::vector<std::pair<double, double>> gaps;
        for (const auto& o : room.openings)
            if (o.wall == index && o.kind == RoomOpening::Kind::Door)
                gaps.emplace_back(std::clamp(o.offset, 0.0, len), std::clamp(o.offset + o.width, 0.0, len));
        std::sort(gaps.begin(), gaps.end());
        int piece = 0;
        const auto strip = [&](double u0, double u1) {
            if (u1 - u0 < kEps) return;
            const Vec2 p0 = plus(w.seg.a, w.seg.dir, u0), p1 = plus(w.seg.a, w.seg.dir, u1);
            const std::array<Vec2, 4> q{p0, p1, plus(p1, w.seg.outward, -kRoomSkirtingThickness),
                                        plus(p0, w.seg.outward, -kRoomSkirtingThickness)};
            add(RoomSolid::Kind::Skirting, "skirting-" + std::to_string(index) + "-" + std::to_string(++piece), index,
                quadPrism(q, 0.0, h), skirtColor, "Skirting");
        };
        double cursor = 0.0;
        for (const auto& [g0, g1] : gaps) {
            strip(cursor, g0);
            cursor = std::max(cursor, g1);
        }
        strip(cursor, len);
    }
};

} // namespace

std::vector<RoomWallSegment> roomWallSegments(const RoomSettings& room) {
    const auto ring = room.interior();
    const double sign = geometry::signedArea(geometry::Polygon2{ring}) >= 0 ? 1.0 : -1.0;
    std::vector<RoomWallSegment> out;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        RoomWallSegment s;
        s.a = ring[i];
        s.b = ring[(i + 1) % ring.size()];
        s.length = std::hypot(s.b.x - s.a.x, s.b.y - s.a.y);
        if (s.length > 0) s.dir = {(s.b.x - s.a.x) / s.length, (s.b.y - s.a.y) / s.length};
        s.outward = {s.dir.y * sign, -s.dir.x * sign};
        out.push_back(s);
    }
    return out;
}

std::optional<std::array<Vec2, 4>> roomWallFootprint(const RoomSettings& room, int wall, double u0, double u1) {
    if (!checkRoomSettings(room) || wall < 0 || static_cast<std::size_t>(wall) >= room.wallCount()) return std::nullopt;
    const auto walls = buildWalls(room);
    const auto& w = walls[static_cast<std::size_t>(wall)];
    if (!(u0 >= 0.0 && u1 > u0 && u1 <= w.seg.length + kEps)) return std::nullopt;
    Context cx{room, {}, 0.0, {}, {}, {}};
    return cx.column(w, u0, u1);
}

std::vector<RoomSolid> roomSolids(const RoomSettings& room) {
    if (!checkRoomSettings(room)) return {};
    const auto isHidden = [&](int w) {
        return std::binary_search(room.hiddenWalls.begin(), room.hiddenWalls.end(), w);
    };
    Context cx{room,
               buildWalls(room),
               room.height.value_or(kDefaultRoomHeight),
               room.wallColor.value_or(kDefaultWall),
               kDefaultSkirting,
               {}};
    const auto ring = room.interior();
    cx.add(RoomSolid::Kind::Floor, "floor", -1, slab(ring, -kRoomSlabThickness, 0.0),
           room.floorColor.value_or(kDefaultFloor), room.floorName);
    for (int i = 0; i < static_cast<int>(room.wallCount()); ++i) {
        if (isHidden(i)) continue;
        if (room.wallThickness > 0.0) cx.wall(i);
        if (room.skirtingHeight > 0.0) cx.skirting(i);
    }
    if (room.ceiling && room.height) cx.add(RoomSolid::Kind::Ceiling, "ceiling", -1, slab(ring, cx.height, cx.height + kRoomSlabThickness), kDefaultCeiling, "");
    return std::move(cx.out);
}

std::vector<RoomSolid> roomSolids(const Project& project) {
    if (!project.settings.room) return {};
    return roomSolids(*project.settings.room);
}

} // namespace fos::project
