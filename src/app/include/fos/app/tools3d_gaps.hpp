// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Gap dimensions and oriented panels of the 3D view (bCAD / Bazis way of thinking: "shelf 320
/// from the bottom", "horizontal panel in this cavity"). Widget-free.
///
/// Frame and units: PROJECT frame (X right, Y depth away from the front, Z up), mm. Everything
/// is computed on the axis-aligned boxes of the generated parts (tools3d_snap.hpp SnapBox), so a
/// part rotated by a non-quarter angle counts with its enclosing box (a heuristic, stated here).
///
/// * Gap dimensions: from a free panel's box to the NEAREST part box of another item on each
///   side (-X, +X, -Y, +Y, -Z, +Z) whose projection overlaps the panel's on the two other axes.
///   Typing a gap moves the panel along that axis so the gap becomes the typed value (ONE undo
///   step, translateItemsCommand), refused when the move would run into a part on the far side.
/// * Oriented panels: the free space (cavity) around a point, bounded on each axis by the
///   nearest part boxes that contain the point's projection; a horizontal / vertical side /
///   frontal panel fills it on its two in-plane axes and sits along its thickness axis at an
///   offset from a base (minimum, centre or maximum of the cavity).
#include "fos/app/tools3d_edit.hpp"
#include "fos/app/tools3d_snap.hpp"

#include <QString>

#include <optional>
#include <string>
#include <vector>

namespace fos::app {

// --- gap dimensions ---------------------------------------------------------------------------

/// One clear distance from a panel to its nearest neighbour on one side.
struct GapDimension {
    std::string itemId;       ///< The panel item the gap belongs to.
    Axis axis = Axis::X;      ///< Axis of the gap.
    bool positive = true;     ///< Neighbour on the +axis side of the panel (else -axis).
    double gap = 0;           ///< Clear distance, mm (> 0).
    geometry::Vec3 from;      ///< Dimension line start: on the panel face (centre of the overlap).
    geometry::Vec3 to;        ///< Dimension line end: on the neighbour face (same other coords).
    std::string neighbourPartId;
    std::string neighbourItemId;
};

/// Gaps below this are "touching" and get no dimension, mm.
inline constexpr double kMinGapDimension = 0.05;

/// Gap dimensions of item `itemId` (its parts' union box) to the part boxes of OTHER items, in
/// the order -X, +X, -Y, +Y, -Z, +Z (sides without a neighbour, or with a touching one, are
/// left out). A neighbour must overlap the panel by more than kMinGapDimension on both other
/// axes and lie entirely on that side (its near face at or beyond the panel face). Empty when
/// the item has no generated geometry.
std::vector<GapDimension> gapDimensions(const project::Resolved& resolved, const std::string& itemId);

/// ONE command moving the gap's item along the gap axis so the gap becomes `newGap`
/// (translateItemsCommand: delta = (gap - newGap) towards the neighbour). InvalidArgument for a
/// negative / non-finite value and when moving away would make the item overlap the nearest part
/// on the far side (the message names that part and the free distance); NotFound for an item
/// without geometry.
core::Result<project::Command> gapMoveCommand(const project::Project& project, const project::Resolved& resolved,
                                              const GapDimension& gap, double newGap);

/// Short translated caption of a gap ("Gap −Z", "Gap +X").
QString gapCaption(const GapDimension& gap);

// --- oriented panels ----------------------------------------------------------------------------

/// Base of the offset along the panel's thickness axis (Space cycles it in the tools).
enum class PanelBase { Min, Centre, Max };

/// Min -> Centre -> Max -> Min.
PanelBase nextPanelBase(PanelBase base) noexcept;

/// Translated base name for the thickness axis: Z bottom / centre / top, X left / centre /
/// right, Y front / centre / back.
QString panelBaseText(PanelBase base, Axis thicknessAxis);

/// Thickness axis of an orientation: Horizontal Z, VerticalSide X, VerticalFront Y.
Axis panelThicknessAxis(furniture::PanelOrientation orientation) noexcept;

/// Free space around `point` among `boxes`. Per axis a, the bounds are the nearest box faces
/// below / above point[a] among the boxes whose range contains the point on the two other axes.
/// A side with no such box (e.g. the open front of a carcass) takes the minimum / maximum along
/// a of the boxes that bound the other axes (the carcass envelope: a heuristic). InvalidArgument
/// when the point lies inside a box, or a side stays open (the message names the side).
core::Result<geometry::Aabb> cavityAt(const std::vector<SnapBox>& boxes, geometry::Vec3 point);

/// A free-space point along a ray and the cavity around it.
struct RayCavity {
    geometry::Aabb cavity;
    geometry::Vec3 point; ///< The first point along the ray inside `cavity`.
};

/// The first closed cavity (cavityAt) the ray passes through inside the union box of `boxes`:
/// for pointing into a carcass where no inner face is under the cursor (looking straight into
/// the open front, or through a panel). Samples the ray every `step` mm (at most 2000 samples)
/// from where it enters the union box; points inside a box or in open space are skipped.
/// nullopt when no sample lies in a closed cavity.
std::optional<RayCavity> cavityAlongRay(const std::vector<SnapBox>& boxes, const geometry::Ray3& ray,
                                        double step = 5);

/// A point just off a picked face, in the free space in front of it (offset `clearance` mm
/// along the outward normal), for cavityAt().
geometry::Vec3 pointInFrontOf(const PickedFace& face, geometry::Vec3 hit, double clearance = 0.5);

/// The offset from `base` that puts the panel's base point (its min face, centre or max face
/// along the thickness axis) at `cursor` (coordinate along the thickness axis), rounded to
/// `step` (<= 0: no rounding) and clamped so a panel of `thickness` stays inside the cavity.
/// Min: cursor - lo; Centre: cursor - (lo + hi) / 2; Max: hi - cursor.
double offsetFromCursor(const geometry::Aabb& cavity, Axis thicknessAxis, PanelBase base, double cursor,
                        double thickness, double step);

/// Panel of `orientation` filling `cavity` on its two in-plane axes (length / width by
/// orientation as planRectanglePanel), along the thickness axis [lo, hi] at
///   Min:    min = lo + offset
///   Centre: min = (lo + hi) / 2 + offset - thickness / 2
///   Max:    min = hi - offset - thickness.
/// Thickness = material thickness. Errors: unknown material (NotFound), non-finite offset, a
/// side < 1 mm, or a panel that does not fit along the thickness axis (InvalidArgument naming the
/// numbers).
core::Result<RectanglePanel> planOrientedPanel(const project::Project& project, const geometry::Aabb& cavity,
                                               furniture::PanelOrientation orientation, PanelBase base, double offset,
                                               const std::string& materialId);

/// Material for a typed thickness: `preferredId` when its thickness matches (within 0.01 mm),
/// else the first library material (library order) of that thickness. NotFound naming the
/// thickness when there is none; InvalidArgument for a value <= 0.
core::Result<std::string> materialForThickness(const project::Project& project, const std::string& preferredId,
                                               double thickness);

/// Adds the panel (id nextItemId(project, "panel"), label "Add panel {0}", ONE undo step) and
/// selects it. Returns the new item id.
core::Result<std::string> applyOrientedPanel(Session& session, const RectanglePanel& panel);

} // namespace fos::app
