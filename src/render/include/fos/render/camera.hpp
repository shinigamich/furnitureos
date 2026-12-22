// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/geometry/vec.hpp"
#include "fos/render/bvh.hpp"

/// Pinhole / thin-lens perspective camera of the renderer (project frame, mm).
namespace fos::render {

struct RenderCamera {
    geometry::Vec3 eye{0, -3000, 1500};
    geometry::Vec3 target{0, 0, 800};
    geometry::Vec3 up{0, 0, 1};  ///< Need not be perpendicular to the view direction.
    double fovYDeg = 30.0;       ///< Vertical field of view (the 3D view uses 30 degrees).
    /// Lens diameter in mm; 0 = pinhole (depth of field off, the default).
    double apertureMm = 0.0;
    /// Distance of the sharp plane from the eye, mm; 0 = |target - eye|.
    double focusDistanceMm = 0.0;
};

/// Precomputed camera frame for an image of width x height pixels.
class CameraRays {
public:
    CameraRays(const RenderCamera& camera, int width, int height) noexcept;
    /// Ray through image position (px, py) in pixels (origin top-left, y down; pixel (i, j)
    /// covers [i, i+1) x [j, j+1)). `lensU`, `lensV` in [0, 1) pick the point on the lens.
    /// The direction is unit length.
    Ray ray(float px, float py, float lensU = 0.5f, float lensV = 0.5f) const noexcept;
    /// Angle covered by one pixel, radians (small-angle approximation at the image centre).
    float pixelAngle() const noexcept { return 2.0f * tanHalf_ / height_; }

private:
    V3 eye_, forward_, right_, up_;
    float tanHalf_ = 0, aspect_ = 1, width_ = 1, height_ = 1, aperture_ = 0, focus_ = 1;
};

} // namespace fos::render
