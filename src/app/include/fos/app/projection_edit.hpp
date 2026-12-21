// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// bCAD-style 2D projection editor (widget-free core). The furniture maker works in the
/// orthographic views (front, back, left, right, top, bottom) where every generated part is a
/// rectangle (or its true contour when seen face-on). He selects a part, then one of its edges,
/// and drags or types the edge's new position: the part (free panel) or the cabinet resizes.
/// Parts / items can be moved, copied, mirrored and scaled in the view, new panels drawn as
/// rectangles, and everything snaps to the other parts' edges in the same view.
///
/// FRAMES AND UNITS. Model coordinates are the PROJECT frame (X right, Y depth away from the
/// front, Z up; ARCHITECTURE.md 4.2), mm. View coordinates (u, v) use exactly the bases of the
/// drawings module (fos/drawings/view.hpp viewBasis(), right x up = toViewer), applied to the
/// project frame:
///
///   view    u (right)   v (up)   depth (towards the viewer)
///   Front    +X          +Z        -Y        (front of the furniture at y = 0 faces the viewer)
///   Back     -X          +Z        +Y
///   Left     -Y          +Z        -X        (seen from the left: the front is on the right)
///   Right    +Y          +Z        +X
///   Top      +X          +Y        +Z        (front of the furniture at the bottom)
///   Bottom   +X          -Y        -Z
///
/// u = dot(p, right), v = dot(p, up), depth = dot(p, toViewer); a LARGER depth is NEARER to the
/// viewer. View coordinates are not shifted (the Left view of a cabinet at x = 0 spans u in
/// [-depth, 0]). Rectangles are the projections of the parts' axis-aligned boxes in the project
/// frame; a part placed with a non-quarter rotation is shown by its enclosing box and is
/// read-only (its edges do not lie along a model axis).
///
/// UNDO. Every function returning a project::Command (or CopyPlan) builds ONE command = ONE undo
/// step; execute it with Session::execute() (or applyItemsCommand / applyCopyPlan of
/// edit_tools.hpp). Nothing here mutates a project.
///
/// REUSE. Moves / copies / mirrors / deletes are edit_tools.hpp and tools3d_edit.hpp commands
/// (translateItemsCommand, moveOrCopyCommand, mirrorItemsCommand, removeItemsCommand), edge
/// moves are resize.hpp / tools3d_edit.hpp commands (resizeCommand, pushPullCommand), drawn
/// panels are tools3d_edit.hpp planRectanglePanel + panel_tools.hpp makePanelItem, snapping is
/// tools3d_snap.hpp snapMoveDelta / snapPlanePoint on the parts' boxes, gaps are tools3d_gaps.hpp.
/// DELETE needs no wrapper: removeItemsCommand(project, itemIds) of edit_tools.hpp.
///
/// ITEMS VS PARTS. Part-level operations (move, copy, mirror, scale, delete) act on whole ITEMS:
/// a free panel item is one part; selecting an internal part of a cabinet and moving it moves the
/// cabinet (a cabinet part has no free position of its own). Edge moves act on the edge's part
/// as described by its EdgeMapping.
#include "fos/app/edit_tools.hpp"
#include "fos/app/resize.hpp"
#include "fos/app/tools3d_edit.hpp"
#include "fos/app/tools3d_gaps.hpp"
#include "fos/app/tools3d_snap.hpp"
#include "fos/core/result.hpp"
#include "fos/drawings/view.hpp"
#include "fos/geometry/aabb.hpp"
#include "fos/geometry/polygon.hpp"
#include "fos/geometry/rect.hpp"
#include "fos/project/commands.hpp"
#include "fos/project/resolve.hpp"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace fos::app {

class Session;

// --- views and coordinate mapping ---------------------------------------------------------------

/// The six orthographic projection views (same orientation as drawings::ViewKind).
enum class ProjectionView { Front, Back, Left, Right, Top, Bottom };

/// All six views in menu order (Front, Back, Left, Right, Top, Bottom).
inline constexpr std::array<ProjectionView, 6> kProjectionViews{ProjectionView::Front, ProjectionView::Back,
                                                                ProjectionView::Left,  ProjectionView::Right,
                                                                ProjectionView::Top,   ProjectionView::Bottom};

/// The matching drawings view kind (identical bases).
drawings::ViewKind toViewKind(ProjectionView view) noexcept;
/// Lower-case id: "front", "back", "left", "right", "top", "bottom" (drawings::toString).
const char* toString(ProjectionView view) noexcept;

