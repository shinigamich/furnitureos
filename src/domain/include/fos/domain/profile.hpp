// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// PROFILE PARTS (ADR-0010): a 2D cross section extruded straight along a length — cornices,
/// plinth profiles, aluminium frame profiles, handle profiles, rails, tube posts and legs,
/// glazing beads, trims. Bought as bars of a stock length and cut to length, billed in metres.
///
/// SECTION FRAME: the section is drawn in its own (u, v) plane, mm; its base point is (0, 0).
/// PROFILE FRAME (right-handed, like the part frame of ADR-0005): X = along the length,
/// Y = section u, Z = section v. A profile part occupies [0, length] x bounds(section) in it.
#include "fos/core/id.hpp"
#include "fos/core/result.hpp"
#include "fos/domain/ids.hpp"
#include "fos/domain/material.hpp"
#include "fos/geometry/aabb.hpp"
#include "fos/geometry/contour.hpp"
#include "fos/geometry/transform.hpp"

#include <map>
#include <string>
#include <vector>

namespace fos::domain {

using ProfileSectionId = core::TypedId<struct ProfileSectionTag>;

/// Cross section geometry: `outer` counter-clockwise; `holes` (tubes) strictly inside `outer`,
/// disjoint, any orientation (validateProfileOutline). Lines and arcs (ADR-0008 bulges), mm.
struct ProfileOutline {
    geometry::Contour outer;
    std::vector<geometry::Contour> holes;
    bool operator==(const ProfileOutline&) const = default;
};

/// A named section of the section library ("Сортамент"). Costs in the project currency.
struct ProfileSection {
    ProfileSectionId id;
    std::string name;
    std::string manufacturer;
    std::string code;         ///< Manufacturer / supplier article.
    std::string supplier;
    std::string material;     ///< Free text, e.g. "Aluminium", "Pine", "MDF", "Steel".
    std::string finish;       ///< Free text, e.g. "anodised silver", "raw", "primed".
    ProfileOutline outline;
    double stockLength = 0.0;   ///< Length of a bought bar, mm; 0 = unknown (no cutting plan).
    double pricePerMetre = 0.0; ///< 0 = unknown (never guessed).
    Color color;
    std::map<std::string, std::string> custom; ///< User data; "origin" = "generic" for built-ins.
};

/// Plane in which a mitre end is tilted.
enum class MitrePlane {
    Width,  ///< Tilted about the section v axis: the cut runs across u (seen from +Z).
    Height, ///< Tilted about the section u axis: the cut runs across v (seen from -Y).
};

/// Largest accepted |mitre angle|, degrees.
inline constexpr double kMaxMitreAngle = 80.0;

/// One end of a profile part. angle = 0: square cut. Otherwise a mitre of |angle| degrees from
/// square; angle > 0 puts the LONG POINT on the minimum side of the section (u = umin for Width,
/// v = vmin for Height), angle < 0 on the maximum side. ProfilePart::length is measured between
/// the long points.
struct ProfileEndCut {
    double angle = 0.0;
    MitrePlane plane = MitrePlane::Width;
    bool isSquare() const noexcept { return angle == 0.0; }
    bool operator==(const ProfileEndCut&) const = default;
};

/// A straight extrusion of a section copy (derived data: the resolver copies the library
/// section's outline into `outline`; price, stock and names are looked up by `section`).
struct ProfilePart {
    PartId id;
    std::string name;
    ProfileSectionId section;
    ProfileOutline outline;   ///< Copy of the section geometry (section frame).
    double length = 0.0;      ///< Long-point length along the profile X axis, mm (> 0).
    ProfileEndCut startCut;   ///< End at x = 0.
    ProfileEndCut endCut;     ///< End at x = length.
    geometry::Transform placement; ///< Profile frame -> owning assembly frame.
    std::map<std::string, std::string> custom;

