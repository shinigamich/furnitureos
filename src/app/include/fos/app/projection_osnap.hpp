// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// bCAD / AutoCAD style precision input for the Projections view (widget-free core): object snaps
/// (endpoint, midpoint, centre, nearest, intersection, perpendicular, tracking), typed coordinate
/// input (`x,y`, `@dx,dy`, `@dist<angle`, a bare distance) and the clear distances to the
/// neighbouring parts shown as live dimensions while moving.
///
/// Object snaps are an ADDITION to snapPointInView (projection_edit.hpp), which snaps to the
/// edge / centre LINES of the parts and to the grid: objectSnap returns real POINTS (corners,
/// midpoints, intersections ...) the way bCAD's object-snap menu does. All coordinates are view
/// coordinates (u, v), mm. Nothing here mutates a project.
#include "fos/app/projection_edit.hpp"
#include "fos/core/result.hpp"
#include "fos/geometry/vec.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fos::app {

// --- object snaps --------------------------------------------------------------------------------

/// What an object snap found.
enum class OsnapKind {
    Corner,         ///< Endpoint: a corner of a part's view rect.
    Intersection,   ///< Crossing of a vertical and a horizontal edge of two different parts (edge extensions included).
    Midpoint,       ///< Middle of an edge.
    Centre,         ///< Centre of a part's view rect.
    Perpendicular,  ///< Foot of the perpendicular from the last point on an edge (needs `lastPoint`).
    Nearest,        ///< Nearest point on an edge.
    Tracking,       ///< The cursor projected on the horizontal / vertical line through the last point.
};

/// Bit set of enabled object snaps.
enum class OsnapMode : unsigned {
    Corner = 1u << 0,
    Midpoint = 1u << 1,
    Centre = 1u << 2,
    Nearest = 1u << 3,
    Intersection = 1u << 4,
    Perpendicular = 1u << 5,
    Tracking = 1u << 6,
};

/// A set of OsnapMode flags. Default: Corner, Midpoint, Centre, Intersection (the bCAD defaults;
/// Nearest, Perpendicular and Tracking are opt-in because they would otherwise catch every cursor
/// position near an edge).
struct OsnapModes {
    unsigned bits = static_cast<unsigned>(OsnapMode::Corner) | static_cast<unsigned>(OsnapMode::Midpoint) |
                    static_cast<unsigned>(OsnapMode::Centre) | static_cast<unsigned>(OsnapMode::Intersection);
    constexpr bool has(OsnapMode m) const noexcept { return (bits & static_cast<unsigned>(m)) != 0; }
    constexpr OsnapModes& set(OsnapMode m, bool on = true) noexcept {
        if (on) bits |= static_cast<unsigned>(m);
        else bits &= ~static_cast<unsigned>(m);
        return *this;
    }
    static constexpr OsnapModes none() noexcept { return OsnapModes{0}; }
    static constexpr OsnapModes all() noexcept { return OsnapModes{0x7Fu}; }
};

/// The snap point found by objectSnap.
struct ObjectSnap {
    geometry::Vec2 point;        ///< The snapped view point, mm.
    OsnapKind kind = OsnapKind::Corner;
    double distance = 0;         ///< Distance from the cursor to `point`, mm.
    std::string itemId;          ///< Part the point belongs to (Intersection: the first of the two); empty for Tracking.
    std::string partId;
};

/// The best object snap within `tolerance` mm of `cursor`, or nullopt. Candidates come from the
/// view rectangles of `projection.parts` (parts of `excludeItemIds` ignored); shaped or
/// non-rectangular parts contribute their view rect only, never their contour. Only the modes in
/// `modes` are tried. Priority: Corner > Intersection > Midpoint > Centre > Perpendicular >
/// Nearest > Tracking; within a kind the point nearest to the cursor wins (ties: the nearer part,
/// i.e. later in Projection::parts). Intersection also accepts the extension of an edge up to
/// `tolerance` beyond its end. Perpendicular and Tracking need `lastPoint` (else they find
/// nothing): Perpendicular is the foot of the perpendicular from `lastPoint` on an edge (within
/// the edge, extended by `tolerance`); Tracking snaps the cursor onto the horizontal (v = last v)
/// or vertical (u = last u) line through `lastPoint`.
std::optional<ObjectSnap> objectSnap(const Projection& projection, geometry::Vec2 cursor, double tolerance,
                                     OsnapModes modes = {}, const std::vector<std::string>& excludeItemIds = {},
                                     std::optional<geometry::Vec2> lastPoint = std::nullopt);

