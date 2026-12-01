// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/geometry/aabb.hpp"
#include "fos/geometry/vec.hpp"

#include <vector>

/// Adaptive floor grid of the 3D view (Qt-free). Project frame, mm; the grid lies at z = 0.
namespace fos::viewport {

struct GridSpacing {
    double minor = 100;  ///< mm between minor lines.
    double major = 1000; ///< mm between major lines (always 10 * minor).
    bool operator==(const GridSpacing&) const = default;
};

/// Smallest spacing of the series 1, 10, 100, ... mm (capped at 10 m) whose minor lines are at
/// least `minPixels` apart at `pixelsPerMm` (screen scale in the target plane):
///   minor = 10^ceil(log10(minPixels / pixelsPerMm)), clamped to [1, 10000]; major = 10 * minor.
/// Non-positive or non-finite scales give the coarsest spacing.
GridSpacing adaptiveGridSpacing(double pixelsPerMm, double minPixels = 8.0) noexcept;

struct GridLine {
    geometry::Vec3 a, b;
    bool major = false;
};

/// Lines of the grid inside `extent` (x/y only; z is ignored): every multiple of
/// spacing.minor in [floor(min / major) * major, ceil(max / major) * major] (whole major cells),
/// x lines first then y lines, ascending. When a direction would need more than
/// `maxLinesPerAxis` lines, the extent is narrowed to the window of maxLinesPerAxis minor
/// steps centred on `focus` (rounded to whole major cells), clipped to the extent.
/// Empty extent: nothing.
std::vector<GridLine> gridLines(const geometry::Aabb& extent, GridSpacing spacing, geometry::Vec3 focus,
                                int maxLinesPerAxis = 400);

} // namespace fos::viewport
