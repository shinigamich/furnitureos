// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/render/camera.hpp"

namespace fos::render {

CameraRays::CameraRays(const RenderCamera& c, int width, int height) noexcept {
    eye_ = toV3(c.eye);
    V3 f = toV3(c.target) - eye_;
    const float dist = length(f);
    forward_ = dist > 0 ? f * (1.0f / dist) : V3{0, 1, 0};
    V3 r = cross(forward_, toV3(c.up));
    if (length(r) < 1e-6f) r = cross(forward_, std::abs(forward_.z) < 0.9f ? V3{0, 0, 1} : V3{0, 1, 0});
    right_ = normalize(r);
    up_ = cross(right_, forward_);
    width_ = static_cast<float>(std::max(1, width));
    height_ = static_cast<float>(std::max(1, height));
    aspect_ = width_ / height_;
    tanHalf_ = static_cast<float>(std::tan(std::clamp(c.fovYDeg, 1.0, 170.0) * 0.5 * 3.14159265358979323846 / 180.0));
    aperture_ = static_cast<float>(std::max(0.0, c.apertureMm));
    focus_ = c.focusDistanceMm > 0 ? static_cast<float>(c.focusDistanceMm) : std::max(dist, 1.0f);
}

Ray CameraRays::ray(float px, float py, float lensU, float lensV) const noexcept {
    const float sx = (2.0f * px / width_ - 1.0f) * tanHalf_ * aspect_;
    const float sy = (1.0f - 2.0f * py / height_) * tanHalf_;
    V3 dir = normalize(forward_ + right_ * sx + up_ * sy);
    Ray r;
    r.origin = eye_;
    if (aperture_ > 0) {
        // Thin lens: concentric point on the lens disc; rays converge on the focus plane.
        const float a = 2.0f * lensU - 1.0f, b = 2.0f * lensV - 1.0f;
        float rad = 0, phi = 0;
        if (a != 0 || b != 0) {
            if (std::abs(a) > std::abs(b)) {
                rad = a;
                phi = (kPi / 4) * (b / a);
            } else {
                rad = b;
                phi = (kPi / 2) - (kPi / 4) * (a / b);
            }
        }
        const float lr = 0.5f * aperture_ * rad;
        const V3 offset = right_ * (lr * std::cos(phi)) + up_ * (lr * std::sin(phi));
        const V3 focusPoint = eye_ + dir * (focus_ / dot(dir, forward_));
        r.origin = eye_ + offset;
        dir = normalize(focusPoint - r.origin);
    }
    r.direction = dir;
    r.tMin = 0.0f;
    return r;
}

} // namespace fos::render
