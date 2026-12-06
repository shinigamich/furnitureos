// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Commands of the interactive 3D modelling tools (bCAD-style building from scratch in the 3D
/// view): faces under the cursor, Draw panel (rectangle on a plane), Panel between two faces,
/// Push/pull of a free panel face, Move / Copy with axis lock and typed distance, Rotate about a
/// picked pivot, box selection. Widget-free.
///
/// Frame and units: PROJECT frame, mm, degrees. Every tool action is ONE project::Command (one
/// undo step) built from the existing tools: panel_tools.hpp (planAddPanel / makePanelItem,
/// FillGap), resize.hpp (resizeCommand), edit_tools.hpp (translate / rotate / array / group).
/// Only faces whose normal is parallel to a project axis are supported (parts placed with
/// quarter-turn rotations); other faces are refused with a message.
#include "fos/app/edit_tools.hpp"
#include "fos/app/panel_tools.hpp"
#include "fos/app/resize.hpp"
#include "fos/geometry/ray.hpp"

#include <optional>
#include <string>
#include <vector>

namespace fos::app {

class Session;

/// An axis-aligned face of a generated part, in the project frame.
struct PickedFace {
    std::string partId;
    std::string itemId;
    Axis axis = Axis::Z;     ///< Axis of the outward normal.
    bool positive = true;    ///< Outward normal = +axis (else -axis).
    double offset = 0;       ///< Coordinate of the face plane along `axis`, mm.
    geometry::Aabb rect;     ///< The face rectangle (zero extent along `axis`).
    geometry::Aabb partBox;  ///< The whole part's box.
};

/// Face of part `partId` through (or nearest to) `point` (a pick hit on that part). nullopt when
/// the part does not exist in the resolved model or is not axis-aligned.
std::optional<PickedFace> faceAt(const project::Resolved& resolved, const std::string& partId, geometry::Vec3 point);

/// The two in-plane axes of a plane with normal `normal`: Z -> (X, Y), X -> (Y, Z), Y -> (X, Z).
std::pair<Axis, Axis> planeAxes(Axis normal);

/// Point where `ray` meets the axis plane {p : p[axis] = offset}; nullopt when parallel or behind.
std::optional<geometry::Vec3> intersectAxisPlane(const geometry::Ray3& ray, Axis axis, double offset);

// --- Draw panel ----------------------------------------------------------------------------

/// Drawing plane of the Draw panel tool: the panel's face lies in {p[axis] = offset}; the
/// thickness grows towards +axis when `growPositive` (away from the clicked face).
struct DrawPlane {
    Axis axis = Axis::Z;
    double offset = 0;
    bool growPositive = true;
};

/// Drawing plane on a picked face (grows away from the part = along the outward normal).
DrawPlane drawPlaneOnFace(const PickedFace& face);

/// A rectangle drawn on a plane turned into a panel request + plan.
struct RectanglePanel {
    AddPanelRequest request; ///< Orientation by plane normal (Z: Horizontal, X: VerticalSide, Y: VerticalFront).
    AddPanelPlan plan;       ///< minCorner / size in the project frame.
};

/// Panel covering the rectangle with opposite corners `a` and `b` (projected onto the plane) of
/// material `materialId` (thickness from the project library). The in-plane sizes map to
/// length / width by orientation: Horizontal length = X, width = Y; VerticalSide length = Z,
/// width = Y; VerticalFront length = X, width = Z. InvalidArgument when a side is < 1 mm;
/// material errors as planAddPanel.
core::Result<RectanglePanel> planRectanglePanel(const project::Project& project, const DrawPlane& plane,
                                                geometry::Vec3 a, geometry::Vec3 b, const std::string& materialId);

/// Second corner for typed sizes "u x v" from `anchor`: extends along the plane's two in-plane axes
/// (planeAxes order) in the directions of the current drag `current - anchor` (+ when 0).
geometry::Vec3 typedRectangleCorner(const DrawPlane& plane, geometry::Vec3 anchor, geometry::Vec3 current, double u,
                                    double v);

/// Adds the panel (item id nextItemId(project, "panel"), label "Draw panel {0}", ONE undo step)
/// and selects it. Returns the new item id.
core::Result<std::string> applyRectanglePanel(Session& session, const RectanglePanel& panel);

// --- Panel between two faces --------------------------------------------------------------

/// Add-panel request filling the gap between the items of two parallel faces (FillGap of
/// panel_tools.hpp; the gap is measured between the two ITEMS' boxes, so either face of each item
/// will do: from most views only one inner face is visible). Orientation: gap along X or Y ->
/// Horizontal (a shelf), along Z -> VerticalSide (a divider); `orientation` overrides it (must
/// not have its thickness along the gap). The panel's thickness position follows `click`
/// (centred on it, clamped into the overlap); within one material thickness of either end of the
/// overlap it is flush with that end, elsewhere the offset is rounded to `step` mm (<= 0: not
/// rounded). InvalidArgument: faces not parallel, on the same item, or the two items overlap
/// along the axis (no gap).
core::Result<AddPanelRequest> panelBetweenRequest(const project::Project& project, const project::Resolved& resolved,
                                                  const PickedFace& first, const PickedFace& second,
                                                  geometry::Vec3 click, const std::string& materialId,
                                                  std::optional<furniture::PanelOrientation> orientation = {},
                                                  double step = 0);

// --- Push / pull ---------------------------------------------------------------------------

/// What a push/pull drag on a face changes.
struct PushPullTarget {
    std::string itemId;
    ResizeAxis axis = ResizeAxis::X; ///< Assembly-frame axis of the parameter.
    bool negative = false;           ///< The face at the assembly-frame minimum.
    std::string parameter;           ///< "length" / "width".
    double value = 0;                ///< Current value, mm.
    geometry::Vec3 normal;           ///< Outward face normal, project frame (unit, axis-aligned).
};

/// Push/pull target of a face of a FREE PANEL. InvalidArgument: a cabinet part ("use the resize
/// handles"), the thickness faces (thickness comes from the material), unknown / non-generated item.
core::Result<PushPullTarget> pushPullTarget(const project::Project& project, const PickedFace& face);

/// ONE command setting the parameter to value + `distance` (mm along the outward normal; negative
/// = push in). A face at the assembly minimum keeps the opposite face fixed (placement moves),
/// including the bottom (-Z) face which resizeCommand itself refuses. InvalidArgument when the new
/// size is <= 0 or not finite.
core::Result<project::Command> pushPullCommand(const project::Project& project, const PushPullTarget& target,
                                               double distance);

// --- Move / copy / rotate -------------------------------------------------------------------

/// `delta` restricted to `lock` (other components 0); unchanged without a lock.
geometry::Vec3 constrainToAxis(geometry::Vec3 delta, std::optional<Axis> lock);

/// Exact typed move: |result| = |distance|. With a lock: along the axis, in the sign of the drag
/// component (+ when 0), negated for a negative distance. Without: along the drag direction.
/// InvalidArgument when there is no lock and the drag is (0, 0, 0).
core::Result<geometry::Vec3> typedMoveDelta(geometry::Vec3 dragDelta, std::optional<Axis> lock, double distance);

/// Move (`copy` false: translateItemsCommand) or copy (one translated copy of each item, built with
/// arrayItemsCommand(count 1), relabelled "Copy {0}" / "Copy {0} items") of `itemIds` by `delta`.
/// InvalidArgument for a zero delta.
core::Result<CopyPlan> moveOrCopyCommand(const project::Project& project, const std::vector<std::string>& itemIds,
                                         geometry::Vec3 delta, bool copy);

/// Executes moveOrCopyCommand; a copy selects the copies. Returns the ids now selected.
core::Result<std::vector<std::string>> applyMoveOrCopy(Session& session, const std::vector<std::string>& itemIds,
                                                       geometry::Vec3 delta, bool copy);

/// Rotation of `itemIds` by `degrees` about `axis` through `pivot`, or the centre of their union box
/// without a pivot (rotateItemsCommand + translation (I - R)(pivot - centre), one step).
core::Result<project::Command> rotateItemsAboutCommand(const project::Project& project,
                                                       const project::Resolved& resolved,
                                                       const std::vector<std::string>& itemIds, Axis axis,
                                                       double degrees, std::optional<geometry::Vec3> pivot);

// --- Box selection -------------------------------------------------------------------------

/// Screen-space box (logical pixels) of one generated part.
struct ScreenPartBox {
    std::string itemId;
    geometry::Vec2 min, max;
};

/// Items selected by a rubber band from `from` to `to` (pixels). Window mode (dragged left to
/// right): items with ALL their parts inside the band. Crossing mode (right to left): items with
/// any part touching it. Items in first-appearance order of `parts`.
std::vector<std::string> boxSelectItems(const std::vector<ScreenPartBox>& parts, geometry::Vec2 from,
                                        geometry::Vec2 to);

} // namespace fos::app
