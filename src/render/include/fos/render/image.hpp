// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/render/vec.hpp"

#include <cstdint>
#include <vector>

/// Images of the renderer and the display transform (exposure, ACES filmic tone mapping, sRGB).
namespace fos::render {

/// Linear float RGB image, row-major, top row first.
struct FloatImage {
    int width = 0, height = 0;
    std::vector<V3> pixels;
    const V3& at(int x, int y) const noexcept { return pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)]; }
};

/// 8-bit RGBA image (sRGB encoded, alpha 255), row-major, top row first, 4 bytes per pixel.
struct Image8 {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba;
};

/// Auxiliary first-hit buffers used by the denoiser (averaged over samples).
struct GuideBuffers {
    FloatImage albedo; ///< Linear base colour of the first surface seen (sky: 1).
    FloatImage normal; ///< First-hit normal (unit-ish, averaged).
    std::vector<float> depth; ///< First-hit distance in mm (sky: large).
};

struct ToneSettings {
    float exposureEv = 0.0f; ///< Scale 2^EV applied before the tone curve.
    bool denoise = true;     ///< Apply the edge-aware filter (denoise()) first.
};

/// ACES filmic curve (K. Narkowicz's fit): x (a + b) / (x (c x + d) + e) with
/// a = 2.51, b = 0.03, c = 2.43, d = 0.59, e = 0.14, clamped to [0, 1]. Applied per channel
/// to the exposed linear value.
float acesFilm(float x) noexcept;

/// Edge-aware à-trous wavelet filter (Dammertz et al. 2010) of the illumination: the radiance
/// is divided by the albedo, filtered in 4 passes (step 1, 2, 4, 8 pixels; B3 spline kernel)
/// with edge-stopping weights on normal, depth and luminance, and multiplied back, so texture
/// detail stays sharp. A HEURISTIC denoiser; it blurs fine shadow detail at low sample counts.
/// `strength` in [0, 1] scales the luminance tolerance (fewer samples -> stronger).
FloatImage denoise(const FloatImage& radiance, const GuideBuffers& guides, float strength);

/// Display transform: radiance * 2^EV -> ACES -> sRGB 8 bit.
Image8 toneMap(const FloatImage& radiance, const ToneSettings& settings, const GuideBuffers* guides = nullptr,
               float denoiseStrength = 0.5f);

} // namespace fos::render
