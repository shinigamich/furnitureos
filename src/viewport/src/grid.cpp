// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/viewport/grid.hpp"

#include <algorithm>
#include <cmath>

namespace fos::viewport {

GridSpacing adaptiveGridSpacing(double pixelsPerMm, double minPixels) noexcept {
    if (!std::isfinite(pixelsPerMm) || pixelsPerMm <= 0 || !std::isfinite(minPixels) || minPixels <= 0)
        return {10000, 100000};
    const double wanted = minPixels / pixelsPerMm; // mm
    const double exponent = std::clamp(std::ceil(std::log10(wanted) - 1e-9), 0.0, 4.0);
    const double minor = std::pow(10.0, exponent);
    return {minor, 10 * minor};
}

std::vector<GridLine> gridLines(const geometry::Aabb& extent, GridSpacing spacing, geometry::Vec3 focus,
                                int maxLinesPerAxis) {
    std::vector<GridLine> out;
    if (extent.empty() || !(spacing.minor > 0) || !(spacing.major >= spacing.minor) || maxLinesPerAxis < 2) return out;
    const double M = spacing.major, m = spacing.minor;
    auto range = [&](double lo, double hi, double f) {
        double a = std::floor(lo / M) * M, b = std::ceil(hi / M) * M;
        if ((b - a) / m > maxLinesPerAxis) {
            const double half = std::floor(maxLinesPerAxis * m / 2 / M) * M;
            const double c = std::round(std::clamp(f, a, b) / M) * M;
            a = std::max(a, c - std::max(half, M));
            b = std::min(b, c + std::max(half, M));
        }
        return std::pair{a, b};
    };
    const auto [x0, x1] = range(extent.min.x, extent.max.x, focus.x);
    const auto [y0, y1] = range(extent.min.y, extent.max.y, focus.y);
    auto isMajor = [&](double v) {
        const double r = std::remainder(v, M);
        return std::abs(r) < m * 1e-6;
    };
    const auto nx = static_cast<long long>(std::llround((x1 - x0) / m));
    const auto ny = static_cast<long long>(std::llround((y1 - y0) / m));
    out.reserve(static_cast<std::size_t>(nx + ny + 2));
    for (long long i = 0; i <= nx; ++i) {
        const double x = x0 + static_cast<double>(i) * m;
        out.push_back({{x, y0, 0}, {x, y1, 0}, isMajor(x)});
    }
    for (long long i = 0; i <= ny; ++i) {
        const double y = y0 + static_cast<double>(i) * m;
        out.push_back({{x0, y, 0}, {x1, y, 0}, isMajor(y)});
    }
    return out;
}

} // namespace fos::viewport
