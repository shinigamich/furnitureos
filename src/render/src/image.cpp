// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/render/image.hpp"

#include <cmath>
#include <functional>
#include <thread>

namespace fos::render {
namespace {

/// Runs fn(y0, y1) over row bands on up to hardware_concurrency() threads.
void parallelRows(int height, const std::function<void(int, int)>& fn) {
    const int threads = std::clamp(static_cast<int>(std::thread::hardware_concurrency()), 1, 32);
    const int band = (height + threads - 1) / threads;
    std::vector<std::thread> pool;
    for (int t = 1; t < threads; ++t) {
        const int y0 = t * band, y1 = std::min(height, y0 + band);
        if (y0 < y1) pool.emplace_back(fn, y0, y1);
    }
    fn(0, std::min(height, band));
    for (auto& th : pool) th.join();
}

std::uint8_t to8(float v) { return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); }

} // namespace

float acesFilm(float x) noexcept {
    x = std::max(x, 0.0f);
    constexpr float a = 2.51f, b = 0.03f, c = 2.43f, d = 0.59f, e = 0.14f;
    return std::clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0f, 1.0f);
}

FloatImage denoise(const FloatImage& radiance, const GuideBuffers& g, float strength) {
    const int w = radiance.width, h = radiance.height;
    const auto n = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    if (n == 0 || g.albedo.pixels.size() != n || g.normal.pixels.size() != n || g.depth.size() != n) return radiance;
    const auto albedoOf = [&](std::size_t i) { return vmax(g.albedo.pixels[i], V3{0.03f, 0.03f, 0.03f}); };
    std::vector<V3> cur(n), next(n);
    for (std::size_t i = 0; i < n; ++i) {
        const V3 a = albedoOf(i);
        cur[i] = radiance.pixels[i] * V3{1.0f / a.x, 1.0f / a.y, 1.0f / a.z};
    }
    constexpr float kernel[5] = {1.0f / 16, 1.0f / 4, 3.0f / 8, 1.0f / 4, 1.0f / 16};
    const float sigmaL = 0.15f + 0.85f * std::clamp(strength, 0.0f, 1.0f);
    std::vector<float> logLum(n);
    for (int it = 0; it < 4; ++it) {
        const int step = 1 << it;
        const float invSl = 1.0f / (sigmaL / static_cast<float>(1 << (it / 2)));
        for (std::size_t i = 0; i < n; ++i) logLum[i] = std::log1p(std::max(0.0f, luminance(cur[i])));
        parallelRows(h, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y)
                for (int x = 0; x < w; ++x) {
                    const auto i = static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x);
                    const V3 np = g.normal.pixels[i], ap = g.albedo.pixels[i];
                    const float lp = logLum[i], dp = g.depth[i];
                    const float invD = 1.0f / (0.02f * dp + 1.0f);
                    V3 sum{0, 0, 0};
                    float wsum = 0;
                    for (int ky = -2; ky <= 2; ++ky) {
                        const int yy = y + ky * step;
                        if (yy < 0 || yy >= h) continue;
                        for (int kx = -2; kx <= 2; ++kx) {
                            const int xx = x + kx * step;
                            if (xx < 0 || xx >= w) continue;
                            const auto j = static_cast<std::size_t>(yy) * static_cast<std::size_t>(w) + static_cast<std::size_t>(xx);
                            float nd = std::max(0.0f, dot(np, g.normal.pixels[j]));
                            nd *= nd; nd *= nd; nd *= nd; nd *= nd; nd *= nd; // ^32
                            if (nd < 1e-4f) continue;
                            const V3 da = g.albedo.pixels[j] - ap;
                            // One exp for the luminance, depth and albedo stopping terms.
                            const float e = std::abs(logLum[j] - lp) * invSl + std::abs(g.depth[j] - dp) * invD +
                                            (std::abs(da.x) + std::abs(da.y) + std::abs(da.z)) * 2.5f;
                            if (e > 12.0f) continue;
                            const float wgt = kernel[ky + 2] * kernel[kx + 2] * nd * std::exp(-e);
                            sum += cur[j] * wgt;
                            wsum += wgt;
                        }
                    }
                    next[i] = wsum > 0 ? sum * (1.0f / wsum) : cur[i];
                }
        });
        std::swap(cur, next);
    }
    FloatImage out{w, h, std::vector<V3>(n)};
    for (std::size_t i = 0; i < n; ++i) out.pixels[i] = cur[i] * albedoOf(i);
    return out;
}

Image8 toneMap(const FloatImage& radiance, const ToneSettings& s, const GuideBuffers* guides, float strength) {
    const FloatImage& src = (s.denoise && guides != nullptr) ? denoise(radiance, *guides, strength) : radiance;
    // `src` may bind to a temporary: lifetime extended by the const reference.
    Image8 out;
    out.width = radiance.width;
    out.height = radiance.height;
    out.rgba.resize(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height) * 4u);
    const float scale = std::exp2(s.exposureEv);
    for (std::size_t i = 0; i < src.pixels.size(); ++i) {
        const V3 c = src.pixels[i] * scale;
        out.rgba[4 * i] = to8(linearToSrgb(acesFilm(c.x)));
        out.rgba[4 * i + 1] = to8(linearToSrgb(acesFilm(c.y)));
        out.rgba[4 * i + 2] = to8(linearToSrgb(acesFilm(c.z)));
        out.rgba[4 * i + 3] = 255;
    }
    return out;
}

} // namespace fos::render
