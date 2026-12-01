// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/drawings/drafting_render.hpp"

#include <optional>
#include <string>
#include <vector>

/// Object snapping and picking on a rendered drafting sheet (paper mm).
namespace fos::drawings {

enum class SnapKind { Endpoint, Midpoint, Center, Quadrant, Intersection, Perpendicular };
const char* toString(SnapKind k) noexcept;

struct SnapOptions {
    bool endpoints = true;
    bool midpoints = true;
    bool centers = true;
    bool quadrants = true;
    bool intersections = true;
    bool perpendicular = true; ///< Needs `from` in snapPoint().
    bool viewGeometry = true;  ///< Model view edges, circles, arcs.
    bool userGeometry = true;  ///< User lines, polylines, circles, arcs.
    double tolerance = 2.0;    ///< Paper mm (> 0).
};

struct SnapResult {
    Vec2 point;
    SnapKind kind = SnapKind::Endpoint;
    double distance = 0; ///< From the cursor, paper mm.
    /// Set when the point lies on model geometry of a view (anchorAt()) or is an anchored end
    /// point of user geometry: storing it makes the user point follow the model.
    std::optional<DraftAnchor> anchor;
    std::string viewId, partId, entityId;
};

/// The best snap point within `tolerance` of `cursor`: the nearest candidate; at equal
/// distance (1e-9) the order Endpoint, Intersection, Center, Midpoint, Quadrant, Perpendicular.
/// Candidates: segment end points and midpoints, circle / arc centres, circle quadrants
/// (0/90/180/270 deg, on arcs only within their sweep), arc end points, intersections of
/// two segments near the cursor, and the foot of the perpendicular from `from` onto a segment
/// near the cursor. Intersections and perpendicular feet are anchored to the part of the first
/// segment involved. nullopt when nothing is in reach.
std::optional<SnapResult> snapPoint(const DraftSheetRender& render, Vec2 cursor, const SnapOptions& options,
                                    std::optional<Vec2> from = std::nullopt);

/// Id of the user entity whose primitives pass closest to `paper`, within `tolerance`
/// paper mm (texts: inside their box widened by the tolerance); empty when none. Entities on
/// hidden layers are not picked.
std::string entityAt(const DraftSheetRender& render, Vec2 paper, double tolerance = 1.5);
/// Ids of the user entities whose bounds lie completely inside `box` (document order).
std::vector<std::string> entitiesInside(const DraftSheetRender& render, const Rect2& box);
/// Id of the placed view whose paper bounds contain `paper` (the smallest when several do).
std::string viewAt(const DraftSheetRender& render, Vec2 paper);

/// Distance from `p` to segment ab.
double distanceToSegment(Vec2 p, Vec2 a, Vec2 b) noexcept;

} // namespace fos::drawings
