// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/render/scene.hpp"

#include <vector>

/// Lights of the renderer: analytic sky + sun (soft shadows from the sun's angular size) and
/// rectangular area lights. Radiometric units are relative (the tone mapper's exposure scales them).
namespace fos::render {

enum class LightPreset {
    Day,     ///< Sun + blue sky; in a room with a ceiling also a soft ceiling panel (fill light).
    Evening, ///< Low warm sun, dark blue sky, warm ceiling panel + LED strips under wall cabinets.
    Studio,  ///< Neutral grey environment, two large soft boxes; no sun.
};

/// One-sided rectangle emitting `radiance` towards normalize(cross(edgeU, edgeV)).
struct AreaLight {
    V3 corner, edgeU, edgeV;
    V3 radiance;
};

/// Sky radiance as a function of direction: a horizon -> zenith gradient, a brighter band
/// around the sun (Mie-like glow) and a ground colour below the horizon.
struct Sky {
    V3 zenith{0.25f, 0.45f, 0.95f};
    V3 horizon{0.85f, 0.90f, 1.0f};
    V3 ground{0.30f, 0.28f, 0.25f};
    float glow = 1.5f; ///< Strength of the glow around the sun.
};

struct Lighting {
    V3 sunDirection{0.4f, -0.6f, 0.7f}; ///< Unit, towards the sun.
    V3 sunIrradiance{0, 0, 0};          ///< On a surface facing the sun; zero = no sun.
    float sunAngularRadius = 0.0087f;   ///< Radians (0.5 degrees: visibly soft shadow edges).
    Sky sky;
    float skyScale = 1.0f;
    std::vector<AreaLight> areas;
    float exposureBiasEv = 0.0f; ///< Suggested exposure for the preset (added to the user's EV).

    /// Sky radiance seen in unit direction `d` (no sun disc).
    V3 skyRadiance(V3 d) const noexcept;
};

/// Lighting for a preset and scene. Area lights: with a room ceiling, one ceiling panel of
/// 40 % x 40 % of the room centred 10 mm under the ceiling (Day: fill strength, Evening: warm,
/// main light); Evening adds Scene::stripLights (warm LED strips); Studio places two soft boxes
/// above-front-left and above-front-right of the furniture. The sun is placed in front-left
/// (azimuth from the camera-independent -Y front of the project), Day elevation 45 degrees,
/// Evening 12 degrees.
Lighting makeLighting(LightPreset preset, const Scene& scene);

} // namespace fos::render
