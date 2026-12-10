// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/render/texture.hpp"

#include <cmath>
#include <cstdint>

namespace fos::render {
namespace {

std::uint32_t hash2(std::uint32_t x, std::uint32_t y) noexcept {
    auto h = (x * 0x8da6b343u) ^ (y * 0xd8163841u);
    h ^= h >> 13u;
    h *= 0x5bd1e995u;
    h ^= h >> 15u;
    return h;
}

float hash01(std::uint32_t x, std::uint32_t y) noexcept { return static_cast<float>(hash2(x, y) & 0xffffffu) / 16777215.0f; }

/// Lattice cell index of a floored coordinate (two's complement wrap for negatives).
std::uint32_t cell(float floored) noexcept {
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(floored));
}

float smooth(float t) noexcept { return t * t * (3.0f - 2.0f * t); }

/// Fractal sum of 4 octaves, normalised to [0, 1].
float fbm(float x, float y) noexcept {
    float sum = 0, amp = 0.5f, norm = 0;
    for (int i = 0; i < 4; ++i) {
        sum += amp * valueNoise(x, y);
        norm += amp;
        x = x * 2.03f + 17.1f;
        y = y * 2.03f + 3.7f;
        amp *= 0.5f;
    }
    return sum / norm;
}

float fract(float x) noexcept { return x - std::floor(x); }

float smoothstep(float a, float b, float x) noexcept {
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return smooth(t);
}

TextureSample wood(V3 base, float rough, float u, float v, float seed) noexcept {
    // Boards / veneer leaves 180 mm wide across the grain, each with its own tone and ring offset.
    const float leaf = std::floor(v / 180.0f);
    const float lh = hash01(cell(leaf), cell(std::floor(seed * 1000.0f)));
    const float s = seed * 37.0f + lh * 91.0f;
    // Flat-sawn grain: growth rings across v, wandering slowly along u.
    const float w = v + 22.0f * fbm(u * 0.0012f + s, v * 0.008f) + 5.0f * fbm(u * 0.01f, v * 0.06f + s);
    const float ring = fract(w / (6.0f + 5.0f * lh));
    const float late = smoothstep(0.5f, 0.92f, ring) * (1.0f - smoothstep(0.92f, 1.0f, ring));
    const float pores = valueNoise(u * 0.09f + s, v * 3.0f); // fine streaks along the grain
    const float drift = fbm(u * 0.0006f + s, v * 0.004f);
    const float k = (0.80f + 0.25f * drift) * (0.88f + 0.2f * lh) * (1.0f - 0.32f * late) * (0.92f + 0.12f * pores);
    // Late wood is a little redder / darker.
    const V3 c = base * k * lerp(V3{1, 1, 1}, V3{0.92f, 0.85f, 0.8f}, late);
    return {c, rough * (0.9f + 0.2f * late)};
}

TextureSample stone(V3 base, float rough, float u, float v, float seed) noexcept {
    const float s = seed * 13.0f;
    const float cloud = fbm(u * 0.01f + s, v * 0.01f);
    const float grain = valueNoise(u * 0.9f + s, v * 0.9f);
    const float speck = valueNoise(u * 0.35f, v * 0.35f + s);
    V3 c = base * (0.82f + 0.3f * cloud) * (0.92f + 0.12f * grain);
    if (speck > 0.78f) c = c * 0.35f;                              // dark grains
    else if (speck < 0.12f) c = lerp(c, V3{0.9f, 0.9f, 0.88f}, 0.6f); // light quartz grains
    return {c, rough};
}

TextureSample marble(V3 base, float rough, float u, float v, float seed) noexcept {
    const float s = seed * 7.0f;
    const float t = (u * 0.8f + v * 0.5f) * 0.006f + 6.0f * fbm(u * 0.002f + s, v * 0.002f);
    const float vein = std::pow(std::abs(std::sin(t * 3.14159f)), 0.18f);     // 0 at a vein
    const float fine = std::pow(std::abs(std::sin((t * 3.1f + 2.0f * fbm(u * 0.01f, v * 0.01f + s)) * 3.14159f)), 0.35f);
    const float cloud = fbm(u * 0.004f, v * 0.004f + s);
    V3 c = base * (0.93f + 0.1f * cloud);
    c = lerp(c * V3{0.42f, 0.42f, 0.45f}, c, std::min(vein, 0.4f + 0.6f * fine));
    return {c, rough};
}

TextureSample concrete(V3 base, float rough, float u, float v, float seed) noexcept {
    const float s = seed * 5.0f;
    const float cloud = fbm(u * 0.004f + s, v * 0.004f);
    const float fine = valueNoise(u * 0.4f, v * 0.4f + s);
    const float pit = valueNoise(u * 0.15f + 3.0f, v * 0.15f + s);
    float k = (0.8f + 0.3f * cloud) * (0.94f + 0.1f * fine);
    if (pit > 0.88f) k *= 0.6f;
    return {base * k, rough};
}

TextureSample brick(V3 base, float rough, float u, float v, float seed) noexcept {
    constexpr float kLen = 250.0f, kHeight = 65.0f, kJoint = 10.0f;
    const float row = std::floor(v / (kHeight + kJoint));
    const float uu = u + ((cell(row) & 1u) != 0 ? (kLen + kJoint) * 0.5f : 0.0f);
    const float col = std::floor(uu / (kLen + kJoint));
    const float bu = uu - col * (kLen + kJoint), bv = v - row * (kHeight + kJoint);
    if (bu > kLen || bv > kHeight) {
        const float n = valueNoise(u * 0.5f, v * 0.5f);
        return {V3{0.42f, 0.40f, 0.37f} * (0.85f + 0.2f * n), 1.0f};
    }
    const std::uint32_t ci = cell(col), ri = cell(row);
    const float h = hash01(ci + cell(std::floor(seed * 100.0f)), ri);
    const float h2 = hash01(ri * 7u + 1u, ci * 3u + 2u);
    const float n = fbm(u * 0.05f, v * 0.05f);
    V3 c = base * (0.75f + 0.4f * h) * (0.88f + 0.2f * n);
    c = lerp(c, c * V3{0.8f, 0.7f, 0.65f}, h2 * 0.5f);
    return {c, rough};
}

TextureSample tiles(V3 base, float rough, float u, float v, float seed) noexcept {
    constexpr float kTile = 600.0f, kGrout = 3.0f;
    const float pitch = kTile + kGrout;
    const float tu = u - std::floor(u / pitch) * pitch, tv = v - std::floor(v / pitch) * pitch;
    if (tu > kTile || tv > kTile) return {V3{0.55f, 0.54f, 0.52f}, 1.0f};
    const std::uint32_t iu = cell(std::floor(u / pitch)), iv = cell(std::floor(v / pitch));
    const float h = hash01(iu + cell(std::floor(seed * 10.0f)), iv);
    const float cloud = fbm(u * 0.006f + h * 10.0f, v * 0.006f);
    const float fine = valueNoise(u * 0.25f, v * 0.25f);
    return {base * (0.9f + 0.1f * h) * (0.9f + 0.16f * cloud) * (0.97f + 0.05f * fine), rough};
}

} // namespace

float valueNoise(float x, float y) noexcept {
    const float fx = std::floor(x), fy = std::floor(y);
    const auto ix = cell(fx), iy = cell(fy);
    const float tx = smooth(x - fx), ty = smooth(y - fy);
    const float a = hash01(ix, iy), b = hash01(ix + 1u, iy), c = hash01(ix, iy + 1u), d = hash01(ix + 1u, iy + 1u);
    return (a + (b - a) * tx) * (1 - ty) + (c + (d - c) * tx) * ty;
}

TextureSample evalTexture(TextureKind kind, V3 base, float roughness, float u, float v, float seed) noexcept {
    switch (kind) {
    case TextureKind::None: return {base, roughness};
    case TextureKind::Wood: return wood(base, roughness, u, v, seed);
    case TextureKind::Stone: return stone(base, roughness, u, v, seed);
    case TextureKind::Marble: return marble(base, roughness, u, v, seed);
    case TextureKind::Concrete: return concrete(base, roughness, u, v, seed);
    case TextureKind::Brick: return brick(base, roughness, u, v, seed);
    case TextureKind::Tiles: return tiles(base, roughness, u, v, seed);
    }
    return {base, roughness};
}

} // namespace fos::render
