// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/geometry/projection.hpp"
#include "fos/geometry/vec.hpp"

#include <array>
#include <optional>
#include <utility>
#include <vector>

/// View cube math (Qt-free). The cube is the unit cube [-1, 1]^3 drawn with the camera's
/// rotation only (orthographic). Each face is split into 3 x 3 cells: the centre cell selects
/// the face, a border cell an edge, a corner cell a corner (26 regions).
namespace fos::viewport {

/// A region of the cube as the signs of the direction towards the viewer, each -1, 0 or +1
/// (not all zero): one non-zero = face, two = edge, three = corner. E.g. (0,-1,0) = Front,
/// (1,-1,1) = front-right-top corner (the isometric view).
struct ViewCubeRegion {
    int x = 0, y = 0, z = 0;
    bool operator==(const ViewCubeRegion&) const = default;
    geometry::Vec3 direction() const noexcept { return geometry::Vec3{double(x), double(y), double(z)}; }
    int order() const noexcept { return (x != 0) + (y != 0) + (z != 0); }
};

/// Width of the border cells as a fraction of the half edge (0.35: border cells span
/// |coordinate| in [0.65, 1]).
inline constexpr double kViewCubeBorder = 0.35;

/// Region hit at cube-screen coordinates (u, v): u along view.right, v along view.up, in units
/// of the cube's half edge, origin at the cube centre. nullopt when (u, v) misses the cube.
/// The ray runs along -towardViewer; the nearest hit face decides; the two in-face
/// coordinates with |c| >= 1 - kViewCubeBorder contribute their sign.
std::optional<ViewCubeRegion> viewCubeHit(const geometry::ViewBasis& view, double u, double v) noexcept;

/// Camera yaw/pitch (degrees, Camera::setOrientation convention) looking along -direction:
///   pitch = asin(dz / |d|), yaw = atan2(dx, -dy). Straight up/down (no horizontal component):
///   yaw = `currentYaw` rounded to the nearest multiple of 90 (so the picture does not spin).
/// nullopt for a zero or non-finite direction.
std::optional<std::pair<double, double>> yawPitchFor(geometry::Vec3 direction, double currentYaw) noexcept;

/// Polygon (cube-screen coordinates, as viewCubeHit) of the cells of `region` on the visible
/// faces (face normal . towardViewer > 0), one quad (4 points) per visible face cell. Used to
/// draw the hover highlight.
std::vector<std::array<geometry::Vec2, 4>> viewCubeRegionQuads(const geometry::ViewBasis& view,
                                                               ViewCubeRegion region);

} // namespace fos::viewport
