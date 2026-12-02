// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/viewport/camera.hpp"
#include "fos/viewport/manipulator.hpp"

#include <QRectF>

#include <cstddef>
#include <optional>
#include <vector>

class QFontMetrics;
class QPainter;

/// QPainter overlay of the dimension lines (private to the viewport module): a thin line with
/// end ticks between the two world points and a clickable label box at its projected midpoint.
namespace fos::viewport::detail {

/// Label box of `line` in logical pixels (nullopt when the midpoint is behind the eye).
std::optional<QRectF> dimensionLabelRect(const QFontMetrics& metrics, const Camera& camera, const DimensionLine& line);

/// Index of the line whose label box contains (px, py); the last drawn wins on overlaps.
std::optional<std::size_t> dimensionAtPixel(const QFontMetrics& metrics, const Camera& camera,
                                            const std::vector<DimensionLine>& lines, double px, double py);

void paintDimensionOverlay(QPainter& painter, const Camera& camera, const std::vector<DimensionLine>& lines,
                           std::optional<std::size_t> hovered);

} // namespace fos::viewport::detail
