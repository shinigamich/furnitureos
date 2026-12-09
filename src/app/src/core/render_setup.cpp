// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/render_setup.hpp"

#include "fos/project/room_geometry.hpp"

#include <cstdio>

namespace fos::app {
namespace {

[[maybe_unused]] constexpr const char* kLabels[] = {
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change render appearance of {0}"),
};

core::Error invalid(const std::string& msg) { return core::makeError(core::ErrorCode::InvalidArgument, msg); }

std::string hexColor(const domain::Color& c) {
    char buf[8];
    std::snprintf(buf, sizeof buf, "#%02X%02X%02X", c.r, c.g, c.b);
    return buf;
}

std::optional<domain::Color> parseHexColor(const std::string& s) {
    if (s.size() != 7 || s[0] != '#') return std::nullopt;
    unsigned v = 0;
    for (std::size_t i = 1; i < 7; ++i) {
        const char ch = s[i];
        unsigned d = 0;
        if (ch >= '0' && ch <= '9') d = static_cast<unsigned>(ch - '0');
        else if (ch >= 'a' && ch <= 'f') d = static_cast<unsigned>(ch - 'a' + 10);
        else if (ch >= 'A' && ch <= 'F') d = static_cast<unsigned>(ch - 'A' + 10);
        else return std::nullopt;
        v = v * 16u + d;
    }
    return domain::Color{static_cast<std::uint8_t>(v >> 16u), static_cast<std::uint8_t>((v >> 8u) & 0xffu),
                         static_cast<std::uint8_t>(v & 0xffu)};
}

render::Appearance roomAppearance(const project::RoomSolid& s) {
    domain::Material m;
    m.name = s.surfaceName;
    m.color = s.color;
    render::Appearance a = render::appearanceFor(m);
    switch (s.kind) {
    case project::RoomSolid::Kind::Floor:
        if (a.texture == render::TextureKind::None) a.texture = render::TextureKind::Tiles;
        if (a.texture == render::TextureKind::Wood) {
            a.finish = render::Finish::Wood;
            a.roughness = 0.4f;
        } else if (a.texture == render::TextureKind::Tiles || a.texture == render::TextureKind::Stone ||
                   a.texture == render::TextureKind::Marble) {
            a.finish = render::Finish::Melamine;
            a.roughness = 0.3f;
        }
        return a;
    case project::RoomSolid::Kind::Skirting:
        return {render::Finish::Melamine, a.albedo, 0.5f, render::TextureKind::None};
    case project::RoomSolid::Kind::Ceiling:
        return {render::Finish::Matte, a.albedo, 1.0f, render::TextureKind::None};
    default:
        if (a.texture == render::TextureKind::Wood || a.texture == render::TextureKind::Marble ||
            a.texture == render::TextureKind::Stone || a.texture == render::TextureKind::Tiles)
            return {render::Finish::Melamine, a.albedo, 0.4f, a.texture};
        return {render::Finish::Matte, a.albedo, 1.0f, a.texture};
    }
}

/// Squeezes an opening volume (prism through the wall) to a pane of `thickness` mm centred in
/// the wall, along `normal`.
geometry::TriangleMesh paneOf(const geometry::TriangleMesh& opening, geometry::Vec3 normal, double thickness) {
    const geometry::Aabb b = geometry::bounds(opening);
    const geometry::Vec3 c = b.center();
    double lo = 0, hi = 0;
    for (const auto& p : opening.positions) {
        const double d = geometry::dot(p - c, normal);
        lo = std::min(lo, d);
        hi = std::max(hi, d);
    }
    const double half = (hi - lo) / 2;
    const double k = half > thickness / 2 ? (thickness / 2) / half : 1.0;
    geometry::TriangleMesh m = opening;
    for (auto& p : m.positions) {
        const double d = geometry::dot(p - c, normal);
        p = p - normal * (d - d * k);
    }
    return m;
}

} // namespace

core::Result<RenderOverrides> renderOverridesFromJson(const formats::Json& json) {
    RenderOverrides out;
    if (!json.is_object()) return invalid("'" + std::string(kRenderMaterialsKey) + "' must be a JSON object.");
    for (const auto& [id, v] : json.items()) {
        if (!v.is_object()) return invalid("Render appearance of material '" + id + "' must be a JSON object.");
        render::AppearanceOverride o;
        if (const auto it = v.find("color"); it != v.end()) {
            const auto c = it->is_string() ? parseHexColor(it->get<std::string>()) : std::nullopt;
            if (!c) return invalid("Render colour of material '" + id + "' must be \"#RRGGBB\".");
            o.color = c;
        }
        if (const auto it = v.find("roughness"); it != v.end()) {
            if (!it->is_number() || it->get<double>() < 0 || it->get<double>() > 1)
                return invalid("Render roughness of material '" + id + "' must be a number from 0 to 1.");
            o.roughness = it->get<double>();
        }
        if (const auto it = v.find("texture"); it != v.end()) {
            const auto t = it->is_string() ? render::textureFromKey(it->get<std::string>()) : std::nullopt;
            if (!t) return invalid("Render texture of material '" + id + "' is not one of none, wood, stone, marble, concrete, brick, tiles.");
            o.texture = t;
        }
        if (const auto it = v.find("finish"); it != v.end()) {
            const auto f = it->is_string() ? render::finishFromKey(it->get<std::string>()) : std::nullopt;
            if (!f) return invalid("Render finish of material '" + id + "' is not one of matte, melamine, lacquer, wood, glass, brushed-metal, metal.");
            o.finish = f;
        }
        if (!o.empty()) out[id] = o;
    }
    return out;
}

formats::Json renderOverridesToJson(const RenderOverrides& overrides) {
    formats::Json j = formats::Json::object();
    for (const auto& [id, o] : overrides) {
        if (o.empty()) continue;
        formats::Json e = formats::Json::object();
        if (o.color) e["color"] = hexColor(*o.color);
        if (o.roughness) e["roughness"] = *o.roughness;
        if (o.texture) e["texture"] = render::toKey(*o.texture);
        if (o.finish) e["finish"] = render::toKey(*o.finish);
        j[id] = std::move(e);
    }
    return j;
}

core::Result<RenderOverrides> renderOverrides(const project::Project& project) {
    const auto it = project.extra.find(kRenderMaterialsKey);
    if (it == project.extra.end()) return RenderOverrides{};
    return renderOverridesFromJson(*it);
}

project::Command setRenderOverrideCommand(const std::string& materialId,
                                          std::optional<render::AppearanceOverride> appearance) {
    project::Command c;
    c.label = {"Change render appearance of {0}", {materialId}};
    c.apply = [materialId, appearance](project::Project& p) -> core::Result<project::Affected> {
        const auto& mats = p.libraries.materials;
        const auto mat = std::find_if(mats.begin(), mats.end(), [&](const auto& m) { return m.id.str() == materialId; });
        if (mat == mats.end())
            return core::makeError(core::ErrorCode::NotFound, "Material '" + materialId + "' is not in the project library.");
        auto current = renderOverrides(p);
        if (!current.ok()) return current.error();
        RenderOverrides o = std::move(current.value());
        if (appearance && !appearance->empty()) o[materialId] = *appearance;
        else o.erase(materialId);
        if (o.empty()) p.extra.erase(kRenderMaterialsKey);
        else p.extra[kRenderMaterialsKey] = renderOverridesToJson(o);
        project::Affected a;
        a.settings = true;
        return a;
    };
    // Successive edits of the same material (dragging a slider) merge into one undo step.
    c.mergeKey = "render.appearance." + materialId;
    return c;
}

std::optional<geometry::Aabb> renderRoomInterior(const project::Project& project) {
    const auto& room = project.settings.room;
    if (!room || !project::checkRoomSettings(*room).ok()) return std::nullopt;
    geometry::Aabb box;
    for (const geometry::Vec2 p : room->interior()) box.expand(geometry::Vec3{p.x, p.y, 0});
    if (box.empty()) return std::nullopt;
    box.expand(geometry::Vec3{box.min.x, box.min.y, room->height.value_or(project::kDefaultRoomHeight)});
    return box;
}

std::vector<render::ExtraSolid> renderRoomSolids(const project::Project& project) {
    std::vector<render::ExtraSolid> out;
    const auto& room = project.settings.room;
    if (!room) return out;
    const std::vector<project::RoomSolid> solids = project::roomSolids(project);
    const std::vector<project::RoomWallSegment> walls = solids.empty() ? std::vector<project::RoomWallSegment>{}
                                                                       : project::roomWallSegments(*room);
    const auto inwardOf = [&](int wall) -> std::optional<geometry::Vec3> {
        if (wall < 0 || static_cast<std::size_t>(wall) >= walls.size()) return std::nullopt;
        const geometry::Vec2 o = walls[static_cast<std::size_t>(wall)].outward;
        return geometry::Vec3{-o.x, -o.y, 0};
    };
    for (const project::RoomSolid& s : solids) {
        render::ExtraSolid e;
        e.mesh = s.mesh;
        switch (s.kind) {
        case project::RoomSolid::Kind::Floor:
            e.kind = render::SolidKind::Floor;
            e.inward = geometry::Vec3{0, 0, 1};
            break;
        case project::RoomSolid::Kind::Ceiling:
            e.kind = render::SolidKind::Ceiling;
            e.inward = geometry::Vec3{0, 0, -1};
            break;
        case project::RoomSolid::Kind::Wall:
        case project::RoomSolid::Kind::Skirting:
            e.kind = render::SolidKind::Wall;
            e.inward = inwardOf(s.wall);
            break;
        case project::RoomSolid::Kind::Opening: {
            const auto op = std::find_if(room->openings.begin(), room->openings.end(),
                                         [&](const project::RoomOpening& o) { return o.id == s.id; });
            const bool door = op != room->openings.end() ? op->kind == project::RoomOpening::Kind::Door
                                                          : s.surfaceName == "Door";
            const auto in = inwardOf(s.wall);
            if (door || !in) continue; // doorways stay open
            e.kind = render::SolidKind::Other;
            e.inward = in;
            e.mesh = paneOf(s.mesh, *in, 6.0);
            e.appearance = render::Appearance{render::Finish::Glass, {0.93f, 0.97f, 0.95f}, 0.0f, render::TextureKind::None};
            out.push_back(std::move(e));
            continue;
        }
        }
        e.appearance = roomAppearance(s);
        out.push_back(std::move(e));
    }
    return out;
}

render::SceneOptions renderSceneOptions(const project::Project& project) {
    render::SceneOptions o;
    if (auto ov = renderOverrides(project); ov.ok()) o.overrides = std::move(ov.value());
    o.roomSolids = renderRoomSolids(project);
    if (!o.roomSolids.empty()) o.roomInterior = renderRoomInterior(project);
    return o;
}

QString RenderText::preset(render::LightPreset p) {
    switch (p) {
    case render::LightPreset::Day: return tr("Day");
    case render::LightPreset::Evening: return tr("Evening");
    case render::LightPreset::Studio: return tr("Studio");
    }
    return {};
}

QString RenderText::texture(render::TextureKind t) {
    using T = render::TextureKind;
    switch (t) {
    case T::None: return tr("Plain");
    case T::Wood: return tr("Wood grain");
    case T::Stone: return tr("Stone");
    case T::Marble: return tr("Marble");
    case T::Concrete: return tr("Concrete");
    case T::Brick: return tr("Brick");
    case T::Tiles: return tr("Tiles");
    }
    return {};
}

QString RenderText::finish(render::Finish f) {
    using F = render::Finish;
    switch (f) {
    case F::Matte: return tr("Matte");
    case F::Melamine: return tr("Melamine");
    case F::Lacquer: return tr("Gloss lacquer");
    case F::Wood: return tr("Oiled wood");
    case F::Glass: return tr("Glass");
    case F::BrushedMetal: return tr("Brushed metal");
    case F::Metal: return tr("Polished metal");
    }
    return {};
}

QString RenderText::resolution(render::ResolutionPreset r) {
    int w = 0, h = 0;
    render::resolutionOf(r, w, h);
    const QString name = r == render::ResolutionPreset::Hd       ? tr("HD")
                         : r == render::ResolutionPreset::FullHd ? tr("Full HD")
                                                                 : tr("4K");
    return tr("%1 × %2 (%3)").arg(w).arg(h).arg(name);
}

} // namespace fos::app
