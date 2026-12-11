// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/domain/profile.hpp"

#include "fos/core/units.hpp"
#include "fos/geometry/curve_intersect.hpp"

#include <algorithm>
#include <cmath>

namespace fos::domain {
namespace {

using geometry::Contour;
using geometry::Rect2;
using geometry::Vec2;

core::Error invalid(std::string message, std::string context = {}) {
    return core::makeError(core::ErrorCode::InvalidArgument, std::move(message), std::move(context));
}

std::string mm(double v) { return core::formatLength(v, 3); }

bool positive(double v) { return std::isfinite(v) && v > 0.0; }

/// True when a segment of `a` touches or crosses a segment of `b` (within eps).
bool contoursTouch(const Contour& a, const Contour& b) {
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto sa = geometry::segmentInfo(a, i);
        for (std::size_t j = 0; j < b.size(); ++j) {
            const auto hit = geometry::intersectContourSegments(sa, geometry::segmentInfo(b, j));
            if (hit.kind != geometry::CurveIntersectionKind::None) return true;
        }
    }
    return false;
}

Contour polygonContour(std::initializer_list<Vec2> points) {
    Contour c;
    for (const Vec2 p : points) c.vertices.push_back({p, 0.0});
    return c;
}

ProfileSection generic(const char* id, const char* name, const char* material, double stock, ProfileOutline outline) {
    ProfileSection s;
    s.id = ProfileSectionId(id);
    s.name = name;
    s.material = material;
    s.outline = std::move(outline);
    s.stockLength = stock;
    s.custom["origin"] = "generic";
    return s;
}

} // namespace

geometry::Aabb ProfilePart::localBounds() const {
    const Rect2 b = geometry::bounds(outline.outer);
    return geometry::Aabb{{0.0, b.min.x, b.min.y}, {length, b.max.x, b.max.y}};
}

double sectionArea(const ProfileOutline& outline) noexcept {
    double area = std::fabs(geometry::signedArea(outline.outer));
    for (const auto& hole : outline.holes) area -= std::fabs(geometry::signedArea(hole));
    return area;
}

Rect2 sectionBounds(const ProfileOutline& outline) noexcept { return geometry::bounds(outline.outer); }

core::Result<void> validateProfileOutline(const ProfileOutline& outline) {
    if (auto r = geometry::validateContour(outline.outer); !r)
        return invalid("The outer contour of the section is invalid: " + r.error().message);
    if (geometry::signedArea(outline.outer) <= 0.0)
        return invalid("The outer contour of the section must be counter-clockwise.");
    for (std::size_t i = 0; i < outline.holes.size(); ++i) {
        const Contour& hole = outline.holes[i];
        const std::string name = "hole " + std::to_string(i + 1);
        if (auto r = geometry::validateContour(hole); !r)
            return invalid("The " + name + " of the section is invalid: " + r.error().message);
        if (contoursTouch(hole, outline.outer))
            return invalid("The " + name + " of the section touches or crosses the outer contour.");
        if (geometry::locatePoint(outline.outer, hole.vertices.front().point) != geometry::PointLocation::Inside)
            return invalid("The " + name + " of the section lies outside the outer contour.");
        for (std::size_t j = 0; j < i; ++j) {
            const Contour& other = outline.holes[j];
            if (contoursTouch(hole, other) ||
                geometry::locatePoint(other, hole.vertices.front().point) != geometry::PointLocation::Outside ||
                geometry::locatePoint(hole, other.vertices.front().point) != geometry::PointLocation::Outside)
                return invalid("The " + name + " of the section overlaps hole " + std::to_string(j + 1) + ".");
        }
    }
    return {};
}

core::Result<void> validateProfileSection(const ProfileSection& section) {
    if (section.id.empty()) return invalid("A profile section has an empty id.");
    const std::string who = "Profile section \"" + section.id.str() + "\"";
    if (section.name.empty()) return invalid(who + " has no name.", section.id.str());
    if (!std::isfinite(section.stockLength) || section.stockLength < 0.0)
        return invalid(who + ": the stock length must be 0 (unknown) or positive, got " + mm(section.stockLength) + " mm.",
                       section.id.str());
    if (!std::isfinite(section.pricePerMetre) || section.pricePerMetre < 0.0)
        return invalid(who + ": the price per metre must be 0 (unknown) or positive.", section.id.str());
    if (auto r = validateProfileOutline(section.outline); !r)
        return invalid(who + ": " + r.error().message, section.id.str());
    return {};
}

