// SPDX-License-Identifier: AGPL-3.0-only
// Room model: polygon rooms, openings, roomSolids() volumes / pieces, codec round trip.
#include "test_support.hpp"

#include "fos/project/codec.hpp"
#include "fos/project/room_geometry.hpp"

#include <algorithm>
#include <cmath>

namespace fos::project::test {
namespace {

using Kind = RoomSolid::Kind;

RoomSettings box() {
    RoomSettings r;
    r.width = 4000;
    r.depth = 3000;
    r.height = 2500;
    r.wallThickness = 100;
    return r;
}

double wallVolume(const std::vector<RoomSolid>& s) {
    double v = 0;
    for (const auto& x : s)
        if (x.kind == Kind::Wall) v += geometry::volume(x.mesh);
    return v;
}
std::size_t count(const std::vector<RoomSolid>& s, Kind k) {
    std::size_t n = 0;
    for (const auto& x : s) n += x.kind == k;
    return n;
}
const RoomSolid* find(const std::vector<RoomSolid>& s, const std::string& id) {
    for (const auto& x : s)
        if (x.id == id) return &x;
    return nullptr;
}

TEST(RoomGeometry, PlainRoomHasFloorAndFourMitredWalls) {
    const auto s = roomSolids(box());
    ASSERT_EQ(s.size(), 5u);
    EXPECT_EQ(s[0].kind, Kind::Floor);
    EXPECT_EQ(count(s, Kind::Wall), 4u);
    // Floor: 4000 x 3000 x 50 = 6.0e8 mm3.
    EXPECT_NEAR(geometry::volume(s[0].mesh), 6.0e8, 1.0);
    // Walls: outer 4200 x 3200 minus inner 4000 x 3000 = 1.44e6 mm2, times 2500 = 3.6e9 mm3.
    EXPECT_NEAR(wallVolume(s), 3.6e9, 10.0);
    // Walls lie outside the interior: overall x range -100 .. 4100.
    double minx = 1e9, maxx = -1e9;
    for (const auto& x : s)
        if (x.kind == Kind::Wall)
            for (const auto& p : x.mesh.positions) { minx = std::min(minx, p.x); maxx = std::max(maxx, p.x); }
    EXPECT_NEAR(minx, -100, 1e-9);
    EXPECT_NEAR(maxx, 4100, 1e-9);
    for (const auto& x : s) EXPECT_TRUE(geometry::isWatertight(x.mesh)) << x.id;
}

TEST(RoomGeometry, NoRoomOrInvalidRoomGivesNoSolids) {
    Project p = newProject(meta());
    EXPECT_TRUE(roomSolids(p).empty());
    RoomSettings bad = box();
    bad.ceiling = true;
    bad.height.reset();
    EXPECT_TRUE(roomSolids(bad).empty());
    p.settings.room = box();
    EXPECT_EQ(roomSolids(p).size(), 5u);
}

TEST(RoomGeometry, ZeroThicknessDrawsNoWalls) {
    RoomSettings r = box();
    r.wallThickness = 0;
    const auto s = roomSolids(r);
    ASSERT_EQ(s.size(), 1u);
    EXPECT_EQ(s[0].kind, Kind::Floor);
}

TEST(RoomGeometry, WindowAndDoorCutTheirWalls) {
    RoomSettings r = box();
    r.openings.push_back({RoomOpening::Kind::Window, "window-1", 0, 1000, 1200, 1000, 900});
    r.openings.push_back({RoomOpening::Kind::Door, "door-1", 1, 500, 900, 2050, 0});
    const auto s = roomSolids(r);
    // Wall 0: before, below, above, after = 4 pieces. Wall 1: before, above, after = 3. Walls 2, 3: 1 each.
    EXPECT_EQ(count(s, Kind::Wall), 9u);
    EXPECT_EQ(count(s, Kind::Opening), 2u);
    // Removed: window 1200 x 100 x 1000 = 1.2e8, door 900 x 100 x 2050 = 1.845e8.
    EXPECT_NEAR(wallVolume(s), 3.6e9 - 1.2e8 - 1.845e8, 10.0);
    const auto* w = find(s, "window-1");
    ASSERT_NE(w, nullptr);
    EXPECT_NEAR(geometry::volume(w->mesh), 1.2e8, 1.0);
    EXPECT_EQ(w->surfaceName, "Window");
    // The window occupies x 1000..2200, z 900..1900, y -100..0 (wall 0 is the south wall).
    const auto bb = geometry::bounds(w->mesh);
    EXPECT_NEAR(bb.min.x, 1000, 1e-9);
    EXPECT_NEAR(bb.max.x, 2200, 1e-9);
    EXPECT_NEAR(bb.min.y, -100, 1e-9);
    EXPECT_NEAR(bb.max.y, 0, 1e-9);
    EXPECT_NEAR(bb.min.z, 900, 1e-9);
    EXPECT_NEAR(bb.max.z, 1900, 1e-9);
    // The east door starts 500 mm up the east wall (wall 1 runs +y at x = 4000).
    const auto* d = find(s, "door-1");
    ASSERT_NE(d, nullptr);
    const auto db = geometry::bounds(d->mesh);
    EXPECT_NEAR(db.min.y, 500, 1e-9);
    EXPECT_NEAR(db.max.y, 1400, 1e-9);
    EXPECT_NEAR(db.min.x, 4000, 1e-9);
    EXPECT_NEAR(db.max.z, 2050, 1e-9);
}

TEST(RoomGeometry, OpeningAtWallEndAndSillAboveWallHeight) {
    RoomSettings r = box();
    r.openings.push_back({RoomOpening::Kind::Door, "door-1", 2, 0, 900, 2000, 0});
    auto s = roomSolids(r);
    EXPECT_EQ(count(s, Kind::Wall), 4u + 1u); // wall 2: above + after, others 1 each -> 3 + 2
    r.openings.clear();
    r.height = 2500;
    r.openings.push_back({RoomOpening::Kind::Window, "w", 0, 100, 500, 400, 2500}); // sill at the ceiling: no cut
    EXPECT_FALSE(checkRoomSettings(r).ok());  // 2900 mm top in a 2500 mm room
}

TEST(RoomGeometry, LShapedRoomMatchesHandVolumes) {
    RoomSettings r = box();
    setRoomOutline(r, {{0, 0}, {4000, 0}, {4000, 1500}, {2000, 1500}, {2000, 3000}, {0, 3000}});
    ASSERT_TRUE(checkRoomSettings(r).ok()) << checkRoomSettings(r).error().message;
    EXPECT_EQ(r.wallCount(), 6u);
    const auto s = roomSolids(r);
    EXPECT_EQ(count(s, Kind::Wall), 6u);
    // Floor: 4000*1500 + 2000*1500 = 9.0e6 mm2 x 50.
    EXPECT_NEAR(geometry::volume(s[0].mesh), 4.5e8, 10.0);
    // Mitred offset by t = 100: P*t + (5 convex - 1 reflex) t^2 = 14000*100 + 4*1e4 = 1.44e6 mm2 x 2500.
    EXPECT_NEAR(wallVolume(s), 3.6e9, 100.0);
    EXPECT_NEAR(roomWallLength(r, 2), 2000, 1e-9);

    // The same room entered clockwise gives the same walls (outside the room).
    RoomSettings cw = r;
    std::reverse(cw.outline.begin(), cw.outline.end());
    EXPECT_NEAR(wallVolume(roomSolids(cw)), 3.6e9, 100.0);
}

TEST(RoomGeometry, HiddenWallsAndTheirOpeningsAreOmitted) {
    RoomSettings r = box();
    r.openings.push_back({RoomOpening::Kind::Window, "window-1", 2, 500, 1000, 1000, 900});
    r.hiddenWalls = {2};
    const auto s = roomSolids(r);
    EXPECT_EQ(count(s, Kind::Wall), 3u);
    EXPECT_EQ(count(s, Kind::Opening), 0u);
    // Wall 2 (north) is a trapezoid 4000 inner / 4200 outer: 4100 * 100 * 2500 = 1.025e9.
    EXPECT_NEAR(wallVolume(s), 3.6e9 - 1.025e9, 10.0);
}

TEST(RoomGeometry, CeilingSkirtingAndColours) {
    RoomSettings r = box();
    r.ceiling = true;
    r.skirtingHeight = 100;
    r.floorColor = domain::Color{10, 20, 30};
    r.floorName = "Oak";
    r.openings.push_back({RoomOpening::Kind::Door, "door-1", 1, 500, 900, 2050, 0});
    const auto s = roomSolids(r);
    EXPECT_EQ(s.front().color, (domain::Color{10, 20, 30}));
    EXPECT_EQ(s.front().surfaceName, "Oak");
    ASSERT_EQ(count(s, Kind::Ceiling), 1u);
    EXPECT_EQ(s.back().kind, Kind::Ceiling);
    EXPECT_NEAR(geometry::bounds(s.back().mesh).min.z, 2500, 1e-9);
    // Skirting: walls 0, 2, 3 one strip each, wall 1 split by the door into [0,500] and [1400,3000].
    EXPECT_EQ(count(s, Kind::Skirting), 5u);
    const auto* piece = find(s, "skirting-1-2");
    ASSERT_NE(piece, nullptr);
    EXPECT_NEAR(geometry::volume(piece->mesh), 1600.0 * 12.0 * 100.0, 1.0); // 1600 mm long strip
}

TEST(RoomGeometry, ValidationNamesTheProblem) {
    RoomSettings r = box();
    r.openings.push_back({RoomOpening::Kind::Window, "a", 0, 3500, 1000, 1000, 900});
    auto e = checkRoomSettings(r);
    ASSERT_FALSE(e.ok());
    EXPECT_NE(e.error().message.find("only 4000 mm long"), std::string::npos) << e.error().message;

    r.openings = {{RoomOpening::Kind::Window, "a", 0, 100, 1000, 1000, 900},
                  {RoomOpening::Kind::Window, "b", 0, 1000, 1000, 1000, 900}};
    e = checkRoomSettings(r);
    ASSERT_FALSE(e.ok());
    EXPECT_NE(e.error().message.find("overlap"), std::string::npos);

    r.openings = {{RoomOpening::Kind::Door, "d", 7, 0, 900, 2000, 0}};
    EXPECT_FALSE(checkRoomSettings(r).ok());
    r.openings = {{RoomOpening::Kind::Door, "d", 0, 0, 900, 2000, 50}};
    EXPECT_FALSE(checkRoomSettings(r).ok());
    r.openings = {{RoomOpening::Kind::Door, "d", 0, 0, 900, 2000, 0}, {RoomOpening::Kind::Window, "d", 1, 0, 900, 900, 900}};
    EXPECT_FALSE(checkRoomSettings(r).ok()); // duplicate id

    r = box();
    r.hiddenWalls = {4};
    EXPECT_FALSE(checkRoomSettings(r).ok());
    r.hiddenWalls = {2, 1};
    EXPECT_FALSE(checkRoomSettings(r).ok());

    // Bow-tie outline and an outline whose box differs from width / depth.
    r = box();
    r.outline = {{0, 0}, {4000, 3000}, {4000, 0}, {0, 3000}};
    EXPECT_FALSE(checkRoomSettings(r).ok());
    r = box();
    r.outline = {{0, 0}, {3000, 0}, {3000, 3000}};
    EXPECT_FALSE(checkRoomSettings(r).ok());
}

TEST(RoomGeometry, CodecRoundTripAndPlainRoomKeysUnchanged) {
    Project p = newProject(meta());
    p.settings.room = box();
    auto j = projectToJson(p);
    // A plain rectangular room writes exactly the old keys.
    std::vector<std::string> keys;
    for (const auto& [k, v] : j["settings"]["room"].items()) keys.push_back(k);
    std::sort(keys.begin(), keys.end());
    EXPECT_EQ(keys, (std::vector<std::string>{"depth", "height", "origin", "wallThickness", "width"}));

    RoomSettings r = box();
    setRoomOutline(r, {{-500, 200}, {3500, 200}, {3500, 1700}, {1500, 1700}, {1500, 3200}, {-500, 3200}});
    r.hiddenWalls = {1, 3};
    r.ceiling = true;
    r.floorColor = domain::Color{1, 2, 255};
    r.floorName = "Oak parquet";
    r.wallColor = domain::Color{240, 240, 235};
    r.wallName = "Matt white";
    r.skirtingHeight = 80;
    r.openings.push_back({RoomOpening::Kind::Window, "window-1", 0, 300.5, 1200, 1100, 900});
    r.openings.push_back({RoomOpening::Kind::Door, "door-1", 5, 200, 900, 2050, 0});
    p.settings.room = r;
    j = projectToJson(p);
    auto back = projectFromJson(j);
    ASSERT_TRUE(back.ok()) << back.error().message;
    ASSERT_TRUE(back.value().settings.room.has_value());
    EXPECT_EQ(*back.value().settings.room, r);
    EXPECT_EQ(projectToJson(back.value()).dump(), j.dump());

    auto bad = j;
    bad["settings"]["room"]["openings"][0]["kind"] = "gate";
    EXPECT_FALSE(projectFromJson(bad).ok());
    bad = j;
    bad["settings"]["room"]["floorColor"] = "red";
    EXPECT_FALSE(projectFromJson(bad).ok());
    bad = j;
    bad["settings"]["room"]["openings"][1]["wall"] = 9;
    EXPECT_FALSE(projectFromJson(bad).ok());
}

TEST(RoomGeometry, SetRoomCommandValidatesOpenings) {
    Document doc(newProject(meta()));
    RoomSettings r = box();
    r.openings.push_back({RoomOpening::Kind::Window, "w", 0, 100, 5000, 1000, 900});
    EXPECT_FALSE(doc.execute(commands::setRoom(r)).ok());
    r.openings[0].width = 1000;
    EXPECT_TRUE(doc.execute(commands::setRoom(r)).ok());
}

} // namespace
} // namespace fos::project::test
