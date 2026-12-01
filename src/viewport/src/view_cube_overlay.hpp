// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/geometry/projection.hpp"
#include "fos/viewport/view_cube.hpp"

#include <QColor>
#include <QPointF>
#include <QStringList>

#include <optional>

class QPainter;

namespace fos::viewport::detail {

struct ViewCubeColors {
    QColor face, edge, text, highlight;
};

/// Draws the view cube (QPainter, logical pixels): visible faces with their labels (Front, Back,
/// Left, Right, Top, Bottom; mapped onto the face), outlines, and the cells of `hover` filled
/// with the highlight colour. `halfPx` = half edge in pixels; cube-screen (u, v) maps to
/// centre + (u, -v) * halfPx.
void paintViewCube(QPainter& painter, const geometry::ViewBasis& view, QPointF centre, double halfPx,
                   std::optional<ViewCubeRegion> hover, const QStringList& labels, const ViewCubeColors& colors);

/// "X", "Y", "Z" labels at the tips of the GL axis triad (bottom-left 90 x 90 px square).
void paintTriadLabels(QPainter& painter, const geometry::ViewBasis& view, int widgetHeight);

} // namespace fos::viewport::detail