/// Which project axis each view direction runs along, with its sign (see the file table):
/// u = uSign * p[uAxis], v = vSign * p[vAxis], depth = depthSign * p[depthAxis].
struct ViewAxes {
    Axis uAxis = Axis::X;
    int uSign = 1;
    Axis vAxis = Axis::Z;
    int vSign = 1;
    Axis depthAxis = Axis::Y;
    int depthSign = -1;
};
ViewAxes viewAxes(ProjectionView view) noexcept;

/// (u, v) of a project point, mm.
geometry::Vec2 toView(ProjectionView view, geometry::Vec3 p) noexcept;
/// Depth of a project point (larger = nearer to the viewer), mm.
double viewDepth(ProjectionView view, geometry::Vec3 p) noexcept;
/// The project point with view coordinates (u, v) and `depth` (inverse of toView / viewDepth).
geometry::Vec3 fromView(ProjectionView view, geometry::Vec2 uv, double depth = 0) noexcept;
/// The project-frame translation of a view translation (du, dv) (depth component 0).
geometry::Vec3 viewDeltaToModel(ProjectionView view, geometry::Vec2 delta) noexcept;
/// The view rectangle (u, v) of a project-frame box (empty box -> empty rect).
geometry::Rect2 viewRect(ProjectionView view, const geometry::Aabb& box) noexcept;

// --- projected parts and edge model ---------------------------------------------------------------

/// Side of a rectangle in VIEW coordinates: Left = u min, Right = u max, Bottom = v min,
/// Top = v max. Left / Right edges are vertical lines (position = u), Bottom / Top horizontal
/// lines (position = v).
enum class ViewSide { Left = 0, Right = 1, Bottom = 2, Top = 3 };
inline constexpr std::array<ViewSide, 4> kViewSides{ViewSide::Left, ViewSide::Right, ViewSide::Bottom, ViewSide::Top};

/// True for Left / Right (a vertical edge whose position is a u coordinate).
constexpr bool isVertical(ViewSide side) noexcept { return side == ViewSide::Left || side == ViewSide::Right; }
/// +1 for Right / Top (moving the edge to larger coordinates grows the part), -1 for Left / Bottom.
constexpr int outwardSign(ViewSide side) noexcept { return side == ViewSide::Right || side == ViewSide::Top ? 1 : -1; }
/// The opposite side (Left <-> Right, Bottom <-> Top).
ViewSide oppositeSide(ViewSide side) noexcept;

/// What dragging one edge changes.
enum class EdgeEditKind {
    ReadOnly,          ///< Cannot be moved; `reason` says why.
    PanelSize,         ///< Free panel: sets its length or width (`parameter`).
    PanelThickness,    ///< Free panel: the board-face edge; changes the material to one of the new thickness.
    CabinetParameter,  ///< Cabinet: sets `parameter` (width / height / depth / plinth_height).
    /// Part of a cabinet with no parameter of its own (shelf end, side face, back, ...): moving it
    /// first converts the cabinet to free panels (explode.hpp), then moves the same edge of the
    /// panel that replaced the part, in ONE command (label kConvertAndResizeLabel). `reason`
    /// explains this; `value` is the part's size across the edge.
    ConvertCabinet,
};

/// Label template of the command that converts a cabinet to panels to move one of its parts'
/// edges ({0} = cabinet name, {1} = part name). The GUI recognises it to confirm the conversion.
inline constexpr const char* kConvertAndResizeLabel = "Convert {0} to panels and resize {1}";

/// How one edge maps to the model. Moving the edge outward by g mm (g = outwardSign(side) *
/// (newPosition - position)) sets the size to `value + g`. When the edge is on the minimum
/// side of the item's ASSEMBLY frame (`assemblyNegative`), the item placement also moves by -g
/// along that assembly axis, so the OPPOSITE edge stays where it is.
struct EdgeMapping {
    EdgeEditKind kind = EdgeEditKind::ReadOnly;
    /// Parameter name: "length" / "width" (PanelSize), "thickness" (PanelThickness: the material
    /// thickness, not a parameter), "width" / "height" / "depth" / "plinth_height" (CabinetParameter).
    std::string parameter;
    ResizeAxis assemblyAxis = ResizeAxis::X;  ///< Assembly-frame axis the edge's outward normal runs along.
    bool assemblyNegative = false;            ///< Outward normal = -assemblyAxis.
    double value = 0;                         ///< Current size / parameter value, mm.
    std::string reason;                       ///< ReadOnly: translated-ready English explanation.
    bool editable() const noexcept { return kind != EdgeEditKind::ReadOnly; }
};

