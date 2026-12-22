// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Render workspace view-model (widget-free): the per-material appearance overrides stored in the
/// project, the room solids of the project converted to renderer solids, and the translated
/// texts of the renderer's choices. The path tracer itself is `fos::render` (Qt-free).
#include "fos/project/commands.hpp"
#include "fos/render/renderer.hpp"
#include "fos/render/scene.hpp"
#include "fos/render/surface_image.hpp"

#include <QCoreApplication>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace fos::app {

/// Payload key of the overrides in Project::extra. Written only when at least one material has an
/// override, so projects without overrides stay byte-identical. JSON:
///   "renderMaterials": { "<material id>": { "color": "#RRGGBB", "roughness": 0.3,
///                                            "texture": "wood", "finish": "lacquer" }, ... }
/// Every field is optional (only the set fields are written).
inline constexpr const char* kRenderMaterialsKey = "renderMaterials";

using RenderOverrides = std::map<std::string, render::AppearanceOverride>;

/// Overrides stored in the project (empty when the key is missing). Malformed entries fail with
/// InvalidArgument naming the material id and the field.
core::Result<RenderOverrides> renderOverrides(const project::Project& project);
/// JSON of the overrides (empty overrides are skipped).
formats::Json renderOverridesToJson(const RenderOverrides& overrides);
/// Parses the JSON written by renderOverridesToJson().
core::Result<RenderOverrides> renderOverridesFromJson(const formats::Json& json);

/// One undoable command replacing the override of `materialId` (nullopt or an empty override =
/// remove it; the payload key is removed with the last override). Label "Change render appearance
/// of {0}" with the material name. Fails with NotFound for a material that is not in the library.
project::Command setRenderOverrideCommand(const std::string& materialId,
                                          std::optional<render::AppearanceOverride> appearance);

/// Room of the project as renderer solids: floor, walls (with openings cut out), ceiling and
/// skirting from project::roomSolids(); window openings become a 6 mm glass pane in the middle of
/// the wall, door openings stay open. Finishes follow the room colours and names through the
/// same keyword heuristic as materials ("Oak parquet" -> wood, "brick" -> brick); floors without a
/// keyword get tiles, walls and ceiling matte paint. Empty without a (valid) room.
std::vector<render::ExtraSolid> renderRoomSolids(const project::Project& project);
/// Interior of the room (plan bounds of the interior ring, floor to ceiling height or
/// project::kDefaultRoomHeight); nullopt without a valid room.
std::optional<geometry::Aabb> renderRoomInterior(const project::Project& project);

// --- pictures of materials ------------------------------------------------------------
// Stored on the material itself: Material::texture holds the file (relative to the project
// file's folder, or absolute), Material::custom the settings below.

inline constexpr const char* kTextureWidthKey = "texture.widthMm";   ///< Real width of the picture, mm.
inline constexpr const char* kTextureHeightKey = "texture.heightMm"; ///< Optional; else from the aspect ratio.
inline constexpr const char* kTextureMirroredKey = "texture.mirrored"; ///< "true": mirrored repeat.
inline constexpr const char* kTextureRotatedKey = "texture.rotated";   ///< "true": turned by 90 degrees.

inline constexpr int kMaxTextureSide = 4096;                       ///< Larger pictures are scaled down.
inline constexpr double kMaxTextureMegapixels = 64.0;              ///< Larger pictures are refused.
inline constexpr std::int64_t kMaxTextureFileBytes = 100'000'000;  ///< Larger files are refused.
inline constexpr double kMinTextureMm = 1.0, kMaxTextureMm = 100'000.0;

struct MaterialTexture {
    std::string file;       ///< As stored in Material::texture (UTF-8).
    double widthMm = 0;     ///< 0 = default: the shorter side of the picture is the sheet width.
    bool mirrored = false;
    bool rotated = false;
    bool operator==(const MaterialTexture&) const = default;
};

/// True when the value ends in .jpg, .jpeg, .png, .bmp, .tif, .tiff or .webp (any case). Other
/// texture references (library keys, "marble") only guide the built-in textures.
bool isImageFileName(const std::string& value);
/// The picture of a material; nullopt when Material::texture is not an image file name.
std::optional<MaterialTexture> materialTexture(const domain::Material& material);
/// Value to store for `file`: relative with '/' when it lies inside `projectFolder`, else as is.
std::string storedTexturePath(const std::filesystem::path& file, const std::filesystem::path& projectFolder);

/// Reads a picture from disk (scaled down to kMaxTextureSide). Network addresses, missing,
/// unreadable and oversized files are refused with a message naming the file.
core::Result<std::shared_ptr<const render::ImageTexture>> loadTextureImage(const std::filesystem::path& file);

/// Loaded pictures, one copy per file; a file that changed on disk is read again.
class TextureCache {
public:
    core::Result<std::shared_ptr<const render::ImageTexture>> get(const std::filesystem::path& file);
    /// Drops the pictures not asked for since the previous prune().
    void prune();
    std::size_t size() const noexcept { return entries_.size(); }

private:
    struct Entry {
        std::shared_ptr<const render::ImageTexture> texture;
        std::filesystem::file_time_type time{};
        std::uintmax_t bytes = 0;
        bool used = false;
    };
    std::map<std::filesystem::path, Entry> entries_;
};

/// One undoable command storing (nullopt: removing) the picture of a material. Refused for an
/// unknown material, a name that is not an image file or a width outside
/// [kMinTextureMm, kMaxTextureMm] (0 = default).
core::Result<project::Command> setMaterialTextureCommand(const project::Project& project, const std::string& materialId,
                                                         const std::optional<MaterialTexture>& texture);

/// The pictures of all materials, ready for the renderer. A material whose picture cannot be
/// used keeps its normal appearance and adds a sentence to `problems`. `projectFolder` is empty
/// for a project that was never saved (relative file names cannot be found then).
std::map<std::string, std::shared_ptr<const render::SurfaceImage>>
renderMaterialImages(const project::Project& project, const std::filesystem::path& projectFolder, TextureCache& cache,
                     QStringList* problems = nullptr);

/// Everything buildScene() needs from the project: overrides (malformed ones ignored), room solids
/// and interior. Pictures of materials are added with renderMaterialImages().
render::SceneOptions renderSceneOptions(const project::Project& project);

/// Translated captions of the renderer's choices.
class RenderText {
    Q_DECLARE_TR_FUNCTIONS(fos::app::RenderText)
public:
    static QString preset(render::LightPreset p);
    static QString texture(render::TextureKind t);
    static QString finish(render::Finish f);
    /// Why a material's picture is not used.
    static QString textureProblem(const QString& material, const QString& reason);
    /// "1280 × 720 (HD)" etc.
    static QString resolution(render::ResolutionPreset r);
};

} // namespace fos::app
