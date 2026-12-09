// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/render/lighting.hpp"

#include <cmath>

namespace fos::render {
namespace {

V3 sunDirection(float azimuthDeg, float elevationDeg) {
    // Azimuth measured from the project front (-Y) towards -X (front-left), degrees.
    const float a = azimuthDeg * kPi / 180.0f, e = elevationDeg * kPi / 180.0f;
    return normalize(V3{-std::sin(a) * std::cos(e), -std::cos(a) * std::cos(e), std::sin(e)});
}

/// Radiance of a down-facing panel of area `area` (mm²) that gives about `irradiance` at
/// `distance` mm straight below it (small-source approximation E = L A / d²).
V3 panelRadiance(V3 colour, float irradiance, float area, float distance) {
    const float l = irradiance * distance * distance / std::max(area, 1.0f);
    return colour * std::clamp(l, 0.0f, 200.0f);
}

/// Rectangle centred at `c`, size sx x sy, facing down.
AreaLight downPanel(V3 c, float sx, float sy, V3 radiance) {
    // cross(edgeU, edgeV) must point down: edgeU along y, edgeV along x.
    return {c - V3{sx / 2, sy / 2, 0}, V3{0, sy, 0}, V3{sx, 0, 0}, radiance};
}

void addCeilingPanel(Lighting& l, const Scene& scene, V3 colour, float irradiance) {
    const geometry::Aabb& r = *scene.roomInterior;
    const auto c = toV3(r.center());
    const float sx = std::clamp(static_cast<float>(r.size().x) * 0.4f, 300.0f, 1600.0f);
    const float sy = std::clamp(static_cast<float>(r.size().y) * 0.4f, 300.0f, 1600.0f);
    const float z = static_cast<float>(r.max.z) - 10.0f;
    const float targetZ = scene.hasFurniture ? scene.furnitureMax.z : 900.0f;
    const float h = std::max(400.0f, z - targetZ);
    l.areas.push_back(downPanel({c.x, c.y, z}, sx, sy, panelRadiance(colour, irradiance, sx * sy, h)));
}

} // namespace

V3 Lighting::skyRadiance(V3 d) const noexcept {
    V3 c;
    if (d.z >= 0) {
        const float t = std::pow(std::min(d.z, 1.0f), 0.45f);
        c = lerp(sky.horizon, sky.zenith, t);
        const float s = std::max(dot(d, sunDirection), 0.0f);
        const float sunLum = maxComponent(sunIrradiance);
        if (sunLum > 0) c += (sunIrradiance / sunLum) * (sky.glow * std::pow(s, 12.0f) * (1.0f - 0.5f * t));
    } else {
        c = lerp(sky.horizon * 0.5f, sky.ground, std::min(1.0f, -d.z * 4.0f));
    }
    return c * skyScale;
}

Lighting makeLighting(LightPreset preset, const Scene& scene) {
    Lighting l;
    const bool indoor = scene.roomInterior.has_value() && scene.hasCeiling;
    switch (preset) {
    case LightPreset::Day:
        l.sunDirection = sunDirection(35.0f, 45.0f);
        l.sunIrradiance = V3{1.0f, 0.96f, 0.9f} * 3.2f;
        l.sky = Sky{{0.18f, 0.32f, 0.75f}, {0.75f, 0.82f, 0.95f}, {0.32f, 0.30f, 0.27f}, 1.2f};
        if (indoor) addCeilingPanel(l, scene, {1.0f, 0.97f, 0.92f}, 1.2f);
        l.exposureBiasEv = indoor ? 0.6f : 0.0f;
        break;
    case LightPreset::Evening:
        l.sunDirection = sunDirection(60.0f, 12.0f);
        l.sunIrradiance = V3{1.0f, 0.55f, 0.25f} * 2.2f;
        l.sky = Sky{{0.03f, 0.05f, 0.13f}, {0.40f, 0.26f, 0.16f}, {0.08f, 0.07f, 0.06f}, 2.0f};
        if (indoor) addCeilingPanel(l, scene, {1.0f, 0.78f, 0.52f}, 1.6f);
        for (const StripLight& s : scene.stripLights) l.areas.push_back({s.corner, s.edgeU, s.edgeV, V3{1.0f, 0.8f, 0.55f} * 45.0f});
        l.exposureBiasEv = 0.8f;
        break;
    case LightPreset::Studio: {
        l.sunIrradiance = {0, 0, 0};
        l.sky = Sky{{0.55f, 0.55f, 0.56f}, {0.62f, 0.62f, 0.62f}, {0.30f, 0.30f, 0.30f}, 0.0f};
        const V3 lo = scene.hasFurniture ? scene.furnitureMin : V3{-500, -500, 0};
        const V3 hi = scene.hasFurniture ? scene.furnitureMax : V3{500, 500, 1000};
        const V3 c = (lo + hi) * 0.5f;
        const float w = std::max(hi.x - lo.x, 600.0f);
        const float z = hi.z + 1500.0f;
        const float s = std::clamp(w * 0.5f, 1000.0f, 2000.0f);
        const V3 rad = panelRadiance({1, 1, 1}, 2.2f, s * s, 1600.0f);
        // Two soft boxes above the front corners, tilted towards the furniture (not just down).
        for (const float side : {-1.0f, 1.0f}) {
            const V3 centre{c.x + side * w * 0.45f, lo.y - 1500.0f, z};
            const V3 toTarget = normalize(c - centre);
            const V3 eu = normalize(cross(toTarget, V3{0, 0, 1})) * s; // horizontal
            V3 ev = normalize(cross(eu, toTarget)) * s;
            AreaLight a{centre - eu * 0.5f - ev * 0.5f, eu, ev, rad};
            if (dot(cross(a.edgeU, a.edgeV), toTarget) < 0) std::swap(a.edgeU, a.edgeV);
            a.corner = centre - a.edgeU * 0.5f - a.edgeV * 0.5f;
            l.areas.push_back(a);
        }
        l.exposureBiasEv = 0.0f;
        break;
    }
    }
    return l;
}

} // namespace fos::render