/// One edge of a projected part (or of a cabinet outline) in a view.
struct ProjectionEdge {
    ProjectionView view = ProjectionView::Front;
    std::string itemId;
    std::string partId;        ///< Empty for the cabinet outline (ProjectedOutline).
    ViewSide side = ViewSide::Left;
    double position = 0;       ///< u (vertical edge) or v (horizontal edge), mm.
    double extentMin = 0;      ///< Extent along the edge: v range (vertical) or u range (horizontal), mm.
    double extentMax = 0;
    double opposite = 0;       ///< Position of the opposite edge of the same rectangle, mm.
    EdgeMapping mapping;
    /// Edge endpoints in view coordinates.
    geometry::Vec2 start() const noexcept;
    geometry::Vec2 end() const noexcept;
};

/// A generated part seen in a view.
struct ProjectedPart {
    std::string itemId;
    std::string partId;
    std::string name;                     ///< Part name.
    domain::PartRole role = domain::PartRole::Generic;
    bool cabinetPart = false;             ///< Part of a cabinet item (else of a free panel item).
    geometry::Rect2 rect;                 ///< View rectangle of the part's box, mm.
    /// True outline in view coordinates when the part is shaped (contour) and seen face-on
    /// (tessellated with 0.5 mm chord tolerance); empty otherwise (draw `rect`).
    geometry::Polygon2 contour;
    double depthNear = 0;                 ///< Largest depth of the part (nearest the viewer), mm.
    double depthFar = 0;                  ///< Smallest depth, mm.
    drawings::PanelAspect aspect = drawings::PanelAspect::FaceOn;  ///< How the board is seen.
    bool axisAligned = true;              ///< Placement is a quarter-turn rotation (else all edges read-only).
    std::array<ProjectionEdge, 4> edges;  ///< Indexed by ViewSide.
    const ProjectionEdge& edge(ViewSide side) const noexcept { return edges[static_cast<std::size_t>(side)]; }
};

/// The nominal envelope of a cabinet ([0,width] x [0,depth] x [0,height] of its assembly frame,
/// resize.hpp) seen in a view: its edges set the cabinet's width / height / depth.
struct ProjectedOutline {
    std::string itemId;
    std::string name;                     ///< Item name.
    geometry::Rect2 rect;
    double depthNear = 0, depthFar = 0;
    std::array<ProjectionEdge, 4> edges;  ///< Indexed by ViewSide; partId empty.
    const ProjectionEdge& edge(ViewSide side) const noexcept { return edges[static_cast<std::size_t>(side)]; }
};

/// Everything visible in one view.
struct Projection {
    ProjectionView view = ProjectionView::Front;
    /// Every generated part (hardware excluded), sorted FAR TO NEAR: by depthNear ascending, ties
    /// by depthFar ascending, then model order. Draw in this order; the LAST part under the cursor
    /// is the visible one.
    std::vector<ProjectedPart> parts;
    std::vector<ProjectedOutline> outlines;  ///< One per generated cabinet, project order.
    geometry::Rect2 bounds;                  ///< Union of all part rects (empty when no parts).
    const ProjectedPart* findPart(const std::string& partId) const noexcept;
    const ProjectedOutline* findOutline(const std::string& itemId) const noexcept;
};

/// Projects every generated item of `resolved` into `view`. Edge mappings:
/// * free panel, axis-aligned: an edge whose outward normal runs along the panel's length /
///   width axis -> PanelSize ("length" / "width", resize.hpp resizeParameter); along its thickness
///   axis -> PanelThickness (value = material thickness);
/// * cabinet outline: X -> "width", Y -> "depth", Z -> "height" (CabinetParameter);
/// * cabinet part: an edge lying on the cabinet outline edge of the same side (within 0.01 mm)
///   maps like that outline edge; the top edge of a Plinth part at z = plinth_height (assembly
///   frame) -> "plinth_height"; every other edge -> ConvertCabinet (moving it converts the
///   cabinet to panels first);
/// * any part not placed square to the project axes: ReadOnly.
Projection projectParts(const project::Project& project, const project::Resolved& resolved, ProjectionView view);
/// Same for the session; empty projection (view set) when the session has no resolved model.
Projection projectParts(const Session& session, ProjectionView view);

