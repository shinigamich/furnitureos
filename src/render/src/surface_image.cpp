// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/render/surface_image.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace fos::render {
namespace {

const std::array<float, 256>& linearTable() noexcept {
    static const std::array<float, 256> table = [] {
        std::array<float, 256> t{};
        for (std::size_t i = 0; i < t.size(); ++i) t[i] = srgbToLinear(static_cast<float>(i) / 255.0f);
        return t;
    }();
    return table;
}

V3 texel(const RgbImage& im, int x, int y) noexcept {
    const std::size_t i = (static_cast<std::size_t>(y) * static_cast<std::size_t>(im.width) + static_cast<std::size_t>(x)) * 3;
    const auto& t = linearTable();
    return {t[im.rgb[i]], t[im.rgb[i + 1]], t[im.rgb[i + 2]]};
}

/// Pixel index of a repeating (or mirrored repeating) axis of `n` pixels.
int wrap(std::int64_t i, int n, bool mirrored) noexcept {
    const std::int64_t period = mirrored ? 2LL * n : n;
    std::int64_t k = i % period;
    if (k < 0) k += period;
    return static_cast<int>(k < n ? k : period - 1 - k);
}

std::uint8_t encode(float linear) noexcept {
    return static_cast<std::uint8_t>(std::lround(std::clamp(linearToSrgb(linear), 0.0f, 1.0f) * 255.0f));
}

/// Half-size copy: every destination pixel is the linear-light mean of the source pixels it covers.
RgbImage half(const RgbImage& src) {
    RgbImage out;
    out.width = std::max(1, src.width / 2);
    out.height = std::max(1, src.height / 2);
    out.rgb.resize(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height) * 3);
    std::size_t o = 0;
    for (int y = 0; y < out.height; ++y) {
        const int y0 = y * src.height / out.height, y1 = (y + 1) * src.height / out.height;
        for (int x = 0; x < out.width; ++x) {
            const int x0 = x * src.width / out.width, x1 = (x + 1) * src.width / out.width;
            V3 sum{0, 0, 0};
            for (int j = y0; j < y1; ++j)
                for (int i = x0; i < x1; ++i) sum += texel(src, i, j);
            const float k = 1.0f / static_cast<float>((x1 - x0) * (y1 - y0));
            out.rgb[o++] = encode(sum.x * k);
            out.rgb[o++] = encode(sum.y * k);
            out.rgb[o++] = encode(sum.z * k);
        }
    }
    return out;
}

} // namespace

std::shared_ptr<const ImageTexture> ImageTexture::make(RgbImage image) {
    if (image.width <= 0 || image.height <= 0 ||
        image.rgb.size() != static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * 3)
        return nullptr;
    std::shared_ptr<ImageTexture> t(new ImageTexture);
    double r = 0, g = 0, b = 0;
    for (int y = 0; y < image.height; ++y)
        for (int x = 0; x < image.width; ++x) {
            const V3 c = texel(image, x, y);
            r += static_cast<double>(c.x);
            g += static_cast<double>(c.y);
            b += static_cast<double>(c.z);
        }
    const double n = static_cast<double>(image.width) * static_cast<double>(image.height);
    t->mean_ = {static_cast<float>(r / n), static_cast<float>(g / n), static_cast<float>(b / n)};
    t->levels_.push_back(std::move(image));
    while (t->levels_.back().width > 1 || t->levels_.back().height > 1) {
        RgbImage next = half(t->levels_.back());
        t->levels_.push_back(std::move(next));
    }
    return t;
}

V3 ImageTexture::bilinear(const RgbImage& level, float x, float y, bool mirrored) const noexcept {
    // Coordinates of this level, shifted so that integers are pixel centres.
    const float lx = x * static_cast<float>(level.width) / static_cast<float>(width()) - 0.5f;
    const float ly = y * static_cast<float>(level.height) / static_cast<float>(height()) - 0.5f;
    const float fx = std::floor(lx), fy = std::floor(ly);
    const float tx = lx - fx, ty = ly - fy;
    const auto ix = static_cast<std::int64_t>(fx), iy = static_cast<std::int64_t>(fy);
    const int x0 = wrap(ix, level.width, mirrored), x1 = wrap(ix + 1, level.width, mirrored);
    const int y0 = wrap(iy, level.height, mirrored), y1 = wrap(iy + 1, level.height, mirrored);
    return lerp(lerp(texel(level, x0, y0), texel(level, x1, y0), tx),
                lerp(texel(level, x0, y1), texel(level, x1, y1), tx), ty);
}

V3 ImageTexture::sample(float x, float y, float footprint, bool mirrored) const noexcept {
    if (!std::isfinite(x) || !std::isfinite(y)) return mean_;
    const float last = static_cast<float>(levels_.size() - 1);
    const float level = footprint > 1.0f ? std::min(std::log2(footprint), last) : 0.0f;
    const auto lo = static_cast<std::size_t>(level);
    const V3 a = bilinear(levels_[lo], x, y, mirrored);
    const float t = level - static_cast<float>(lo);
    if (t <= 0 || lo + 1 >= levels_.size()) return a;
    return lerp(a, bilinear(levels_[lo + 1], x, y, mirrored), t);
}

bool SurfaceImage::turned() const noexcept {
    return (texture != nullptr && texture->height() > texture->width()) != rotated;
}

V3 SurfaceImage::color(float u, float v, float footprintMm) const noexcept {
    if (texture == nullptr || !(widthMm > 0 && heightMm > 0)) return {0, 0, 0};
    // Position on the picture in mm, x right and y down (a proper rotation: never mirrored).
    const float px = turned() ? -v : u;
    const float py = turned() ? -u : -v;
    const float sx = static_cast<float>(texture->width()) / widthMm;
    const float sy = static_cast<float>(texture->height()) / heightMm;
    return texture->sample(px * sx, py * sy, footprintMm * std::max(sx, sy), mirrored);
}

} // namespace fos::render
