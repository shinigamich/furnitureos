// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/drawings/part_view.hpp"
#include "fos/drawings/pictorial.hpp"
#include "fos/drawings/sheet.hpp"
#include "fos/drawings/view.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

/// USER drafting on drawing sheets (bCAD-style 2D drafting, "Drawing Studio").
///
/// A DraftDocument is plain data stored with the project (the app stores it as JSON). It holds
/// layers and sheets; a sheet holds placed model views (SheetView: any orthographic, section,
/// isometric or exploded view of one item, a group of items or the whole model, at its own
/// scale) and user entities (lines, polylines, circles, arcs, texts, leaders, hatches,
/// dimensions). Nothing here modifies the model; the views are regenerated from the model on
/// every render (drafting_render.hpp), so they always show the current design.
///
/// COORDINATES: user entities are PAPER space of their sheet (mm, origin bottom-left, Y up,
/// angles in degrees counter-clockwise), like every Primitive. A point may additionally be
/// ANCHORED to model geometry of a placed view (DraftAnchor): it is then re-resolved from the
/// model at every render and follows the model and the view (moved view, changed part size).
/// The stored `paper` position is the last known position; it is used (and the entity is
/// flagged stale) when the anchor can no longer be resolved, e.g. the part was deleted.
namespace fos::drawings {

/// Exact equality (used by the defaulted comparisons of the drafting data below).
inline bool operator==(const PaperSize& a, const PaperSize& b) noexcept {
    return a.width == b.width && a.height == b.height;
}
inline bool operator==(const Scale& a, const Scale& b) noexcept {
    return a.numerator == b.numerator && a.denominator == b.denominator;
}

/// Line type of user geometry. Mapped onto the line styles of primitives.hpp:
/// Solid -> LineStyle::Visible, Dashed -> LineStyle::Hidden, Center -> LineStyle::Center.
enum class DraftLineType { Solid, Dashed, Center };
LineStyle lineStyleOf(DraftLineType t) noexcept;
/// "solid", "dashed", "center".
const char* toString(DraftLineType t) noexcept;

/// A drafting layer. Hidden layers are neither drawn nor exported nor snapped to.
struct DraftLayer {
    std::string id;   ///< Unique; referenced by DraftStyle::layer.
    std::string name; ///< Display name.
    bool visible = true;
    std::uint32_t color = 0x000000; ///< 0xRRGGBB, screen colour (exports are monochrome).
    bool operator==(const DraftLayer&) const = default;
};

/// Id of the default layer every document has ("0", like most CAD programs).
inline constexpr const char* kDefaultLayerId = "0";

struct DraftStyle {
    DraftLineType lineType = DraftLineType::Solid;
    double weight = 0.35;                ///< Paper mm (> 0).
    std::string layer = kDefaultLayerId; ///< Unknown layer ids are drawn as visible, black.
    bool operator==(const DraftStyle&) const = default;
};

/// A model point that a user point is attached to: a point of the bounding box of part
/// `partId` as drawn in placed view `viewId`, given as FRACTIONS of the part size in the part
/// frame (x / L, y / W, z / T; corners are 0 or 1, edge midpoints 0.5). Fractions make corners
/// and midpoints follow size changes exactly; any other point keeps its relative position in
/// the part box (a HEURISTIC for points such as hole centres, documented in the README).
struct DraftAnchor {
    std::string viewId; ///< SheetView::id on the same sheet.
    std::string partId;
    Vec3 fraction{};
    bool operator==(const DraftAnchor&) const = default;
};

struct DraftPoint {
    Vec2 paper{};                      ///< Paper mm; last known position when anchored.
    std::optional<DraftAnchor> anchor; ///< Follows the model when set (see above).
    bool operator==(const DraftPoint&) const = default;
};

struct DraftLine {
    DraftPoint a, b;
    bool operator==(const DraftLine&) const = default;
};
/// Open or closed polyline (a rectangle is a closed polyline of 4 points).
struct DraftPolyline {
    std::vector<DraftPoint> points;
    bool closed = false;
    bool operator==(const DraftPolyline&) const = default;
};
struct DraftCircle {
    DraftPoint center;
    double radius = 10; ///< Paper mm.
    bool operator==(const DraftCircle&) const = default;
};
/// Counter-clockwise from startDeg to endDeg (endDeg <= startDeg wraps through 360).
struct DraftArc {
    DraftPoint center;
    double radius = 10; ///< Paper mm.
    double startDeg = 0;
    double endDeg = 90;
    bool operator==(const DraftArc&) const = default;
};
struct DraftText {
    DraftPoint position; ///< Baseline start (left aligned).
    std::string text;    ///< UTF-8; '\n' starts a new line.
    double height = 3.5; ///< Paper mm.
    double rotationDeg = 0;
    bool operator==(const DraftText&) const = default;
};
/// Arrow at `target`, line to `textPosition`, horizontal shoulder and text.
struct DraftLeader {
    DraftPoint target;
    DraftPoint textPosition;
    std::string text;
    double height = 2.5;
    bool operator==(const DraftLeader&) const = default;
};
/// Simple hatch: the closed boundary polygon plus parallel lines at `angleDeg` every `spacing`
/// paper mm, clipped to the polygon (even-odd rule).
struct DraftHatch {
    std::vector<DraftPoint> boundary;
    double angleDeg = 45;
    double spacing = 3;
    bool operator==(const DraftHatch&) const = default;
};

enum class DraftDimensionKind {
    Horizontal,
    Vertical,
    Aligned,
    Radius,
    Diameter,
    Angular,
    OrdinateX, ///< ESKD coordinate method: X distance of a point from a base point.
    OrdinateY, ///< Y distance of a point from a base point.
    Level      ///< ESKD level mark: signed height of a point above a base (zero) level.
};
/// "horizontal", "vertical", "aligned", "radius", "diameter", "angular", "ordinate-x",
/// "ordinate-y", "level".
const char* toString(DraftDimensionKind k) noexcept;

/// Unit of the value of a level mark: metres with 3 decimals and a decimal comma ("+0,720",
/// the ESKD form) or millimetres ("+720").
enum class DraftLevelUnit { Metres, Millimetres };

/// A user dimension. Its value is ALWAYS computed (measureDimension(), drafting_render.hpp),
/// never typed: the paper distance of the (resolved) points divided by the scale of view
/// `viewId`, so it is the model size; `textOverride` only replaces the displayed text.
/// Points:  Horizontal / Vertical / Aligned: {p1, p2};  Radius / Diameter: {centre, point on the
///          circle};  Angular: {vertex, end of leg 1, end of leg 2};  OrdinateX / OrdinateY /
///          Level: {base point (the zero), measured point}.
/// `offset`: linear - signed paper distance of the dimension line from p1 along the left normal
///          of the measured direction (Horizontal: +Y, Vertical: -X, Aligned: left of p1->p2);
///          radius/diameter - leader length outside the circle; angular - radius of the
///          dimension arc (paper mm); ordinate - where the leader from the measured point ends,
///          as a paper coordinate relative to the BASE point across the measured axis
///          (OrdinateX: leader end y = base.y + offset; OrdinateY: leader end x = base.x +
///          offset), so the ordinates of one base with the same offset end on one line; level -
///          signed horizontal paper distance from the measured point to the tip of the mark
///          (its sign also gives the side of the shelf).
/// Values: ordinates show the unsigned distance from the base along their axis; a level shows
///          the signed height above the base ("+0,720", "-0,350", "±0,000" in metres).
struct DraftDimension {
    DraftDimensionKind kind = DraftDimensionKind::Aligned;
    std::vector<DraftPoint> points;
    double offset = 10;
    std::string viewId; ///< View whose scale converts paper to model mm; empty = paper (1:1).
    std::optional<std::string> textOverride;
    double textHeight = 2.5;
    DraftLevelUnit levelUnit = DraftLevelUnit::Metres; ///< Level marks only.
    bool operator==(const DraftDimension&) const = default;
};

using DraftShape =
    std::variant<DraftLine, DraftPolyline, DraftCircle, DraftArc, DraftText, DraftLeader, DraftHatch, DraftDimension>;

struct DraftEntity {
    std::string id; ///< Unique in the document; primitives carry elementId "draft/<id>".
    DraftStyle style;
    DraftShape shape;
    bool operator==(const DraftEntity&) const = default;
};

/// What a placed view shows.
///
/// ProjectElevation / ProjectPlan are the views of the project overview (overview.hpp): the front
/// elevation / the plan of straight run `SheetView::runIndex` (0 = the first) among the selected
/// items (detectRuns(); the whole model when no item is selected), drawn in the frame of that run
/// (X along the run, so a run that stands rotated in the room is shown straight), with the run's
/// dimension chains (runElevationDimensions / runPlanDimensions) when `autoDimensions` is set.
/// When the items form several runs an Info "drawings.overview.runs" says which run is shown; a
/// run index beyond the last run makes the view fail ("drawings.drafting.view_failed").
/// Isometric views with `autoDimensions` get the overall dimensions along the three axes
/// (isoOverallDimensions); Exploded views never have dimensions.
///
/// Part is the workshop drawing of ONE part (part_view.hpp: face view with holes, grooves,
/// outline, edge-band marks and dimensions, notes with name, material, finished size, cut
/// size and quantity), `SheetView::partId` searched in all assemblies of the model, drawn in
/// the part frame (view u = x, v = y on face A). Its annotations are always drawn.
enum class SheetViewKind {
    Front,
    Back,
    Left,
    Right,
    Top,
    Bottom,
    Isometric,
    Exploded,
    ProjectElevation,
    ProjectPlan,
    Part
};
/// "front", ..., "isometric", "exploded", "project-elevation", "project-plan", "part".
const char* toString(SheetViewKind k) noexcept;
bool isPictorial(SheetViewKind k) noexcept;
/// True for ProjectElevation and ProjectPlan.
bool isProjectView(SheetViewKind k) noexcept;
/// The orthographic ViewKind (Front for the pictorial kinds, ProjectElevation and Part, Top for
/// ProjectPlan).
ViewKind orthoKind(SheetViewKind k) noexcept;

/// A model view placed on a sheet.
struct SheetView {
    std::string id; ///< Unique in the document; used as the generated View id.
    /// Model assemblies (= project item ids) shown. One id: that assembly in its own frame.
    /// Several ids, or none (= the whole model): the assemblies in the model (project) frame.
    std::vector<std::string> assemblyIds;
    SheetViewKind kind = SheetViewKind::Front;
    /// Orthographic kinds: section plane (ViewOptions::sectionPosition, in the frame above).
    std::optional<double> sectionPosition;
    HiddenLineMode hiddenLines = HiddenLineMode::Dashed;
    bool autoDimensions = false; ///< Orthographic kinds: autoDimensionView(); project kinds: run chains; Isometric: overall dimensions.
    IsoDirection direction = IsoDirection::FrontLeft; ///< Pictorial kinds.
    double explodeFactor = 1.5;                       ///< Exploded only, [1, 10].
    bool balloons = false;                            ///< Pictorial kinds: part-list balloons.
    Scale scale{1, 10};
    Vec2 origin{}; ///< Paper position (mm) of view point (0, 0).
    std::string label; ///< Caption under the view; empty = none.
    int runIndex = 0;  ///< Project kinds: which straight run (0 = first, see SheetViewKind).
    std::string partId; ///< Part kind: the part drawn.
    int quantity = 1;   ///< Part kind: number of identical parts printed in the notes (>= 1).
    PartViewFace face = PartViewFace::A; ///< Part kind.
    bool operator==(const SheetView&) const = default;
};

/// Editable title-block fields of a sheet.
struct DraftTitleFields {
    std::string project;
    std::string title;   ///< Empty = DraftSheet::name.
    std::string drawnBy;
    std::string date;
    std::string scale;   ///< Empty = the scales of the placed views ("1:10", "1:10, 1:5"; none: "1:1").
    std::string notes;   ///< Free text above the title block; '\n' separates lines.
    bool operator==(const DraftTitleFields&) const = default;
};

struct DraftSheet {
    std::string id;
    std::string name;
    PaperFormat format = PaperFormat::A3;
    PaperOrientation orientation = PaperOrientation::Landscape;
    PaperSize custom{}; ///< PaperFormat::Custom only.
    DraftTitleFields title;
    /// Frame and title block (sheet.hpp). Eskd: DraftTitleFields fill name (title), designation
    /// fallback (project), developer (drawnBy, date) and scale; `eskd` holds the other fields.
    /// An empty material / mass of a sheet whose only placed view is a Part view is filled from
    /// the model at render time (material name; mass only when DraftRenderOptions::partMassKg
    /// knows it).
    TitleBlockStyle titleStyle = TitleBlockStyle::Simple;
    EskdTitleData eskd;
    std::vector<SheetView> views;
    std::vector<DraftEntity> entities; ///< Drawing order.
    bool operator==(const DraftSheet&) const = default;
};

struct DraftDocument {
    std::vector<DraftLayer> layers; ///< Display order. Normally contains kDefaultLayerId.
    std::vector<DraftSheet> sheets; ///< Sheet n of N = position in this list.
    /// No sheets and no layers other than an unchanged defaultLayer(): nothing worth storing.
    bool empty() const noexcept;
    bool operator==(const DraftDocument&) const = default;
};

/// The default layer: id "0", name "0", visible, black.
DraftLayer defaultLayer();

// --- lookup and editing helpers (pure functions on the data) -------------------------------
DraftSheet* findSheet(DraftDocument& doc, std::string_view sheetId) noexcept;
const DraftSheet* findSheet(const DraftDocument& doc, std::string_view sheetId) noexcept;
SheetView* findView(DraftSheet& sheet, std::string_view viewId) noexcept;
const SheetView* findView(const DraftSheet& sheet, std::string_view viewId) noexcept;
DraftEntity* findEntity(DraftSheet& sheet, std::string_view entityId) noexcept;
const DraftEntity* findEntity(const DraftSheet& sheet, std::string_view entityId) noexcept;
const DraftLayer* findLayer(const DraftDocument& doc, std::string_view layerId) noexcept;

/// Smallest "<prefix><n>" (n = 1, 2, ...) not used as a sheet, view, entity or layer id
/// anywhere in the document.
std::string nextId(const DraftDocument& doc, std::string_view prefix);

/// Every point of the entity, in a fixed order (line a, b; polyline points; circle / arc
/// centre; text position; leader target, text position; hatch boundary; dimension points).
std::vector<DraftPoint*> pointsOf(DraftEntity& entity);
std::vector<const DraftPoint*> pointsOf(const DraftEntity& entity);

/// Checks the document: unique non-empty ids, finite numbers, positive sizes (weights,
/// radii, text heights, hatch spacing, view scales), the point count of every dimension kind,
/// at least 2 polyline points and 3 hatch points, explode factors in [1, 10].
/// InvalidArgument naming the sheet / entity / view and the value.
core::Result<void> checkDocument(const DraftDocument& doc);

} // namespace fos::drawings