// --- hit testing ----------------------------------------------------------------------------------

enum class HitKind { None, Part, Edge, Corner, Outline };

/// What lies under the cursor.
struct ProjectionHit {
    HitKind kind = HitKind::None;
    std::string itemId;
    std::string partId;                 ///< Empty for Outline hits and for edges of an outline.
    bool onOutline = false;             ///< The edge / corner belongs to the cabinet outline.
    std::optional<ProjectionEdge> edge; ///< Edge and Corner hits: the nearest edge.
    std::optional<ProjectionEdge> edge2;///< Corner hits: the other (perpendicular) edge.
    geometry::Vec2 corner;              ///< Corner hits: the corner point.
};

/// What to test first (the current selection), so the selected part's edges win over parts
/// lying in front of it.
struct HitPreference {
    std::string itemId;
    std::string partId;  ///< Empty with a cabinet `itemId`: the cabinet OUTLINE is preferred.
};

/// Hit test at `point` (view mm) with `tolerance` mm (the GUI passes pick pixels / pixels per mm).
/// Order: (1) the preferred part (or preferred cabinet outline); (2) parts NEAR TO FAR (reverse of
/// Projection::parts); (3) cabinet outlines in reverse project order. The first candidate whose
/// rect inflated by `tolerance` contains the point decides: within `tolerance` of a vertical AND
/// a horizontal edge -> Corner; of one or more edges -> Edge (the nearest; ties: Left, Right,
/// Bottom, Top); else Part (an outline: Outline). A shaped face-on part is hit inside its contour
/// or near its rect edges. Nothing -> None.
ProjectionHit hitTest(const Projection& projection, geometry::Vec2 point, double tolerance,
                      const HitPreference& prefer = {});

// --- edge moves --------------------------------------------------------------------------------

/// ONE command moving `edge` to `newPosition` (view mm; u for vertical, v for horizontal edges),
/// keeping the opposite edge fixed (see EdgeMapping):
/// * PanelSize / CabinetParameter: resize.hpp / tools3d_edit.hpp pushPullCommand (also from the
///   bottom face: the placement moves down by the change);
/// * PanelThickness: DECISION: a panel's thickness is its material's. Moving a board-face edge
///   switches the panel to a library material of the new thickness (tools3d_gaps.hpp
///   materialForThickness: the current material if it matches, else the first of that
///   thickness) with commands::setPanel, plus the placement shift on an assembly-minimum side.
///   When the library has no such material, a copy of the panel's material with the new
///   thickness is added to the project library in the same command (id "<id>-<t>mm", name
///   "<name> (<t> mm)", price cleared because the board's price is not known; an existing
///   entry with that id and thickness is reused). To move a board without resizing it, use
///   moveInViewCommand;
/// * ConvertCabinet: commands::explodeToPanels of the cabinet, then this move on the matching
///   edge of the new panel (same part id, same side). Conversion errors refuse the move.
/// Errors (project unchanged): ReadOnly edge -> InvalidArgument carrying mapping.reason; unknown
/// item -> NotFound; non-finite position, or a resulting size < 1 mm -> InvalidArgument naming
/// the part and the numbers; a mapping whose `value` no longer matches the project (stale
/// projection) -> InvalidArgument asking to retry. A position equal to the current one
/// (within 1e-9) -> InvalidArgument "nothing to change" (the GUI may simply skip it).
core::Result<project::Command> moveEdgeCommand(const project::Project& project, const ProjectionEdge& edge,
                                               double newPosition);
/// Same with a relative move: newPosition = edge.position + delta.
core::Result<project::Command> moveEdgeByCommand(const project::Project& project, const ProjectionEdge& edge,
                                                 double delta);
/// Size the part / cabinet would get (value + outward growth) for a drag preview, mm.
double edgeSizeAfterMove(const ProjectionEdge& edge, double newPosition) noexcept;

/// The size the user types for an edge: sets the distance between the edge and its opposite
/// edge to `size` (keeping the opposite edge): moveEdgeCommand(edge, opposite + sign * size).
core::Result<project::Command> setEdgeSizeCommand(const project::Project& project, const ProjectionEdge& edge,
                                                  double size);

// --- item operations in a view -----------------------------------------------------------------