// --- typed coordinate input ----------------------------------------------------------------------

/// How a typed coordinate was read.
enum class CoordinateKind {
    Absolute,  ///< `x,y` (or `x;y`).
    Relative,  ///< `@dx,dy`: offset from the last point.
    Polar,     ///< `@dist<angle` (from the last point) or `dist<angle` (from the origin).
    Distance,  ///< A single number: that far from the last point along the current drag direction.
};

struct CoordinateInput {
    geometry::Vec2 point;  ///< The resulting view point, mm.
    CoordinateKind kind = CoordinateKind::Absolute;
};

/// Parses what the user typed while a point is expected. Rules (spaces anywhere are ignored):
///  * `x,y` or `x;y`            absolute view point;
///  * `@dx,dy` or `@dx;dy`      relative to `lastPoint`;
///  * `@dist<angle`             polar from `lastPoint`; `dist<angle` is polar from the origin; the
///                              angle is in degrees, counter-clockwise from +u (0 = right,
///                              90 = up); a negative distance goes the opposite way;
///  * `dist`                    a single number: `dist` mm from `lastPoint` along `direction`
///                              (the current drag direction; refused when it is absent or zero).
/// Every number may be a simple expression: + - * / and parentheses (`600-18`, `2*300`, `(1200-4*18)/3`).
/// DECIMAL SEPARATOR. A point `.` is always a decimal point. A comma is a decimal comma only
/// when the text has no comma that could separate the pair: if the text contains `;`, the
/// semicolon is THE pair separator and commas are decimal commas (`12,5;3,5` = (12.5, 3.5));
/// without `;`, exactly one comma is the pair separator (`12,5` = x 12, y 5, never 12.5) and two
/// or more commas are refused as ambiguous. Inside `dist<angle` there is no pair, so a comma is
/// always decimal (`@12,5<30`). A lone decimal-comma distance must end with `;` (`12,5;`) to
/// tell it from the pair `12,5`; `12.5` needs nothing.
/// Errors (InvalidArgument) name the offending text.
core::Result<CoordinateInput> parseCoordinateInput(std::string_view text, geometry::Vec2 lastPoint,
                                                   std::optional<geometry::Vec2> direction = std::nullopt);

// --- live dimensions -----------------------------------------------------------------------------

/// The clear distance from a part to its nearest neighbour on one side.
struct NeighbourGap {
    double distance = 0;          ///< Clear distance, mm (0 when the parts touch).
    geometry::Vec2 from;          ///< Point on the part's edge (middle of the shared extent), view mm.
    geometry::Vec2 to;            ///< Point on the neighbour's edge.
    std::string itemId;           ///< The neighbour.
    std::string partId;
};

/// Distances around a part in a view; a side with no neighbour is nullopt.
struct GapsAround {
    std::optional<NeighbourGap> left, right, below, above;
};

/// Gaps around `itemOrPartId`: a part id selects that part's rect; otherwise an item id selects
/// the union of the item's part rects (its own parts are never neighbours). A neighbour on the
/// left lies entirely at u <= the rect's min u and overlaps its v range by more than 0.01 mm
/// (likewise for the other sides); the nearest wins. Depth is ignored (it is a 2D picture).
/// InvalidArgument when no part of the projection matches.
core::Result<GapsAround> gapsAround(const Projection& projection, const std::string& itemOrPartId);

} // namespace fos::app
