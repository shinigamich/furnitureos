// SPDX-License-Identifier: AGPL-3.0-only
// JSON of ProjectSettings::room. Optional features (outline, openings, colours ...) are written
// only when used, so files of plain rectangular rooms stay byte for byte the same.
#include "codec_common.hpp"

#include <cstdio>

namespace fos::project::detail {
namespace {

constexpr std::size_t kMaxOpenings = 1000;

std::string colorHex(domain::Color c) {
    char buf[8];
    std::snprintf(buf, sizeof buf, "#%02x%02x%02x", c.r, c.g, c.b);
    return buf;
}

std::optional<domain::Color> parseHex(const std::string& s) {
    if (s.size() != 7 || s[0] != '#') return std::nullopt;
    unsigned v = 0;
    for (std::size_t i = 1; i < 7; ++i) {
        const char ch = s[i];
        unsigned d;
        if (ch >= '0' && ch <= '9') d = static_cast<unsigned>(ch - '0');
        else if (ch >= 'a' && ch <= 'f') d = static_cast<unsigned>(ch - 'a') + 10u;
        else if (ch >= 'A' && ch <= 'F') d = static_cast<unsigned>(ch - 'A') + 10u;
        else return std::nullopt;
        v = v * 16u + d;
    }
    return domain::Color{static_cast<std::uint8_t>(v >> 16), static_cast<std::uint8_t>((v >> 8) & 0xFFu),
                         static_cast<std::uint8_t>(v & 0xFFu)};
}

void readColor(Reader& r, std::string_view key, std::optional<domain::Color>& out) {
    const Json* v = r.find(key);
    if (v == nullptr) return;
    if (v->is_string())
        if (auto c = parseHex(v->get<std::string>())) {
            out = *c;
            return;
        }
    r.failAt(key, "expected a colour like \"#a1b2c3\", got " + describe(*v));
}

core::Result<RoomOpening> openingFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "room opening");
    RoomOpening o;
    r.text("id", o.id, true, true);
    r.token("kind", o.kind,
            [](std::string_view s) -> std::optional<RoomOpening::Kind> {
                if (s == "window") return RoomOpening::Kind::Window;
                if (s == "door") return RoomOpening::Kind::Door;
                return std::nullopt;
            },
            "\"window\", \"door\"", true);
    r.integer("wall", o.wall, 0, true);
    r.number("offset", o.offset, Num::NonNegative, true);
    r.number("width", o.width, Num::Positive, true);
    r.number("height", o.height, Num::Positive, true);
    r.number("sill", o.sill, Num::NonNegative);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    return o;
}

} // namespace

Json roomToJson(const RoomSettings& r) {
    Json room = Json::object();
    room["width"] = r.width;
    room["depth"] = r.depth;
    if (r.height) room["height"] = *r.height;
    room["wallThickness"] = r.wallThickness;
    room["origin"] = writeVec2(r.origin);
    if (!r.outline.empty()) {
        Json pts = Json::array();
        for (const auto& v : r.outline) pts.push_back(writeVec2(v));
        room["outline"] = std::move(pts);
    }
    if (!r.hiddenWalls.empty()) room["hiddenWalls"] = r.hiddenWalls;
    if (r.ceiling) room["ceiling"] = true;
    if (r.floorColor) room["floorColor"] = colorHex(*r.floorColor);
    if (!r.floorName.empty()) room["floorName"] = r.floorName;
    if (r.wallColor) room["wallColor"] = colorHex(*r.wallColor);
    if (!r.wallName.empty()) room["wallName"] = r.wallName;
    if (r.skirtingHeight != 0.0) room["skirtingHeight"] = r.skirtingHeight;
    if (!r.openings.empty()) {
        Json list = Json::array();
        for (const auto& o : r.openings) {
            Json j = Json::object();
            j["id"] = o.id;
            j["kind"] = o.kind == RoomOpening::Kind::Door ? "door" : "window";
            j["wall"] = o.wall;
            j["offset"] = o.offset;
            j["width"] = o.width;
            j["height"] = o.height;
            if (o.sill != 0.0) j["sill"] = o.sill;
            list.push_back(std::move(j));
        }
        room["openings"] = std::move(list);
    }
    return room;
}

core::Result<RoomSettings> roomFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "room settings");
    RoomSettings room;
    r.number("width", room.width, Num::Positive, true);
    r.number("depth", room.depth, Num::Positive, true);
    r.optionalNumber("height", room.height, Num::Positive);
    r.number("wallThickness", room.wallThickness, Num::NonNegative);
    r.vec2("origin", room.origin);
    r.limitArray("outline", 512, "room outline corners");
    r.array("outline", room.outline, readVec2);
    r.limitArray("hiddenWalls", 512, "hidden walls");
    if (const Json* hw = r.find("hiddenWalls")) {
        if (!hw->is_array()) r.failAt("hiddenWalls", "expected an array, got " + describe(*hw));
        else
            for (const auto& e : *hw) {
                if (!e.is_number_integer()) { r.failAt("hiddenWalls", "expected integers, got " + describe(e)); break; }
                room.hiddenWalls.push_back(e.get<int>());
            }
    }
    r.boolean("ceiling", room.ceiling);
    readColor(r, "floorColor", room.floorColor);
    r.text("floorName", room.floorName);
    readColor(r, "wallColor", room.wallColor);
    r.text("wallName", room.wallName);
    r.number("skirtingHeight", room.skirtingHeight, Num::NonNegative);
    r.limitArray("openings", kMaxOpenings, "room openings");
    r.array("openings", room.openings, openingFromJson);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    if (auto c = checkRoomSettings(room); !c) return schemaError(std::string(path), c.error().message);
    return room;
}

} // namespace fos::project::detail
