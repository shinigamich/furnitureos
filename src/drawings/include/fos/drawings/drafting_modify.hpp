// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/drawings/drafting_render.hpp"

#include <string>
#include <vector>

/// Modify commands of 2D drafting (Drawing Studio), as found in every 2D CAD program and in
/// bCAD: offset, trim, extend, fillet, chamfer and explode. They are pure functions on a
/// DraftDocument plus the render of the sheet being edited (the render supplies the resolved
/// positions of anchored points and the cutting edges: user geometry AND model view geometry).
///
/// GEOMETRY: lines, open and closed polylines, circles and arcs take part. Every changed point is
/// stored at its new paper position WITHOUT an anchor (it no longer coincides with a model
/// point); points that do not move keep their anchors. New entities get ids nextId(doc, "e")
/// and the style of the entity they come from. Texts, leaders, hatches and dimensions are not
/// modified and are never cutting edges.
///
/// All functions leave `doc` untouched when they fail (InvalidArgument with an English message
/// suitable for the status line, NotFound for an unknown sheet or entity).
namespace fos::drawings {

/// What a modify command did (entity ids of the sheet).
struct ModifyResult {
    std::vector<std::string> changed; ///< Existing entities whose geometry changed.
    std::vector<std::string> added;   ///< New entities (appended to the sheet in this order).
    std::vector<std::string> removed; ///< Entities deleted.
};

/// OFFSET: a copy of a line, polyline, circle or arc at `distance` paper mm (> 0) on the side of
/// `sidePoint`. Lines move along their normal; circles and arcs change their radius (a circle
/// offset inwards past its centre fails); polylines offset every segment and join neighbours
/// at the intersection of the offset segments (mitre; parallel neighbours keep the offset
/// vertex). The side of a polyline is taken at its segment nearest to `sidePoint`.
core::Result<ModifyResult> offsetEntity(DraftDocument& doc, std::size_t sheetIndex, const DraftSheetRender& render,
                                        const std::string& entityId, double distance, Vec2 sidePoint);

/// TRIM: removes the piece of a line, polyline, circle or arc that contains `pick` (paper mm, a
/// point on or near the entity) and is bounded by its nearest intersections with the cutting
/// edges (all other user geometry and the model views of the sheet). A piece that runs to a
/// free end is removed up to that end. A line or open polyline cut in the middle becomes two
/// entities; a circle becomes an arc; a closed polyline becomes one open polyline. Fails when
/// nothing crosses the entity (a circle or closed polyline needs two crossings).
core::Result<ModifyResult> trimEntity(DraftDocument& doc, std::size_t sheetIndex, const DraftSheetRender& render,
                                      const std::string& entityId, Vec2 pick);

/// EXTEND: lengthens the end of a line, arc or open polyline nearest to `pick` up to the nearest
/// cutting edge it meets (a line or polyline end segment along its direction, an arc along its
/// circle). Fails when nothing lies in that direction.
core::Result<ModifyResult> extendEntity(DraftDocument& doc, std::size_t sheetIndex, const DraftSheetRender& render,
                                        const std::string& entityId, Vec2 pick);

/// FILLET: joins two non-parallel lines with a tangent arc of `radius` paper mm (>= 0; 0 makes a
/// sharp corner). Each line keeps the part on the side of its pick point, seen from the
/// intersection of the two (infinite) lines, and is trimmed or extended to the tangent point.
/// Fails for parallel lines, the same entity twice, non-line entities, or a radius that does
/// not fit on the kept parts.
core::Result<ModifyResult> filletLines(DraftDocument& doc, std::size_t sheetIndex, const DraftSheetRender& render,
                                       const std::string& lineA, Vec2 pickA, const std::string& lineB, Vec2 pickB,
                                       double radius);

/// CHAMFER: like filletLines() but joins the lines with a straight bevel that starts `distanceA`
/// paper mm from the corner on line A and `distanceB` on line B (both > 0).
core::Result<ModifyResult> chamferLines(DraftDocument& doc, std::size_t sheetIndex, const DraftSheetRender& render,
                                        const std::string& lineA, Vec2 pickA, const std::string& lineB, Vec2 pickB,
                                        double distanceA, double distanceB);

/// EXPLODE: a polyline becomes one line per segment (the polyline is removed, the lines keep
/// its anchors and style). Fails for other entity kinds.
core::Result<ModifyResult> explodeEntity(DraftDocument& doc, std::size_t sheetIndex, const DraftSheetRender& render,
                                         const std::string& entityId);

} // namespace fos::drawings
