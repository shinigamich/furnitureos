// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// BENT PANELS (ADR-0009): a flat part whose length direction follows a curve in the part
/// frame's X-Z plane: a straight lead-in, one circular arc and a straight lead-out.
///
/// The part keeps its FLAT (developed) length x width x thickness: cut size, edge bands,
/// machining coordinates, cutting, nesting and CAM refer to the flat blank. Only consumers
/// that need the real 3D body (display, bounds, interference, assembly drawings) use the
/// bent geometry through the functions below. Units: mm and degrees.
///
/// Geometry (direction TowardA; TowardB is the mirror image through the mid-plane z = T/2):
///   * Station s in [0, L] is the developed position along the length, measured on the
///     `developedOn` layer (all layers have the same length in the straights).
///   * s in [0, a]:        flat, the section at s is at x = s (a = straightBefore).
///   * s in [a, a + D]:    arc; the section turns by phi = (s - a) / R_d radians about the
///                         axis y-parallel through (a, R_i + T) (face A inner); D = angle_rad * R_d.
///   * s in [a + D, L]:    straight along the tangent at the arc end.
/// R_i = inner radius, R_d = radius of the developed layer, T = thickness.
#include "fos/core/result.hpp"
#include "fos/geometry/aabb.hpp"
#include "fos/geometry/sweep.hpp"
#include "fos/geometry/transform.hpp"

#include <string>
#include <vector>

namespace fos::domain {

struct Part;

/// A layer of a bent panel: the concave (inner) face, the mid-plane, or the convex (outer) face.
enum class BendSurface { Inner, Neutral, Outer };

/// Which face of the flat part becomes the inner (concave) side of the bend.
enum class BendDirection { TowardA, TowardB };

/// Largest supported bend angle, degrees (larger bends could make the panel overlap itself).
inline constexpr double kMaxBendAngle = 180.0;

/// Bend of a part (Part::bend). The lead-out straight is DERIVED: L - straightBefore - arc length.
struct PartBend {
    double radius = 0;                              ///< Arc radius on `radiusOn`, mm (> 0).
    double angle = 90;                              ///< Turning angle, degrees, (0, kMaxBendAngle].
    BendDirection direction = BendDirection::TowardA;
    BendSurface radiusOn = BendSurface::Inner;      ///< Surface on which `radius` is measured.
    BendSurface developedOn = BendSurface::Neutral; ///< Layer whose length equals Part::length.
    double straightBefore = 0;                      ///< Flat lead-in from x = 0, mm (>= 0).
    bool operator==(const PartBend&) const = default;
};

/// Inner (concave face) radius: radius - 0 (Inner), - T/2 (Neutral), - T (Outer).
double bendInnerRadius(const PartBend& bend, double thickness) noexcept;
/// Radius of `surface`: R_i, R_i + T/2 or R_i + T.
double bendSurfaceRadius(const PartBend& bend, double thickness, BendSurface surface) noexcept;
/// Developed arc length = angle_rad * bendSurfaceRadius(developedOn).
double bendArcLength(const PartBend& bend, double thickness) noexcept;
/// Arc length of `surface` = angle_rad * bendSurfaceRadius(surface).
double bendSurfaceArcLength(const PartBend& bend, double thickness, BendSurface surface) noexcept;
/// Derived lead-out straight: length - straightBefore - bendArcLength.
double bendStraightAfter(const PartBend& bend, double length, double thickness) noexcept;
/// Developed (flat blank) length of a bend with the given lead-out: straightBefore + arc + after.
double bendDevelopedLength(const PartBend& bend, double thickness, double straightAfter) noexcept;

/// InvalidArgument (message names the value) unless: thickness finite and > 0; radius finite
/// and > 0 with an inner radius > 0 (an outer radius must exceed T, a neutral one T/2); angle
/// finite in (0, kMaxBendAngle]; straightBefore finite and >= 0; the lead-out
/// bendStraightAfter() >= -core::kLengthEps (the length holds the lead-in and the arc).
core::Result<void> checkBend(const PartBend& bend, double length, double thickness);

/// True when the part has a bend that passes checkBend() for its length and thickness.
/// Every geometry function taking a Part treats a part with an invalid bend as flat.
bool isBent(const Part& part) noexcept;

/// Rigid frame of the flat cross-section at developed station `s` (clamped to [0, length]):
/// maps the section point (0, y, z) of the flat part to its bent position in the part frame.
/// Its X axis is the bent tangent at s, its Z axis the bent normal of face A. Undefined
/// (but finite) for bends that fail checkBend().
geometry::Transform bendSectionFrame(const PartBend& bend, double length, double thickness, double s) noexcept;

/// Bent position (part frame) of the flat point `flat` = (s, y, z): bendSectionFrame(s) applied to
/// (0, y, z). Identity for a part that is not bent.
geometry::Vec3 bendPoint(const Part& part, geometry::Vec3 flat) noexcept;
/// Bent direction of a flat vector at station s (the section frame's rotation). Identity when flat.
geometry::Vec3 bendVector(const Part& part, double s, geometry::Vec3 flat) noexcept;

/// Exact bounding box of the bent body in the part frame (corners of the sections at the
/// straight/arc junctions and the ends, plus the arc's extreme at 90 degrees). For a part that is
/// not bent: [0,L]x[0,W]x[0,T].
geometry::Aabb bentLocalBounds(const Part& part) noexcept;

/// Number of chords along the arc so that the OUTER face deviates by at most `chordTolerance`
/// mm from its chords: max(1, ceil(angle / (2 acos(1 - tol / R_outer)))), capped at 512.
int bendArcSegments(const PartBend& bend, double thickness, double chordTolerance) noexcept;

/// Increasing developed stations for tessellation: 0, the lead-in end (when > 0), the
/// bendArcSegments() - 1 inner arc stations, the arc end, and length (when the lead-out > 0).
std::vector<double> bendStations(const PartBend& bend, double length, double thickness, double chordTolerance);

/// Display / export body of a bent part in its PART frame: the flat section swept through the
/// section frames at bendStations(chordTolerance) (geometry::makeSweptBox; faces A = top, B =
/// bottom, L1 = side y = 0, L2 = side y = W, W1 = start cap, W2 = end cap). Empty when the part is
/// not bent or has a non-positive width.
geometry::SweptBox bentPartMesh(const Part& part, double chordTolerance);

/// Short English description for reports, e.g. "bent R 300 inner, 90 deg, face A inside, lead-in 100,
/// lead-out 50, developed on neutral". Values via core::formatLength.
std::string describeBend(const PartBend& bend, double length, double thickness);

const char* toString(BendSurface s) noexcept;
const char* toString(BendDirection d) noexcept;

} // namespace fos::domain