double endCutSetback(const ProfileEndCut& cut, const Rect2& bounds, Vec2 p) noexcept {
    if (cut.angle == 0.0) return 0.0;
    const bool across = cut.plane == MitrePlane::Width;
    const double s = across ? p.x : p.y;
    const double lo = across ? bounds.min.x : bounds.min.y;
    const double hi = across ? bounds.max.x : bounds.max.y;
    const double distance = cut.angle > 0.0 ? s - lo : hi - s;
    return std::tan(core::degToRad(std::fabs(cut.angle))) * std::max(0.0, distance);
}

double profileStartX(const ProfilePart& part, Vec2 p) noexcept {
    return endCutSetback(part.startCut, sectionBounds(part.outline), p);
}

double profileEndX(const ProfilePart& part, Vec2 p) noexcept {
    return part.length - endCutSetback(part.endCut, sectionBounds(part.outline), p);
}

double profileShortLength(const ProfilePart& part) noexcept {
    const Rect2 b = sectionBounds(part.outline);
    double shortest = part.length;
    // Both cut surfaces are affine in (u, v): the extremes lie at the corners of the bounds.
    for (const Vec2 corner : {b.min, Vec2{b.max.x, b.min.y}, b.max, Vec2{b.min.x, b.max.y}})
        shortest = std::min(shortest, profileEndX(part, corner) - profileStartX(part, corner));
    return shortest;
}

core::Result<void> validateProfilePart(const ProfilePart& part) {
    if (part.id.empty()) return invalid("A profile part has an empty id.");
    const std::string who = "Profile \"" + part.id.str() + "\"";
    if (!positive(part.length))
        return invalid(who + ": the length must be a positive number of mm, got " + mm(part.length) + ".", part.id.str());
    for (const auto* cut : {&part.startCut, &part.endCut}) {
        const char* end = cut == &part.startCut ? "start" : "end";
        if (!std::isfinite(cut->angle) || std::fabs(cut->angle) > kMaxMitreAngle)
            return invalid(who + ": the " + std::string(end) + " mitre angle must be between -" + mm(kMaxMitreAngle) +
                               " and " + mm(kMaxMitreAngle) + " degrees, got " + mm(cut->angle) + ".",
                           part.id.str());
    }
    if (auto r = validateProfileOutline(part.outline); !r) return invalid(who + ": " + r.error().message, part.id.str());
    if (!part.placement.isRigid())
        return invalid(who + ": the placement is not a proper rotation plus translation.", part.id.str());
    const double shortest = profileShortLength(part);
    if (!(shortest > core::kLengthEps))
        return invalid(who + ": the end mitres meet inside the profile (short-point length " + mm(shortest) +
                           " mm of " + mm(part.length) + " mm); make it longer or reduce the angles.",
                       part.id.str());
    return {};
}

// ----------------------------------------------------------------- builders

core::Result<ProfileOutline> rectangleBarOutline(double width, double height) {
    if (!positive(width) || !positive(height))
        return invalid("A rectangle bar needs a positive width and height, got " + mm(width) + " x " + mm(height) + " mm.");
    return ProfileOutline{geometry::rectangleContour(width, height), {}};
}

core::Result<ProfileOutline> rectangularTubeOutline(double width, double height, double wall) {
    if (!positive(width) || !positive(height) || !positive(wall))
        return invalid("A rectangular tube needs a positive width, height and wall, got " + mm(width) + " x " +
                       mm(height) + " mm, wall " + mm(wall) + " mm.");
    if (!(2.0 * wall < width) || !(2.0 * wall < height))
        return invalid("The wall of " + mm(wall) + " mm does not fit a " + mm(width) + " x " + mm(height) + " mm tube.");
    ProfileOutline o{geometry::rectangleContour(width, height), {}};
    o.holes.push_back(geometry::translated(geometry::rectangleContour(width - 2.0 * wall, height - 2.0 * wall), {wall, wall}));
    return o;
}