/// Move (copy false) or copy (copy true, one copy each, ids in CopyPlan::newIds) `itemIds` by the
/// view translation (du, dv) mm (tools3d_edit.hpp moveOrCopyCommand with viewDeltaToModel()).
/// InvalidArgument for a zero / non-finite delta; NotFound for an unknown id.
core::Result<CopyPlan> moveInViewCommand(const project::Project& project, const std::vector<std::string>& itemIds,
                                         ProjectionView view, geometry::Vec2 delta, bool copy);

/// A mirror line in a view: vertical (u = position) or horizontal (v = position), mm.
struct MirrorLine {
    bool vertical = true;
    double position = 0;
};

/// Mirror copies of `itemIds` about `line` (edit_tools.hpp mirrorItemsCommand about the plane of
/// the line: each copy's box is the reflection of the original's box about the line, exact
/// reflections for aligned rectangular free panels, others listed in notReflected). With
/// `keepOriginals` false the originals are removed in the same command (a mirror "move").
/// Errors as mirrorItemsCommand; InvalidArgument for a non-finite position.
core::Result<CopyPlan> mirrorInViewCommand(const project::Project& project, const project::Resolved& resolved,
                                           const std::vector<std::string>& itemIds, ProjectionView view,
                                           MirrorLine line, bool keepOriginals = true);

/// Scales free panels in the view plane about `base` (view mm) by `factorU` along u and `factorV`
/// along v: along each scaled axis the box minimum goes to base + (min - base) * f and the box
/// size is multiplied by f when that axis is the panel's length or width. Along the panel's
/// THICKNESS axis only the position scales (its centre moves to base + (centre - base) * f): the
/// thickness stays the material's. The depth axis is unchanged. One command (setParameter per
/// changed size, then setPlacement). Refused (InvalidArgument): cabinets ("resize a cabinet by
/// its width / height / depth: drag its outline edges"), shaped (contoured) panels, panels not
/// square to the axes, factors not finite or <= 0, a resulting size < 1 mm. NotFound for an
/// unknown or ungenerated item.
core::Result<project::Command> scaleInViewCommand(const project::Project& project, const project::Resolved& resolved,
                                                  const std::vector<std::string>& itemIds, ProjectionView view,
                                                  geometry::Vec2 base, double factorU, double factorV);

// --- drawing panels ----------------------------------------------------------------------------

/// How a rectangle drawn in a view becomes a panel.
enum class DrawPanelMode {
    /// EdgeOn when the rectangle's short side is <= 2 x the material thickness (a thin strip is a
    /// board seen edge-on), else FaceOn. A rule of thumb (heuristic), stated as such.
    Auto,
    /// The panel's face is parallel to the view: the rectangle is its outline, thickness along the
    /// depth axis over view depth [depth, depth + T].
    FaceOn,
    /// The board is seen edge-on: its thickness T runs along the rectangle's SHORT side, starting
    /// at the rectangle's minimum on that side (the drawn short size is replaced by T); the long
    /// side is one in-plane size and `depthSize` along the depth axis (view depth
    /// [depth, depth + depthSize]) the other. Square rectangles take the thickness along u.
    EdgeOn,
};

/// A panel drawn as a rectangle in a view.
struct DrawPanelRequest {
    ProjectionView view = ProjectionView::Front;
    geometry::Rect2 rect;            ///< View rectangle, mm (normalised; both sides >= 1 mm).
    double depth = 0;                ///< View depth of the panel's FAR face (smaller depth), mm.
    double depthSize = 500;          ///< EdgeOn: extent along the depth axis, mm (>= 1).
    std::string materialId;          ///< Library material; its thickness is the panel's.
    DrawPanelMode mode = DrawPanelMode::Auto;
};

/// The resulting panel.
struct DrawPanelPlan {
    project::Command command;        ///< commands::addItem, label "Draw panel {0}".
    std::string newItemId;           ///< nextItemId(project, "panel").
    RectanglePanel panel;            ///< Request (orientation by thickness axis) + box in the project frame.
    bool edgeOn = false;             ///< The mode actually used.
};

/// Builds the panel with tools3d_edit.hpp planRectanglePanel (orientation by the project axis of
/// the thickness: Z Horizontal, X VerticalSide, Y VerticalFront) and panel_tools.hpp
/// makePanelItem. Errors: unknown material (NotFound), a side < 1 mm, non-finite values, depthSize
/// < 1 mm (InvalidArgument naming the numbers).
core::Result<DrawPanelPlan> drawPanelRectCommand(const project::Project& project, const DrawPanelRequest& request);

// --- snapping ----------------------------------------------------------------------------------

