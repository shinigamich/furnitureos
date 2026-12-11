// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/domain/bend.hpp"

#include "fos/domain/part.hpp"

#include <algorithm>
#include <cmath>

namespace fos::domain {
using geometry::Transform;
using geometry::Vec3;

namespace {

double sigma(const PartBend& b) noexcept { return b.direction == BendDirection::TowardA ? 1.0 : -1.0; }

bool finite(double v) noexcept { return std::isfinite(v); }

/// Section frame on the arc at turning angle phi (radians).
Transform arcFrame(const PartBend& b, double thickness, double phi) noexcept {
    const double sg = sigma(b);
    const double ri = bendInnerRadius(b, thickness);
    const double rho = sg > 0 ? ri + thickness : ri; // radius of the face-B layer (z = 0)
    const double c = std::cos(phi), s = std::sin(phi);
    Transform t;
    t.xAxis = {c, 0, sg * s};
    t.yAxis = {0, 1, 0};
    t.zAxis = {-sg * s, 0, c};
    t.origin = {b.straightBefore + rho * s, 0, sg * rho * (1 - c)};
    return t;
}

void expandSection(geometry::Aabb& box, const Transform& frame, double width, double thickness) noexcept {
    for (int i = 0; i < 4; ++i) box.expand(frame.applyPoint({0, (i & 1) ? width : 0, (i & 2) ? thickness : 0}));
}

} // namespace

double bendInnerRadius(const PartBend& b, double thickness) noexcept {
    switch (b.radiusOn) {
    case BendSurface::Inner: return b.radius;
    case BendSurface::Neutral: return b.radius - thickness / 2;
    case BendSurface::Outer: return b.radius - thickness;
    }
    return b.radius;
}

double bendSurfaceRadius(const PartBend& b, double thickness, BendSurface surface) noexcept {
    const double ri = bendInnerRadius(b, thickness);
    switch (surface) {
    case BendSurface::Inner: return ri;
    case BendSurface::Neutral: return ri + thickness / 2;
    case BendSurface::Outer: return ri + thickness;
    }
    return ri;
}

double bendSurfaceArcLength(const PartBend& b, double thickness, BendSurface surface) noexcept {
    return core::degToRad(b.angle) * bendSurfaceRadius(b, thickness, surface);
}

double bendArcLength(const PartBend& b, double thickness) noexcept {
    return bendSurfaceArcLength(b, thickness, b.developedOn);
}

double bendStraightAfter(const PartBend& b, double length, double thickness) noexcept {
    return length - b.straightBefore - bendArcLength(b, thickness);
}

double bendDevelopedLength(const PartBend& b, double thickness, double straightAfter) noexcept {
    return b.straightBefore + bendArcLength(b, thickness) + straightAfter;
}

core::Result<void> checkBend(const PartBend& b, double length, double thickness) {
    const auto fail = [](std::string message) { return core::makeError(core::ErrorCode::InvalidArgument, std::move(message)); };
    if (!finite(thickness) || !(thickness > 0))
        return fail("A bent panel needs a thickness greater than 0 (is " + core::formatLength(thickness, 3) + " mm).");
    if (!finite(b.radius) || !(b.radius > 0))
        return fail("The bend radius must be greater than 0 (is " + core::formatLength(b.radius, 3) + " mm).");
    if (!(bendInnerRadius(b, thickness) > 0))
        return fail("The bend radius " + core::formatLength(b.radius, 3) + " mm measured on the " + toString(b.radiusOn) +
                    " surface leaves no inner radius for a thickness of " + core::formatLength(thickness, 3) + " mm.");
    if (!finite(b.angle) || !(b.angle > 0) || b.angle > kMaxBendAngle)
        return fail("The bend angle must be greater than 0 and at most " + core::formatLength(kMaxBendAngle, 0) +
                    " degrees (is " + core::formatLength(b.angle, 3) + ").");
    if (!finite(b.straightBefore) || b.straightBefore < 0)
        return fail("The straight part before the bend must be 0 or more (is " + core::formatLength(b.straightBefore, 3) +
                    " mm).");
    if (!finite(length))
        return fail("The developed length of a bent panel must be finite.");
    const double after = bendStraightAfter(b, length, thickness);
    if (after < -core::kLengthEps)
        return fail("The developed length " + core::formatLength(length, 3) + " mm is shorter than the straight part before the bend (" +
                    core::formatLength(b.straightBefore, 3) + " mm) plus the bend (" +
                    core::formatLength(bendArcLength(b, thickness), 3) + " mm).");
    return {};
}

bool isBent(const Part& part) noexcept {
    return part.bend.has_value() && checkBend(*part.bend, part.length, part.thickness).ok();
}

Transform bendSectionFrame(const PartBend& b, double length, double thickness, double s) noexcept {
    s = std::clamp(s, 0.0, std::max(0.0, length));
    const double a = b.straightBefore;
    if (s <= a) return Transform::translation({s, 0, 0});
    const double rd = bendSurfaceRadius(b, thickness, b.developedOn);
    const double theta = core::degToRad(b.angle);
    const double arc = theta * rd;
    if (s <= a + arc) return arcFrame(b, thickness, rd > 0 ? (s - a) / rd : 0.0);
    Transform t = arcFrame(b, thickness, theta);
    t.origin = t.origin + t.xAxis * (s - a - arc);
    return t;
}

Vec3 bendPoint(const Part& part, Vec3 flat) noexcept {
    if (!isBent(part)) return flat;
    return bendSectionFrame(*part.bend, part.length, part.thickness, flat.x).applyPoint({0, flat.y, flat.z});
}

Vec3 bendVector(const Part& part, double s, Vec3 flat) noexcept {
    if (!isBent(part)) return flat;
    return bendSectionFrame(*part.bend, part.length, part.thickness, s).applyVector(flat);
}

geometry::Aabb bentLocalBounds(const Part& part) noexcept {
    if (!isBent(part)) return geometry::Aabb::fromSize({part.length, part.width, part.thickness});
    const PartBend& b = *part.bend;
    const double t = part.thickness, l = part.length;
    const double rd = bendSurfaceRadius(b, t, b.developedOn);
    const double arc = bendArcLength(b, t);
    geometry::Aabb box;
    for (const double s : {0.0, b.straightBefore, b.straightBefore + arc, l})
        expandSection(box, bendSectionFrame(b, l, t, s), part.width, t);
    if (b.angle > 90.0) expandSection(box, bendSectionFrame(b, l, t, b.straightBefore + rd * core::kPi / 2), part.width, t);
    return box;
}

int bendArcSegments(const PartBend& b, double thickness, double chordTolerance) noexcept {
    const double ro = bendSurfaceRadius(b, thickness, BendSurface::Outer);
    const double theta = core::degToRad(b.angle);
    if (!finite(ro) || !(ro > 0) || !finite(theta) || !(theta > 0)) return 1;
    const double tol = finite(chordTolerance) && chordTolerance > 0 ? chordTolerance : 0.1;
    const double half = std::acos(std::clamp(1.0 - tol / ro, -1.0, 1.0)); // half the angle of one chord
    if (!(half > 0)) return 512;
    const double n = std::ceil(theta / (2 * half) - 1e-9);
    return static_cast<int>(std::clamp(n, 1.0, 512.0));
}

std::vector<double> bendStations(const PartBend& b, double length, double thickness, double chordTolerance) {
    std::vector<double> out;
    const double a = b.straightBefore;
    const double arc = bendArcLength(b, thickness);
    out.push_back(0.0);
    if (a > core::kLengthEps) out.push_back(a);
    const int n = bendArcSegments(b, thickness, chordTolerance);
    for (int k = 1; k < n; ++k) out.push_back(a + arc * k / n);
    const double after = length - a - arc;
    if (after > core::kLengthEps) {
        out.push_back(a + arc);
        out.push_back(length);
    } else {
        out.push_back(std::max(length, out.back()));
    }
    return out;
}

geometry::SweptBox bentPartMesh(const Part& part, double chordTolerance) {
    if (!isBent(part)) return {};
    const auto stations = bendStations(*part.bend, part.length, part.thickness, chordTolerance);
    std::vector<Transform> frames;
    frames.reserve(stations.size());
    for (const double s : stations) frames.push_back(bendSectionFrame(*part.bend, part.length, part.thickness, s));
    return geometry::makeSweptBox(stations, frames, part.width, part.thickness);
}

std::string describeBend(const PartBend& b, double length, double thickness) {
    std::string s = "bent R " + core::formatLength(b.radius) + " " + toString(b.radiusOn) + ", " +
                    core::formatLength(b.angle, 2) + " deg, face " + (b.direction == BendDirection::TowardA ? "A" : "B") +
                    " inside";
    s += ", lead-in " + core::formatLength(b.straightBefore) + ", lead-out " +
         core::formatLength(std::max(0.0, bendStraightAfter(b, length, thickness)));
    s += ", developed on " + std::string(toString(b.developedOn));
    return s;
}

const char* toString(BendSurface s) noexcept {
    switch (s) {
    case BendSurface::Inner: return "inner";
    case BendSurface::Neutral: return "neutral";
    case BendSurface::Outer: return "outer";
    }
    return "?";
}

const char* toString(BendDirection d) noexcept {
    switch (d) {
    case BendDirection::TowardA: return "toward A";
    case BendDirection::TowardB: return "toward B";
    }
    return "?";
}

} // namespace fos::domain
