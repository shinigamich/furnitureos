// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/render/appearance.hpp"

#include <array>
#include <cctype>
#include <utility>

namespace fos::render {
namespace {

/// ASCII and Cyrillic (Ukrainian and Russian letters, UTF-8) to lower case, so that keywords match
/// names typed in either script; other bytes are kept as they are.
std::string lower(std::string_view s) {
    std::string out(s);
    for (std::size_t i = 0; i < out.size(); ++i) {
        const auto b = static_cast<unsigned char>(out[i]);
        if (b < 0x80) {
            out[i] = static_cast<char>(std::tolower(b));
            continue;
        }
        if (i + 1 >= out.size()) break;
        const auto n = static_cast<unsigned char>(out[i + 1]);
        if (b == 0xD0 && n >= 0x90 && n <= 0x9F) { // А..П -> а..п
            out[i + 1] = static_cast<char>(n + 0x20);
        } else if (b == 0xD0 && n >= 0xA0 && n <= 0xAF) { // Р..Я -> р..я
            out[i] = static_cast<char>(0xD1);
            out[i + 1] = static_cast<char>(n - 0x20);
        } else if (b == 0xD0 && n >= 0x80 && n <= 0x8F) { // Ѐ..Џ (Є, І, Ї) -> ѐ..џ
            out[i] = static_cast<char>(0xD1);
            out[i + 1] = static_cast<char>(n + 0x10);
        } else if (b == 0xD2 && n == 0x90) { // Ґ -> ґ
            out[i + 1] = static_cast<char>(0x91);
        }
        ++i;
    }
    return out;
}

bool containsAny(const std::string& s, std::initializer_list<const char*> words) {
    for (const char* w : words)
        if (s.find(w) != std::string::npos) return true;
    return false;
}

std::optional<TextureKind> textureByKeyword(const std::string& s) {
    if (s.empty()) return std::nullopt;
    if (containsAny(s, {"marble", "мармур"})) return TextureKind::Marble;
    if (containsAny(s, {"granite", "stone", "quartz", "terrazzo", "граніт", "камін", "камен", "кварц"}))
        return TextureKind::Stone;
    if (containsAny(s, {"concrete", "cement", "beton", "бетон", "цемент"})) return TextureKind::Concrete;
    if (containsAny(s, {"brick", "цегл"})) return TextureKind::Brick;
    if (containsAny(s, {"tile", "плитк"})) return TextureKind::Tiles;
    if (containsAny(s, {"oak", "walnut", "ash", "beech", "maple", "cherry", "pine", "wood", "veneer", "teak", "elm", "дуб",
                        "горіх", "ясен", "бук", "клен", "вишн", "черешн", "сосн", "дерев", "шпон", "вільх", "parquet",
                        "laminate floor", "floorboard", "паркет", "ламінат"}))
        return TextureKind::Wood;
    return std::nullopt;
}

bool metallic(const std::string& s) {
    return containsAny(s, {"steel", "alu", "metal", "inox", "chrome", "сталь", "сталев", "алюмін", "метал", "хром", "нерж"});
}

float defaultRoughness(Finish f, TextureKind t) {
    if (f == Finish::Melamine && (t == TextureKind::Stone || t == TextureKind::Marble)) return 0.25f;
    switch (f) {
    case Finish::Matte: return 1.0f;
    case Finish::Melamine: return 0.5f;
    case Finish::Lacquer: return 0.12f;
    case Finish::Wood: return 0.45f;
    case Finish::Glass: return 0.0f;
    case Finish::BrushedMetal: return 0.35f;
    case Finish::Metal: return 0.08f;
    }
    return 0.5f;
}

V3 colorOf(const domain::Color& c) { return linearFromSrgb8(c.r, c.g, c.b); }

constexpr std::array<std::pair<TextureKind, const char*>, 7> kTextureKeys{{
    {TextureKind::None, "none"},
    {TextureKind::Wood, "wood"},
    {TextureKind::Stone, "stone"},
    {TextureKind::Marble, "marble"},
    {TextureKind::Concrete, "concrete"},
    {TextureKind::Brick, "brick"},
    {TextureKind::Tiles, "tiles"},
}};
constexpr std::array<std::pair<Finish, const char*>, 7> kFinishKeys{{
    {Finish::Matte, "matte"},
    {Finish::Melamine, "melamine"},
    {Finish::Lacquer, "lacquer"},
    {Finish::Wood, "wood"},
    {Finish::Glass, "glass"},
    {Finish::BrushedMetal, "brushed-metal"},
    {Finish::Metal, "metal"},
}};

} // namespace

Appearance appearanceFor(const domain::Material& m) {
    Appearance a;
    a.albedo = colorOf(m.color);
    if (m.kind == domain::MaterialKind::Glass) {
        a.finish = Finish::Glass;
        // Clear glass: keep a hint of the display colour (greenish float glass by default).
        a.albedo = lerp(V3{1, 1, 1}, a.albedo, 0.25f);
        a.roughness = 0.0f;
        return a;
    }
    const std::string tex = lower(m.texture), name = lower(m.name);
    std::optional<TextureKind> t = textureByKeyword(tex);
    if (!t) t = textureByKeyword(name);
    const bool metal = metallic(tex) || (!t && metallic(name));
    if (metal) {
        a.finish = Finish::BrushedMetal;
        a.texture = TextureKind::None;
    } else if (t) {
        a.texture = *t;
        a.finish = *t == TextureKind::Wood ? Finish::Wood : Finish::Melamine;
        if (*t == TextureKind::Concrete || *t == TextureKind::Brick) a.finish = Finish::Matte;
    } else if (m.kind == domain::MaterialKind::SolidWood || m.kind == domain::MaterialKind::Plywood || m.hasGrain) {
        a.texture = TextureKind::Wood;
        a.finish = Finish::Wood;
    } else if (m.kind == domain::MaterialKind::Mdf || m.kind == domain::MaterialKind::Hdf) {
        a.finish = Finish::Lacquer;
    } else {
        a.finish = Finish::Melamine;
    }
    if (!metal) {
        const auto either = [&](std::initializer_list<const char*> w) { return containsAny(tex, w) || containsAny(name, w); };
        if (either({"gloss", "lacquer", "глян", "лакован"})) a.finish = Finish::Lacquer;
        else if (either({"matt", "матов"})) a.finish = Finish::Matte;
    }
    a.roughness = defaultRoughness(a.finish, a.texture);
    return a;
}

Appearance edgeBandAppearance(const domain::EdgeBand& band, const Appearance& board, const domain::Color& boardColor) {
    Appearance a;
    a.finish = Finish::Melamine;
    a.albedo = colorOf(band.color);
    a.roughness = 0.45f;
    a.texture = band.color == boardColor ? board.texture : TextureKind::None;
    if (a.texture == TextureKind::Brick || a.texture == TextureKind::Tiles) a.texture = TextureKind::None;
    if (band.color == boardColor) a.image = board.image;
    if (board.finish == Finish::Lacquer && band.color == boardColor) {
        a.finish = Finish::Lacquer;
        a.roughness = board.roughness;
    }
    return a;
}

Appearance rawEdgeAppearance(const domain::Material* m) {
    // Particleboard / MDF core: 0.7 chipboard brown + 0.3 decor colour (as the viewport's
    // Realistic mode), darker for MDF.
    const V3 core = linearFromSrgb8(176, 146, 108);
    V3 c = m ? lerp(core, colorOf(m->color), 0.3f) : core;
    if (m && (m->kind == domain::MaterialKind::Mdf || m->kind == domain::MaterialKind::Hdf))
        c = linearFromSrgb8(150, 120, 90);
    return {Finish::Matte, c * 0.8f, 1.0f, TextureKind::None};
}

Appearance applyOverride(Appearance a, const AppearanceOverride& o) {
    if (o.finish) {
        a.finish = *o.finish;
        a.roughness = defaultRoughness(a.finish, a.texture);
    }
    if (o.texture) {
        a.texture = *o.texture;
        a.image = nullptr;
    }
    if (o.color) {
        a.albedo = colorOf(*o.color);
        if (a.finish == Finish::Glass) a.albedo = lerp(V3{1, 1, 1}, a.albedo, 0.25f);
    }
    if (o.roughness) a.roughness = static_cast<float>(std::clamp(*o.roughness, 0.0, 1.0));
    return a;
}

const char* toKey(TextureKind t) noexcept {
    for (const auto& [k, s] : kTextureKeys)
        if (k == t) return s;
    return "none";
}

const char* toKey(Finish f) noexcept {
    for (const auto& [k, s] : kFinishKeys)
        if (k == f) return s;
    return "melamine";
}

std::optional<TextureKind> textureFromKey(std::string_view key) noexcept {
    for (const auto& [k, s] : kTextureKeys)
        if (key == s) return k;
    return std::nullopt;
}

std::optional<Finish> finishFromKey(std::string_view key) noexcept {
    for (const auto& [k, s] : kFinishKeys)
        if (key == s) return k;
    return std::nullopt;
}

} // namespace fos::render