    /// [0, length] x bounds(outline.outer) in the profile frame (mitres do not grow it).
    geometry::Aabb localBounds() const;
    /// localBounds() in the owning assembly's frame.
    geometry::Aabb bounds() const { return localBounds().transformed(placement); }
};

/// Exact cross-section area, mm2: |area(outer)| - sum |area(hole)|.
double sectionArea(const ProfileOutline& outline) noexcept;
/// Exact bounding rectangle of the outer contour (section frame).
geometry::Rect2 sectionBounds(const ProfileOutline& outline) noexcept;

/// Structural check: every contour valid (geometry::validateContour), outer counter-clockwise,
/// every hole strictly inside the outer contour and not touching it or another hole.
/// InvalidArgument naming the contour.
core::Result<void> validateProfileOutline(const ProfileOutline& outline);

/// Library entry check: non-empty id and name, valid outline, finite stock length and price
/// >= 0. InvalidArgument naming the section and the value.
core::Result<void> validateProfileSection(const ProfileSection& section);

/// How far (mm, >= 0) the cut surface of `cut` lies inside the long-point plane at section
/// point `p`: tan|angle| * distance of p from the long-point side of `bounds`.
double endCutSetback(const ProfileEndCut& cut, const geometry::Rect2& bounds, geometry::Vec2 p) noexcept;
/// X of the start cut surface at section point p (= endCutSetback(startCut)).
double profileStartX(const ProfilePart& part, geometry::Vec2 p) noexcept;
/// X of the end cut surface at section point p (= length - endCutSetback(endCut)).
double profileEndX(const ProfilePart& part, geometry::Vec2 p) noexcept;
/// Shortest extent along X over the section (the short-point length; = length for square ends).
double profileShortLength(const ProfilePart& part) noexcept;

/// Part check: non-empty id, finite length > 0, finite angles with |angle| <= kMaxMitreAngle,
/// valid outline, rigid placement, short-point length > 1e-6 mm. InvalidArgument naming the part.
core::Result<void> validateProfilePart(const ProfilePart& part);

// ----------------------------------------------------------------- section builders
// All counter-clockwise, bounding box minimum at (0, 0). Errors: non-positive or non-finite
// sizes, walls that do not fit (InvalidArgument naming the value).

/// Solid rectangle width (u) x height (v).
core::Result<ProfileOutline> rectangleBarOutline(double width, double height);
/// Rectangular tube width x height with wall thickness `wall` (2 * wall < width and height).
core::Result<ProfileOutline> rectangularTubeOutline(double width, double height, double wall);
/// Round tube of outer diameter `diameter`, wall `wall` (2 * wall < diameter); wall = 0 means a
/// solid round bar. Centre at (d/2, d/2).
core::Result<ProfileOutline> roundTubeOutline(double diameter, double wall);
/// L angle: leg `legU` along u, leg `legV` along v, both `thickness` thick (thickness < legs);
/// the corner of the legs is at the origin.
core::Result<ProfileOutline> angleOutline(double legU, double legV, double thickness);
/// Quarter round (convex quarter disc) of `radius`, centre at the origin.
core::Result<ProfileOutline> quarterRoundOutline(double radius);
/// Simple cove cornice: `projection` along u, `height` along v, a back strip `thickness` wide
/// at u in [0, thickness]; the concave cove of radius r = projection - thickness has its centre
/// at (projection, 0) and ends at (projection, r); requires r > 0 and height > r.
/// Area = projection * height - pi * r^2 / 4.
core::Result<ProfileOutline> coveCorniceOutline(double projection, double height, double thickness);

/// Generic built-in sections (custom["origin"] = "generic", price 0 = unknown, generic stock
/// lengths: 6000 mm for metal bars, tubes and angles, 2700 mm for wooden mouldings):
///   prof.generic.bar40x20         rectangle bar 40 x 20
///   prof.generic.tube_sq20x2      square tube 20 x 20, wall 2
///   prof.generic.tube_round25x2   round tube d 25, wall 2
///   prof.generic.angle30x30x3     L angle 30 x 30 x 3
///   prof.generic.quarter_round20  quarter round r 20
///   prof.generic.cornice60        cove cornice 60 x 60, back 15
std::vector<ProfileSection> builtinProfileSections();

const char* toString(MitrePlane p) noexcept;

} // namespace fos::domain
