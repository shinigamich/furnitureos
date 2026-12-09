// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/geometry/vec.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

/// Single-precision vector math of the path tracer. Positions are in the project frame (mm,
/// right-handed, Z up), like every other module; float precision (~1e-4 mm at 2 m) is far below
/// what a picture can show. Colours are LINEAR RGB (not sRGB) unless stated otherwise.
namespace fos::render {

struct V3 {
    float x = 0, y = 0, z = 0;
    constexpr V3 operator+(V3 o) const noexcept { return {x + o.x, y + o.y, z + o.z}; }
    constexpr V3 operator-(V3 o) const noexcept { return {x - o.x, y - o.y, z - o.z}; }
    constexpr V3 operator*(V3 o) const noexcept { return {x * o.x, y * o.y, z * o.z}; }
    constexpr V3 operator*(float s) const noexcept { return {x * s, y * s, z * s}; }
    constexpr V3 operator/(float s) const noexcept { return {x / s, y / s, z / s}; }
    constexpr V3 operator-() const noexcept { return {-x, -y, -z}; }
    constexpr V3& operator+=(V3 o) noexcept { x += o.x; y += o.y; z += o.z; return *this; }
    constexpr V3& operator*=(V3 o) noexcept { x *= o.x; y *= o.y; z *= o.z; return *this; }
    constexpr V3& operator*=(float s) noexcept { x *= s; y *= s; z *= s; return *this; }
    constexpr float operator[](int i) const noexcept { return i == 0 ? x : (i == 1 ? y : z); }
    constexpr bool operator==(const V3&) const noexcept = default;
};

constexpr float dot(V3 a, V3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr V3 cross(V3 a, V3 b) noexcept { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(V3 a) noexcept { return std::sqrt(dot(a, a)); }
inline V3 normalize(V3 a) noexcept {
    const float l = length(a);
    return l > 0 ? a * (1.0f / l) : a;
}
inline V3 vmin(V3 a, V3 b) noexcept { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
inline V3 vmax(V3 a, V3 b) noexcept { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }
constexpr V3 lerp(V3 a, V3 b, float t) noexcept { return a * (1 - t) + b * t; }
/// Relative luminance (Rec. 709) of a linear colour.
constexpr float luminance(V3 c) noexcept { return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z; }
constexpr float maxComponent(V3 c) noexcept { return std::max(c.x, std::max(c.y, c.z)); }

inline V3 toV3(geometry::Vec3 v) noexcept {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

/// sRGB transfer function (IEC 61966-2-1): 8-bit display value -> linear [0, 1] and back.
float srgbToLinear(float encoded) noexcept;
float linearToSrgb(float linear) noexcept;
/// Linear colour of an 8-bit sRGB triple.
V3 linearFromSrgb8(std::uint8_t r, std::uint8_t g, std::uint8_t b) noexcept;

/// Orthonormal basis with `n` as the third axis (Duff et al. 2017, branchless).
struct Onb {
    V3 t, b, n;
    explicit Onb(V3 normal) noexcept;
    /// Builds a basis whose first axis follows `tangent` projected into the plane of `normal`
    /// (falls back to an arbitrary tangent when `tangent` is parallel to `normal`).
    Onb(V3 normal, V3 tangent) noexcept;
    V3 toWorld(V3 local) const noexcept { return t * local.x + b * local.y + n * local.z; }
    V3 toLocal(V3 w) const noexcept { return {dot(w, t), dot(w, b), dot(w, n)}; }
};

/// Small fast PRNG (PCG32, O'Neill 2014). Deterministic for a given seed and stream.
class Rng {
public:
    Rng(std::uint64_t seed, std::uint64_t stream) noexcept;
    std::uint32_t nextU32() noexcept;
    /// Uniform in [0, 1).
    float next() noexcept { return static_cast<float>(nextU32() >> 8) * (1.0f / 16777216.0f); }

private:
    std::uint64_t state_ = 0, inc_ = 1;
};

inline constexpr float kPi = 3.14159265358979323846f;

} // namespace fos::render
