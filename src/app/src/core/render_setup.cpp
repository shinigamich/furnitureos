// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/render_setup.hpp"
#include "fos/app/engine_text.hpp"

#include "fos/project/room_geometry.hpp"

#include <QFileInfo>
#include <QImage>
#include <QImageReader>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace fos::app {
namespace {

[[maybe_unused]] constexpr const char* kLabels[] = {
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change render appearance of {0}"),
};

core::Error invalid(const std::string& msg) { return core::makeError(core::ErrorCode::InvalidArgument, msg); }

/// Qt-translated sentence as an error message.
core::Error refused(const QString& msg) { return invalid(msg.toStdString()); }

std::filesystem::path pathOf(const std::string& utf8) {
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

std::string utf8Of(const std::filesystem::path& p) {
    // Not generic_u8string(): libstdc++ merges double slashes there ("https://", "//server").
    const std::u8string s = p.u8string();
    std::string out(s.begin(), s.end());
    if constexpr (std::filesystem::path::preferred_separator != '/') std::replace(out.begin(), out.end(), '\\', '/');
    return out;
}

/// URLs and UNC names: the renderer reads local files only.
bool isNetworkName(const std::string& s) {
    return s.find("://") != std::string::npos || s.starts_with("//") || s.starts_with("\\\\");
}

/// Custom number written with '.' as the decimal separator; 0 when absent or not a sane size.
double customMm(const domain::Material& m, const char* key) {
    const auto it = m.custom.find(key);
    if (it == m.custom.end()) return 0;
    bool ok = false;
    const double v = QString::fromStdString(it->second).toDouble(&ok);
    return ok && v >= kMinTextureMm && v <= kMaxTextureMm ? v : 0;
}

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

bool isImageFileName(const std::string& value) {
    const QString v = QString::fromStdString(value).toLower();
    for (const char* ext : {".jpg", ".jpeg", ".png", ".bmp", ".tif", ".tiff", ".webp"})
        if (v.endsWith(QLatin1String(ext))) return true;
    return false;
}

std::optional<MaterialTexture> materialTexture(const domain::Material& material) {
    if (!isImageFileName(material.texture)) return std::nullopt;
    const auto flag = [&](const char* key) {
        const auto it = material.custom.find(key);
        return it != material.custom.end() && it->second == "true";
    };
    return MaterialTexture{material.texture, customMm(material, kTextureWidthKey), flag(kTextureMirroredKey),
                           flag(kTextureRotatedKey)};
}

std::string storedTexturePath(const std::filesystem::path& file, const std::filesystem::path& projectFolder) {
    if (!projectFolder.empty() && file.is_absolute()) {
        const std::filesystem::path rel = file.lexically_normal().lexically_relative(projectFolder.lexically_normal());
        if (!rel.empty() && *rel.begin() != "..") return utf8Of(rel);
    }
    return utf8Of(file);
}

core::Result<std::shared_ptr<const render::ImageTexture>> loadTextureImage(const std::filesystem::path& file) {
    const QString name = QString::fromStdString(utf8Of(file));
    if (isNetworkName(utf8Of(file)))
        return refused(RenderText::tr("%1 is a network address; copy the picture next to the project.").arg(name));
    const QFileInfo info(name);
    if (!info.isFile()) return refused(RenderText::tr("The picture file %1 was not found.").arg(name));
    if (info.size() > kMaxTextureFileBytes)
        return refused(RenderText::tr("The picture file %1 is larger than 100 MB.").arg(name));
    QImageReader reader(name);
    reader.setAutoTransform(true); // photos taken with a turned camera
    const QSize size = reader.size();
    if (!reader.canRead() || !size.isValid())
        return refused(RenderText::tr("The file %1 cannot be read as a picture.").arg(name));
    if (static_cast<double>(size.width()) * size.height() > kMaxTextureMegapixels * 1e6)
        return refused(RenderText::tr("The picture %1 has %2 × %3 pixels; at most 64 megapixels are read.")
                           .arg(name)
                           .arg(size.width())
                           .arg(size.height()));
    if (std::max(size.width(), size.height()) > kMaxTextureSide)
        reader.setScaledSize(size.scaled(kMaxTextureSide, kMaxTextureSide, Qt::KeepAspectRatio));
    QImage img = reader.read();
    if (img.isNull()) return refused(RenderText::tr("The file %1 cannot be read as a picture.").arg(name));
    // Transparent areas show white.
    if (img.hasAlphaChannel()) {
        img = img.convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < img.height(); ++y) {
            auto* line = reinterpret_cast<QRgb*>(img.scanLine(y));
            for (int x = 0; x < img.width(); ++x) {
                const int a = qAlpha(line[x]);
                const auto over = [a](int c) { return (c * a + 255 * (255 - a) + 127) / 255; };
                line[x] = qRgb(over(qRed(line[x])), over(qGreen(line[x])), over(qBlue(line[x])));
            }
        }
    }
    img = img.convertToFormat(QImage::Format_RGB888);
    render::RgbImage rgb;
    rgb.width = img.width();
    rgb.height = img.height();
    const auto row = static_cast<std::size_t>(rgb.width) * 3;
    rgb.rgb.resize(row * static_cast<std::size_t>(rgb.height));
    for (int y = 0; y < rgb.height; ++y)
        std::memcpy(rgb.rgb.data() + row * static_cast<std::size_t>(y), img.constScanLine(y), row);
    auto texture = render::ImageTexture::make(std::move(rgb));
    if (!texture) return refused(RenderText::tr("The file %1 cannot be read as a picture.").arg(name));
    return texture;
}

core::Result<std::shared_ptr<const render::ImageTexture>> TextureCache::get(const std::filesystem::path& file) {
    std::error_code ec;
    // A network name must not even be asked for its size.
    const bool local = !isNetworkName(utf8Of(file));
    const auto time = local ? std::filesystem::last_write_time(file, ec) : std::filesystem::file_time_type{};
    const auto bytes = local && !ec ? std::filesystem::file_size(file, ec) : std::uintmax_t{0};
    const auto it = entries_.find(file);
    if (local && !ec && it != entries_.end() && it->second.time == time && it->second.bytes == bytes) {
        it->second.used = true;
        return it->second.texture;
    }
    if (it != entries_.end()) entries_.erase(it);
    auto loaded = loadTextureImage(file);
    if (loaded.ok() && !ec) entries_[file] = {loaded.value(), time, bytes, true};
    return loaded;
}

void TextureCache::prune() {
    std::erase_if(entries_, [](const auto& e) { return !e.second.used; });
    for (auto& [file, entry] : entries_) entry.used = false;
}

core::Result<project::Command> setMaterialTextureCommand(const project::Project& project, const std::string& materialId,
                                                         const std::optional<MaterialTexture>& texture) {
    const auto& mats = project.libraries.materials;
    const auto it = std::find_if(mats.begin(), mats.end(), [&](const auto& m) { return m.id.str() == materialId; });
    if (it == mats.end())
        return core::makeError(core::ErrorCode::NotFound, "Material '" + materialId + "' is not in the project library.");
    domain::Material m = *it;
    for (const char* key : {kTextureWidthKey, kTextureHeightKey, kTextureMirroredKey, kTextureRotatedKey}) m.custom.erase(key);
    if (!texture) {
        if (isImageFileName(m.texture)) m.texture.clear();
    } else {
        if (!isImageFileName(texture->file))
            return invalid("The picture of material '" + m.name + "' must be a .jpg, .png or .bmp file, got '" +
                           texture->file + "'.");
        if (texture->widthMm != 0 && !(texture->widthMm >= kMinTextureMm && texture->widthMm <= kMaxTextureMm))
            return invalid("The picture width of material '" + m.name + "' must be 1 to 100000 mm, got " +
                           QString::number(texture->widthMm).toStdString() + " mm.");
        // A kept height belongs to the same file and width only.
        const auto old = materialTexture(*it);
        if (old && old->file == texture->file && old->widthMm == texture->widthMm)
            if (const auto h = it->custom.find(kTextureHeightKey); h != it->custom.end()) m.custom.insert(*h);
        m.texture = texture->file;
        if (texture->widthMm != 0)
            m.custom[kTextureWidthKey] = QString::number(texture->widthMm, 'g', 10).toStdString();
        if (texture->mirrored) m.custom[kTextureMirroredKey] = "true";
        if (texture->rotated) m.custom[kTextureRotatedKey] = "true";
    }
    return project::commands::upsertMaterial(std::move(m));
}

std::map<std::string, std::shared_ptr<const render::SurfaceImage>>
renderMaterialImages(const project::Project& project, const std::filesystem::path& projectFolder, TextureCache& cache,
                     QStringList* problems) {
    std::map<std::string, std::shared_ptr<const render::SurfaceImage>> out;
    for (const domain::Material& m : project.libraries.materials) {
        const auto t = materialTexture(m);
        if (!t) continue;
        const QString material = QString::fromStdString(m.name.empty() ? m.id.str() : m.name);
        const auto report = [&](const QString& reason) {
            if (problems) problems->push_back(RenderText::textureProblem(material, reason));
        };
        std::filesystem::path file = pathOf(t->file);
        if (!isNetworkName(t->file) && file.is_relative()) {
            if (projectFolder.empty()) {
                report(RenderText::tr("Save the project to find the picture %1 next to it.")
                           .arg(QString::fromStdString(t->file)));
                continue;
            }
            file = projectFolder / file;
        }
        auto loaded = cache.get(file);
        if (!loaded.ok()) {
            report(engineText(loaded.error().message));
            continue;
        }
        auto image = std::make_shared<render::SurfaceImage>();
        image->texture = loaded.value();
        image->mirrored = t->mirrored;
        image->rotated = t->rotated;
        const double aspect = static_cast<double>(image->texture->height()) / image->texture->width();
        double w = t->widthMm;
        if (w == 0) {
            const double sheet = m.sheetWidth >= kMinTextureMm && m.sheetWidth <= kMaxTextureMm ? m.sheetWidth : 2070.0;
            w = aspect >= 1 ? sheet : sheet / aspect; // the shorter side spans the sheet width
        }
        const double h = customMm(m, kTextureHeightKey);
        image->widthMm = static_cast<float>(w);
        image->heightMm = static_cast<float>(h > 0 ? h : w * aspect);
        out[m.id.str()] = std::move(image);
    }
    return out;
}

QString RenderText::textureProblem(const QString& material, const QString& reason) {
    return tr("%1: picture not used. %2").arg(material, reason);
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
