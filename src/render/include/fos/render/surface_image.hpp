// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/render/vec.hpp"

#include <cstdint>
#include <memory>
#include <vector>

/// Image textures of the renderer: a decoded picture (e.g. a photo of a decor) laid on a surface
/// at its real size. Decoding files is the caller's business; this module only takes pixels.
namespace fos::render {

/// Decoded 8-bit sRGB picture, row-major, top row first, 3 bytes per pixel.
struct RgbImage {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgb;
};

/// Immutable picture with its mip chain (each level half the size, area-averaged in linear
/// light). Stored as sRGB bytes (about 4 bytes per pixel including the mips); sampling is
/// thread-safe and returns linear colour.
class ImageTexture {
public:
    /// nullptr when the image is empty or `rgb` does not hold width * height * 3 bytes.
    static std::shared_ptr<const ImageTexture> make(RgbImage image);

    int width() const noexcept { return levels_.front().width; }
    int height() const noexcept { return levels_.front().height; }
    int levelCount() const noexcept { return static_cast<int>(levels_.size()); }
    /// Mean colour of the whole picture (linear).
    V3 mean() const noexcept { return mean_; }

    /// Colour at (x, y) in pixels of the full picture (pixel (i, j) has its centre at
    /// (i + 0.5, j + 0.5), y down), bilinear, repeating; `mirrored` flips every other repeat so
    /// that neighbouring copies meet without a seam. `footprint` = size in full-picture pixels
    /// of the area seen: above 1 the two nearest mip levels are blended (trilinear filtering).
    V3 sample(float x, float y, float footprint, bool mirrored) const noexcept;

private:
    ImageTexture() = default;
    V3 bilinear(const RgbImage& level, float x, float y, bool mirrored) const noexcept;
    std::vector<RgbImage> levels_;
    V3 mean_{0, 0, 0};
};

/// A picture placed on a surface. Surface coordinates are (u, v) in mm with u along the part's
/// grain. The grain of the picture is its longer side (a square picture: left to right);
/// `rotated` turns it by 90 degrees.
struct SurfaceImage {
    std::shared_ptr<const ImageTexture> texture;
    float widthMm = 1000;  ///< Real size of the picture's width (its x side), mm.
    float heightMm = 1000; ///< Real size of the picture's height (its y side), mm.
    bool mirrored = false;
    bool rotated = false;

    /// True when the picture is laid with its y side (vertical) along u.
    bool turned() const noexcept;
    /// Linear colour at (u, v); `footprintMm` = size of the area seen (0 = a point).
    V3 color(float u, float v, float footprintMm = 0) const noexcept;
};

} // namespace fos::render
