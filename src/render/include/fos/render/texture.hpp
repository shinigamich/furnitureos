// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/render/appearance.hpp"

/// Built-in procedural textures of the renderer (no image assets). Pure functions of the surface
/// coordinates, so every thread and every run sees the same pattern.
namespace fos::render {

struct TextureSample {
    V3 color;               ///< Linear colour (the base colour modulated by the pattern).
    float roughness = 0.0f; ///< Roughness to use at this point (the base roughness, or e.g. matte grout).
};

/// Evaluates `kind` at surface coordinates (u, v) in mm (`u` along the grain for Wood; for
/// Brick and Tiles u runs horizontally / along x). `base` = the appearance colour,
/// `roughness` = its roughness, `seed` decorrelates neighbouring parts (any value; the same seed
/// gives the same pattern). TextureKind::None returns the inputs unchanged.
TextureSample evalTexture(TextureKind kind, V3 base, float roughness, float u, float v, float seed) noexcept;

/// 2D value noise in [0, 1] with smooth interpolation (lattice spacing 1). Exposed for tests.
float valueNoise(float x, float y) noexcept;

} // namespace fos::render
