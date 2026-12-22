// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/domain/material.hpp"
#include "fos/render/vec.hpp"

#include <memory>
#include <optional>
#include <string>
#include <string_view>

/// How a surface LOOKS in the photorealistic renderer. Presentation data only: it never changes
/// a material's engineering properties.
namespace fos::render {

struct SurfaceImage; // surface_image.hpp

/// Reflection model of a surface.
enum class Finish {
    Matte,        ///< Diffuse only (plaster, raw board, concrete).
    Melamine,     ///< Diffuse base under a thin satin coat (melamine-faced board, ABS edges).
    Lacquer,      ///< Diffuse base under a glossy clear coat (painted / lacquered MDF).
    Wood,         ///< Like Melamine with an oiled, slightly glossier coat; usually with the Wood texture.
    Glass,        ///< Smooth dielectric (IOR 1.52): Fresnel reflection + refraction, tinted transmission.
    BrushedMetal, ///< Conductor with anisotropic roughness along the surface's u direction.
    Metal,        ///< Polished conductor (chrome-like).
};

/// Built-in procedural textures (image textures: SurfaceImage). Coordinates are surface (u, v) in mm.
enum class TextureKind {
    None,     ///< Plain colour.
    Wood,     ///< Wood grain; the grain runs along u (= the part's grain direction).
    Stone,    ///< Speckled granite / quartz composite.
    Marble,   ///< Veined marble.
    Concrete, ///< Fine mottled concrete.
    Brick,    ///< Running-bond brick, 250 x 65 mm bricks with 10 mm joints.
    Tiles,    ///< Square 600 x 600 mm tiles with 3 mm grout lines.
};

/// Resolved appearance of a surface.
struct Appearance {
    Finish finish = Finish::Melamine;
    V3 albedo{0.7f, 0.7f, 0.7f};  ///< Linear base colour (glass: transmission tint per pass).
    float roughness = 0.4f;       ///< 0 = mirror-like coat, 1 = fully rough (GGX alpha = roughness^2).
    TextureKind texture = TextureKind::None;
    /// Picture laid on the surface; when set it replaces the colour and the procedural texture.
    std::shared_ptr<const SurfaceImage> image{};
    bool operator==(const Appearance&) const = default;
};

/// User override of a material's appearance (stored by the application in the project).
/// Unset fields keep the automatic value of appearanceFor().
struct AppearanceOverride {
    std::optional<domain::Color> color;   ///< sRGB colour.
    std::optional<double> roughness;      ///< [0, 1].
    std::optional<TextureKind> texture;
    std::optional<Finish> finish;
    bool empty() const noexcept { return !color && !roughness && !texture && !finish; }
    bool operator==(const AppearanceOverride&) const = default;
};

/// Automatic appearance of a board material (a HEURISTIC, documented in the README):
///  * kind Glass -> Glass, albedo = material colour desaturated towards white (clear glass tint);
///  * texture reference / name keywords (case-insensitive, texture first): "marble" -> Marble,
///    "granite|stone|quartz|terrazzo" -> Stone, "concrete|cement|beton" -> Concrete, "brick" ->
///    Brick, "tile" -> Tiles, "oak|walnut|ash|beech|maple|cherry|pine|wood|veneer|teak|elm" ->
///    Wood, "steel|alu|metal|inox|chrome" -> BrushedMetal; "gloss|lacquer|lacquered" -> Lacquer
///    finish, "matt" -> Matte finish;
///  * otherwise SolidWood / Plywood / a grained material (hasGrain) -> Wood texture, Wood finish;
///    MDF / HDF -> Lacquer (painted fronts); anything else -> Melamine.
/// Roughness: Lacquer 0.12, Wood 0.45, Melamine 0.5, Matte 1, Glass 0, BrushedMetal 0.35,
/// Metal 0.08, Stone/Marble textures 0.25.
Appearance appearanceFor(const domain::Material& material);

/// Appearance of an edge band: band colour; Melamine finish; same texture as the board when the
/// band colour equals the board colour (matching decor, including a picture), else plain.
Appearance edgeBandAppearance(const domain::EdgeBand& band, const Appearance& board, const domain::Color& boardColor);

/// Appearance of a raw (unbanded) board edge: particleboard / MDF core colour, matte.
Appearance rawEdgeAppearance(const domain::Material* material);

/// `base` with the set fields of `o` applied (colour converted from sRGB to linear; roughness
/// clamped to [0, 1]). A chosen procedural texture replaces the picture.
Appearance applyOverride(Appearance base, const AppearanceOverride& o);

/// Stable lower-case keys ("none", "wood", "stone", "marble", "concrete", "brick", "tiles";
/// "matte", "melamine", "lacquer", "wood", "glass", "brushed-metal", "metal") used in files.
const char* toKey(TextureKind t) noexcept;
const char* toKey(Finish f) noexcept;
std::optional<TextureKind> textureFromKey(std::string_view key) noexcept;
std::optional<Finish> finishFromKey(std::string_view key) noexcept;

} // namespace fos::render
