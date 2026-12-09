// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/render/vec.hpp"

namespace fos::render {

float srgbToLinear(float c) noexcept {
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

float linearToSrgb(float c) noexcept {
    c = std::clamp(c, 0.0f, 1.0f);
    return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
}

V3 linearFromSrgb8(std::uint8_t r, std::uint8_t g, std::uint8_t b) noexcept {
    return {srgbToLinear(static_cast<float>(r) / 255.0f), srgbToLinear(static_cast<float>(g) / 255.0f),
            srgbToLinear(static_cast<float>(b) / 255.0f)};
}

Onb::Onb(V3 normal) noexcept : n(normal) {
    const float sign = std::copysign(1.0f, n.z);
    const float a = -1.0f / (sign + n.z);
    const float bb = n.x * n.y * a;
    t = {1.0f + sign * n.x * n.x * a, sign * bb, -sign * n.x};
    b = {bb, sign + n.y * n.y * a, -n.y};
}

Onb::Onb(V3 normal, V3 tangent) noexcept : n(normal) {
    const V3 tp = tangent - normal * dot(tangent, normal);
    const float l = length(tp);
    if (l < 1e-6f) {
        *this = Onb(normal);
        return;
    }
    t = tp * (1.0f / l);
    b = cross(n, t);
}

Rng::Rng(std::uint64_t seed, std::uint64_t stream) noexcept {
    inc_ = (stream << 1u) | 1u;
    state_ = 0;
    nextU32();
    state_ += seed;
    nextU32();
}

std::uint32_t Rng::nextU32() noexcept {
    const std::uint64_t old = state_;
    state_ = old * 6364136223846793005ULL + inc_;
    const auto xorshifted = static_cast<std::uint32_t>(((old >> 18u) ^ old) >> 27u);
    const auto rot = static_cast<std::uint32_t>(old >> 59u);
    return (xorshifted >> rot) | (xorshifted << ((32u - rot) & 31u));
}

} // namespace fos::render
