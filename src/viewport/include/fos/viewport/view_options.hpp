// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/viewport/grid.hpp"
#include "fos/viewport/view_cube.hpp"

/// Navigation and display options of the 3D view (Qt-free value types; display only).
namespace fos::viewport {

/// Where a left/right drag orbits around.
enum class OrbitPivot {
    Target,   ///< The camera target (classic turntable).
    Cursor,   ///< The surface point under the cursor at the press; selection centre / target
              ///< when the press is over empty space.
    Selection ///< Centre of the selected visible parts; the target without a selection.
};

struct NavigationOptions {
    OrbitPivot pivot = OrbitPivot::Cursor;
    double orbitDegPerPixel = 0.4;
    /// Distance factor per wheel notch (< 1); a notch forward zooms in towards the cursor.
    double wheelZoomFactor = 0.85;
    /// Swap the zoom direction of the wheel.
    bool invertWheel = false;
};

struct DisplayOptions {
    bool showGrid = true;       ///< Floor grid at z = 0 (adaptive spacing, see grid.hpp).
    bool showViewCube = true;   ///< Clickable view cube in the top-right corner.
    bool showAxisTriad = true;  ///< X/Y/Z triad in the bottom-left corner.
    bool groundShadow = false;  ///< Planar shadow of the parts on the floor (vertical light).
    bool xray = false;          ///< Faces drawn semi-transparent (35 % opacity), edges opaque.
    bool hoverHighlight = true; ///< Tint the part under the cursor.
};

} // namespace fos::viewport
