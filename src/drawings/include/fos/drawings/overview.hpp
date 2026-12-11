// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/core/result.hpp"
#include "fos/domain/model.hpp"
#include "fos/drawings/drawing.hpp"
#include "fos/drawings/pictorial.hpp"

#include <string>
#include <vector>

/// Project OVERVIEW drawing: the deliverable "overall dimensioned drawing" of a whole furniture
/// project (a kitchen run, a wardrobe wall, ...), in the style of cabinet-design programs:
/// front elevation and plan of every straight run with automatic dimension chains, and an
/// isometric wireframe of everything with overall dimensions along the three axes.
///
/// RUNS. Items (assemblies) are grouped into straight runs by their placement: same rotation
/// about the vertical axis (within `yawToleranceDeg`) and the same BACK line, i.e. the far side
/// of the item measured along its own depth axis, within `backTolerance` (items standing against
/// the same wall). HEURISTIC; a freestanding island or a run on the opposite wall has another
/// rotation or back line and therefore becomes its own run. Runs are ordered by their first item
/// in model order. The RUN FRAME of a run: X along the run (assembly X of its items), Y the depth
/// (front at the smallest y), Z up; the origin is shifted so that the run starts at x = 0, y = 0
/// (z is NOT shifted: z = 0 is the project floor). All numbers below are model mm in that frame.
///
/// ITEM CLASSES (HEURISTIC, thresholds in OverviewOptions): an item made only of Worktop (Plinth)
/// parts is a Worktop (Plinth) item; otherwise an item whose bottom is higher than `wallBottomMin`
/// is a WALL unit, else a TALL unit when its top is higher than `tallTopMin`, else a BASE unit.
///
/// DIMENSIONS (all values are measured from the geometry, never typed; ids below are prefixed by
/// the view id and are stable: they name the items, not their positions):
///  elevation (view u = run x, v = z):
///    below   dim.width[<assembly>] / dim.gap[<a>..<b>]   chain of the floor items (base + tall)
///                                                         with the gaps between them;
///    above   dim.wall.width[<assembly>] / dim.wall.gap[..] chain of the wall units;
///    below   dim.length                                   overall run length (outside the chain);
///    left    dim.height[plinth|carcass|worktop|gap|wall]  vertical chain of the representative
///                                                         (first) base item and wall unit;
///    left    dim.height.overall                           overall height of the run;
///    right   dim.height.worktop|wall.bottom|tall          floor-to-top heights (worktop, lower
///                                                         edge of the wall units, tall units).
///  plan (view u = run x, v = run y; front at the bottom):
///    below   the floor-item width chain and dim.length;
///    left    dim.depth[<y0>..<y1>] chain of the distinct front/back lines of floor and wall
///            units and dim.depth.overall.
///  isometric: IsoDimension, aligned with the axes: dim.iso.length (+ item chain for a single
///    run), dim.iso.depth, dim.iso.height.
/// Items that overlap along the run (so that they cannot share one chain) are moved to an extra
/// chain level. Dimension lines are stacked with stackDimensionOffsets() so that they never
/// overlap each other or the drawing.
namespace fos::drawings {

/// Worktop / Plinth: items made only of Worktop / Plinth parts (a continuous worktop or plinth strip
/// over several cabinets). They are attached to the run they overlap most (any back line), do not
/// appear in the width chains, and provide the worktop / plinth levels of the height chain.
enum class RunItemClass { Base, Tall, Wall, Worktop, Plinth };
const char* toString(RunItemClass c) noexcept;

struct OverviewOptions {
    SheetOptions sheet; ///< Paper; sheet.title.title empty -> "Project overview".
    DrawingStyle style;
    /// Hidden edges are not drawn by default: an overview shows the fronts.
    HiddenLineMode hiddenLines = HiddenLineMode::Omit;
    bool elevations = true;
    bool plans = true;
    bool isometric = true;
    IsoDirection isoDirection = IsoDirection::FrontLeft;
    bool dimensions = true;
    std::vector<std::string> assemblyIds; ///< Items to include; empty = all items of the model.
    double yawToleranceDeg = 0.5;
    double backTolerance = 25.0; ///< mm.
    double gapTolerance = 0.5;   ///< Gaps up to this size (mm) are not dimensioned.
    double wallBottomMin = 300.0; ///< mm above the floor: higher bottoms are wall units.
    double tallTopMin = 1200.0;   ///< mm: floor-standing items higher than this are tall units.
    double viewGap = 14.0;        ///< Paper mm between views on a sheet.
};

struct RunItem {
    std::string assemblyId;
    std::string name;
    RunItemClass cls = RunItemClass::Base;
    double x0 = 0, x1 = 0; ///< Extent along the run (run frame, mm).
    double y0 = 0, y1 = 0; ///< Depth extent.
    double z0 = 0, z1 = 0; ///< Height extent.
    double plinthTop = 0;   ///< Highest top of a Plinth part (0 = none).
    double worktopBottom = 0, worktopTop = 0; ///< Worktop parts (both 0 = none).
};

struct Run {
    std::string id; ///< "run.1", "run.2", ...
    double yawDeg = 0;
    geometry::Transform toRun; ///< Project frame -> run frame.
    std::vector<RunItem> items; ///< Sorted by x0 (ties: model order).
    geometry::Aabb bounds;      ///< Of all items, run frame.
};

/// Groups the items (see above). Items without a part of positive size are skipped. Empty when
/// nothing remains. `options.assemblyIds` selects items; a missing id is ignored here
/// (generateOverviewDrawing reports it).
std::vector<Run> detectRuns(const domain::Model& model, const OverviewOptions& options = {});

/// The items of `run` as one assembly in the run frame (part ids unchanged; part placement =
/// run.toRun * assembly.placement * part.placement). Axis-aligned when the items are.
domain::Assembly runAssembly(const domain::Model& model, const Run& run);

/// Dimensions of the Front view of runAssembly() (ids as above, prefix = view.id).
std::vector<Dimension> runElevationDimensions(const Run& run, const View& view, double scale,
                                              const DimensionStyle& style, const OverviewOptions& options = {});
/// Dimensions of the Top view of runAssembly().
std::vector<Dimension> runPlanDimensions(const Run& run, const View& view, double scale,
                                         const DimensionStyle& style, const OverviewOptions& options = {});



/// Overall dimensions of an isometric view of `box` (assembly frame of the view): length (X)
/// along the front-bottom edge, depth (Y) along the bottom edge of the end that faces the viewer
/// (FrontRight: the right-hand end, FrontLeft: the left-hand end), height (Z) at the outer
/// vertical edge on the other side (FrontRight: left, FrontLeft: right); every dimension lies
/// outside the outline of the box; with `run` (the view shows exactly that run in its frame)
/// the length is preceded by the chain of the floor items. Offsets are stacked.
std::vector<IsoDimension> isoOverallDimensions(const geometry::Aabb& box, IsoDirection direction, const Run* run,
                                               double scale, const DimensionStyle& style,
                                               const std::string& viewId, const OverviewOptions& options = {});

/// Primitives of one iso dimension. `placement` maps view coordinates to the output; `paperScale`
/// is the drawing scale at which `offset` (paper mm) is measured (placement.scale for a sheet,
/// the sheet scale when writing model-space geometry with a scaled `style`). Visible output:
/// extension lines, dimension line, arrows, text parallel to the line, all elementId = d.id.
void renderIsoDimension(const IsoDimension& d, IsoDirection direction, const ViewPlacement& placement,
                        double paperScale, const DimensionStyle& style, std::vector<Primitive>& out);

/// Builds the overview: per run an elevation and a plan, and (when `options.isometric`) one
/// isometric view of all runs (in the frame of the run when there is exactly one, otherwise in
/// the project frame). Views are arranged automatically: all on one sheet when they fit at a
/// scale of the request (fit-to-page: 1:1 ... 1:100), otherwise one sheet per row of views, and
/// finally one sheet per view. A scale is only taken when the views keep 2 mm from the frame and
/// the title block strip; when no scale of the request allows that, the largest at which they fit
/// at all is used. Sheet ids "overview/sheet.<n>"; view ids "overview/<run>/elevation",
/// "overview/<run>/plan", "overview/iso". No annotation edits are applied. The orthographic views
/// are in DrawingResult::views (DXF through viewToDxf like any assembly view), the isometric view
/// in DrawingResult::pictorials.
/// Fails with NotFound for a missing item id or when the model has nothing to draw,
/// InvalidArgument when nothing is requested, ConstraintViolation (sizes stated) when even
/// one view per sheet does not fit.
core::Result<DrawingResult> generateOverviewDrawing(const domain::Model& model, const OverviewOptions& options = {});

} // namespace fos::drawings