/// Result of snapping in a view (view coordinates). `type` as tools3d_snap.hpp SnapType.
struct ViewSnap {
    geometry::Vec2 value;          ///< Snapped point (snapPointInView) or delta (snapMoveInView), mm.
    SnapType type = SnapType::None;
    std::optional<double> guideU;  ///< u of the vertical guide line snapped to, if any.
    std::optional<double> guideV;  ///< v of the horizontal guide line snapped to, if any.
    std::string partId;            ///< First part snapped to (empty for grid / none).
};

/// Snaps a point (drawing a rectangle, picking a base point) to the corners, then edge
/// midpoints, then edge lines of the other parts' rectangles in this view, then the grid
/// (tools3d_snap.hpp snapPlanePoint on the plane normal to the depth axis; parts of
/// `excludeItemIds` ignored). Settings: tolerance / grid in mm (<= 0 = off).
ViewSnap snapPointInView(const project::Resolved& resolved, ProjectionView view, geometry::Vec2 raw,
                         const SnapSettings& settings, const std::vector<std::string>& excludeItemIds = {});

/// Snaps the view translation `rawDelta` of `itemIds` (by their union box) so the moved box's
/// min / centre / max lines up with the other parts' in this view (tools3d_snap.hpp snapMoveDelta
/// with the depth axis locked; targets at any depth count, i.e. the 2D picture decides). Snapping
/// is LOCAL as in tools3d_snap.hpp: only parts whose view rectangle is within `tolerance` of the
/// moved rectangle attract. Else the grid. `value` is the delta to apply. Items without geometry:
/// rawDelta unchanged, type None.
ViewSnap snapMoveInView(const project::Resolved& resolved, ProjectionView view,
                        const std::vector<std::string>& itemIds, geometry::Vec2 rawDelta,
                        const SnapSettings& settings);

/// Result of snapping a dragged edge position.
struct EdgeSnap {
    double position = 0;           ///< Snapped position (u or v), mm.
    SnapType type = SnapType::None;///< Edge (another part's edge line), Midpoint (its centre line), Grid, None.
    std::optional<double> guide;   ///< Coordinate of the line snapped to (same as position), if any.
    std::string partId;            ///< Part snapped to.
};

/// Snaps the position of a dragged edge to the parallel edge lines (min / max, then centre) of
/// every part of OTHER items in the projection (any distance along the edge: extension lines)
/// within settings.tolerance; nearest wins (ties: min / max before centre, then far-to-near part
/// order). Else rounded to settings.grid. typedValue (when set) is returned unchanged (type None):
/// typed values always win.
EdgeSnap snapEdgePosition(const Projection& projection, const ProjectionEdge& edge, double rawPosition,
                          const SnapSettings& settings, std::optional<double> typedValue = std::nullopt);

// --- dimensions --------------------------------------------------------------------------------

/// Distance between two parallel edges (both vertical or both horizontal) for live dimensions.
struct EdgeDistance {
    double distance = 0;      ///< |b.position - a.position|, mm.
    geometry::Vec2 from, to;  ///< Dimension line (perpendicular to the edges, at the middle of
                              ///< their common extent, or of the gap between extents when none).
};
/// InvalidArgument when the edges are not parallel or belong to different views.
core::Result<EdgeDistance> edgeDistance(const ProjectionEdge& a, const ProjectionEdge& b);

/// ONE command moving the item of `moving` along the edge normal so the distance between
/// `moving` and `fixed` becomes `distance` (>= 0), keeping the side `moving` is on
/// (translateItemsCommand). InvalidArgument: not parallel, same item, negative / non-finite value.
core::Result<project::Command> setEdgeDistanceCommand(const project::Project& project, const ProjectionEdge& moving,
                                                      const ProjectionEdge& fixed, double distance);

/// A clear gap of an item to its nearest neighbour, seen in a view (tools3d_gaps.hpp).
struct ViewGap {
    GapDimension gap;         ///< Use with gapMoveCommand() to type a new gap.
    geometry::Vec2 from, to;  ///< Dimension line in view coordinates.
    bool vertical = false;    ///< Runs along v (else along u).
};
/// gapDimensions(resolved, itemId) restricted to the two in-plane axes of the view (gaps along the
/// depth axis are not visible), projected to the view; same order.
std::vector<ViewGap> viewGaps(const project::Resolved& resolved, ProjectionView view, const std::string& itemId);

} // namespace fos::app