core::Result<ProfileOutline> roundTubeOutline(double diameter, double wall) {
    if (!positive(diameter) || !std::isfinite(wall) || wall < 0.0)
        return invalid("A round tube needs a positive diameter and a wall >= 0, got d " + mm(diameter) + " mm, wall " +
                       mm(wall) + " mm.");
    const double r = diameter / 2.0;
    if (!(2.0 * wall < diameter))
        return invalid("The wall of " + mm(wall) + " mm does not fit a tube of " + mm(diameter) + " mm diameter.");
    ProfileOutline o{geometry::circleContour({r, r}, r), {}};
    if (wall > 0.0) o.holes.push_back(geometry::circleContour({r, r}, r - wall));
    return o;
}

core::Result<ProfileOutline> angleOutline(double legU, double legV, double thickness) {
    if (!positive(legU) || !positive(legV) || !positive(thickness))
        return invalid("An angle needs positive legs and thickness, got " + mm(legU) + " x " + mm(legV) + " x " +
                       mm(thickness) + " mm.");
    if (!(thickness < legU) || !(thickness < legV))
        return invalid("An angle of " + mm(legU) + " x " + mm(legV) + " mm cannot be " + mm(thickness) + " mm thick.");
    return ProfileOutline{polygonContour({{0, 0}, {legU, 0}, {legU, thickness}, {thickness, thickness}, {thickness, legV}, {0, legV}}),
                          {}};
}

core::Result<ProfileOutline> quarterRoundOutline(double radius) {
    if (!positive(radius)) return invalid("A quarter round needs a positive radius, got " + mm(radius) + " mm.");
    Contour c;
    c.vertices.push_back({{0, 0}, 0.0});
    c.vertices.push_back({{radius, 0}, std::tan(core::kPi / 8.0)}); // 90 degrees counter-clockwise
    c.vertices.push_back({{0, radius}, 0.0});
    return ProfileOutline{std::move(c), {}};
}

core::Result<ProfileOutline> coveCorniceOutline(double projection, double height, double thickness) {
    if (!positive(projection) || !positive(height) || !positive(thickness))
        return invalid("A cornice needs a positive projection, height and back thickness, got " + mm(projection) + ", " +
                       mm(height) + " and " + mm(thickness) + " mm.");
    const double r = projection - thickness;
    if (!(r > core::kLengthEps))
        return invalid("The back of " + mm(thickness) + " mm leaves no cove in a projection of " + mm(projection) + " mm.");
    if (!(height > r + core::kLengthEps))
        return invalid("A cornice with a cove of radius " + mm(r) + " mm must be higher than that, got " + mm(height) +
                       " mm.");
    Contour c;
    c.vertices.push_back({{0, 0}, 0.0});
    c.vertices.push_back({{thickness, 0}, -std::tan(core::kPi / 8.0)}); // concave 90-degree cove, centre (projection, 0)
    c.vertices.push_back({{projection, r}, 0.0});
    c.vertices.push_back({{projection, height}, 0.0});
    c.vertices.push_back({{0, height}, 0.0});
    return ProfileOutline{std::move(c), {}};
}

std::vector<ProfileSection> builtinProfileSections() {
    std::vector<ProfileSection> out;
    out.push_back(generic("prof.generic.bar40x20", "Rectangle bar 40 x 20 (generic)", "Generic", 6000.0,
                          rectangleBarOutline(40, 20).value()));
    out.push_back(generic("prof.generic.tube_sq20x2", "Square tube 20 x 20 x 2 (generic)", "Steel (generic)", 6000.0,
                          rectangularTubeOutline(20, 20, 2).value()));
    out.push_back(generic("prof.generic.tube_round25x2", "Round tube 25 x 2 (generic)", "Steel (generic)", 6000.0,
                          roundTubeOutline(25, 2).value()));
    out.push_back(generic("prof.generic.angle30x30x3", "Angle 30 x 30 x 3 (generic)", "Aluminium (generic)", 6000.0,
                          angleOutline(30, 30, 3).value()));
    out.push_back(generic("prof.generic.quarter_round20", "Quarter round R20 (generic)", "Wood (generic)", 2700.0,
                          quarterRoundOutline(20).value()));
    out.push_back(generic("prof.generic.cornice60", "Cove cornice 60 x 60 (generic)", "Wood (generic)", 2700.0,
                          coveCorniceOutline(60, 60, 15).value()));
    return out;
}

const char* toString(MitrePlane p) noexcept {
    switch (p) {
    case MitrePlane::Width: return "width";
    case MitrePlane::Height: return "height";
    }
    return "unknown";
}

} // namespace fos::domain
