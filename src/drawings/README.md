# drawings

Renderer-independent technical drawings generated from a `domain::Model`.
Dependencies: `core`, `geometry` (only `vec.hpp`, `transform.hpp`, `aabb.hpp`), `domain`. No Qt, no JSON.
The Qt `printing` module paints `Sheet::primitives`; the app displays them and stores `DrawingEdits`.

## Pipeline

```
domain::Assembly / Part
   └─ generateAssemblyView / generatePartView      -> View            (model mm, 1:1, HLR done)
        └─ autoDimensionView / annotatePartView    -> ViewAnnotations (stable ids)
             └─ applyEditsToView (DrawingEdits)    -> ViewAnnotations (user edits re-applied by id)
                  └─ renderView (ViewPlacement)    -> Primitive[]     (paper mm)
                       └─ makeSheet + arrangement  -> Sheet           (frame, title block, calibration)
                            └─ toSvg / printing module;   modelSpacePrimitives -> toDxf
```
`generateAssemblyDrawing()` and `generatePartDrawing()` (`drawing.hpp`) run the whole chain.
The model is only ever taken by `const&`; nothing in this module can change it.

| Header | Contents |
|---|---|
| `geom2d.hpp` | `Rect2`, `Segment2`, Liang–Barsky clipping, `hatchRect` |
| `primitives.hpp` | `Line`, `Polyline`, `Circle`, `Arc`, `Text`, `Marker`, `Primitive`, line styles/weights/dashes, text box estimate |
| `view.hpp` | `ViewKind`, `ViewBasis`, `View`, `ViewPlacement`, `generateAssemblyView` (views and sections) |
| `hlr.hpp` | `removeHiddenLines` for axis-aligned boxes |
| `annotation.hpp` | `Dimension`, `Note`, `LeaderNote`, `DetailMarker`, `EdgeBandMark`, `GrainArrow`, `DimensionStyle`, `layoutDimension`, `autoDimensionView` |
| `edits.hpp` | `DrawingEdits`, `ElementEdit`, user annotations, `applyEditsToView`, `finishEdits`, `EditReport` |
| `render.hpp` | `DrawingStyle`, `renderView`, `renderDimension` |
| `part_view.hpp` | `generatePartView`, `annotatePartView`, `PartDrawingLabels` |
| `sheet.hpp` | paper sizes, margins, `Scale`, `ScaleRequest`, title block, calibration mark, `Sheet`, `makeSheet` |
| `drawing.hpp` | `generateAssemblyDrawing`, `generatePartDrawing`, `ProjectionMethod` |
| `pictorial.hpp` | isometric / exploded isometric assembly views, part balloons, `generatePictorialDrawing` |
| `overview.hpp` | project overview: `detectRuns` (straight runs by rotation + back line), per-run elevation/plan dimension chains (item widths + gaps, wall units, overall length, plinth/carcass/worktop/gap/wall heights, depth chain), `IsoDimension` aligned overall dimensions, `generateOverviewDrawing` (auto sheet arrangement; isometrics in `DrawingResult::pictorials`); Drawing Studio kinds `ProjectElevation` / `ProjectPlan` |
| `svg.hpp`, `dxf.hpp` | exporters |
| `drafting.hpp`, `drafting_render.hpp`, `drafting_snap.hpp` | user drafting on sheets (Drawing Studio, below): `DraftDocument`, `renderDraftSheet`, snapping and picking |

## Conventions

**Paper space**: millimetres, origin bottom-left of the sheet, Y up, angles in degrees counter-clockwise.
Line weights and dash patterns are paper mm. Writers flip Y.

**View coordinates** (model mm at 1:1): `u = p·right`, `v = p·up`, `depth = p·toViewer` (larger = nearer).
All bases are right-handed (`right × up = toViewer`):

| View | looks along | right | up | toViewer | (u, v) |
|---|---|---|---|---|---|
| Front | +Y | +X | +Z | −Y | (x, z) |
| Back | −Y | −X | +Z | +Y | (−x, z) |
| Left | +X | −Y | +Z | −X | (−y, z) |
| Right | −X | +Y | +Z | +X | (y, z) |
| Top | −Z | +X | +Y | +Z | (x, y) — front of the furniture at the bottom |
| Bottom | +Z | +X | −Y | −Z | (x, −y) |

View coordinates are not shifted to zero (the Left view of a 563 mm deep cabinet spans u ∈ [−563, 0]).
Part views use the part frame: face A `(u, v) = (x, y)`, face B `(x, −y)`.
`ViewPlacement{origin, scale}` maps view → paper: `paper = origin + view · scale`; `Sheet::views` keeps the
placement of every view so a UI can convert clicks back to view/model coordinates.

**Ids.** Geometry primitives carry `sourceId` (part / operation / edge-band id). Annotation primitives carry
`elementId`, the stable id of the editable element:

* views: `<assembly>/view.<front|back|left|right|top|bottom>`, `<assembly>/section.<kind>`, `<part>/view.faceA|faceB`
* `<view>/dim.overall.<width|depth|height>` (assembly), `<view>/dim.overall.<length|width>` (part)
* `<view>/dim.chain.<h|v>[<from>..<to>]`, boundaries `env:min`, `env:max`, `<part-id>:min`, `<part-id>:max`
  — named after the parts on both sides, so adding a shelf elsewhere does not rename existing dimensions
* `<view>/dim.hole.<x|y>[<operation-id>]`, `<view>/hole[<operation-id>].label`, `<view>/edge.<L1|L2|W1|W2>`,
  `<view>/grain`, `<view>/title`, `<view>/note.<material|finished|cutsize|grain>`,
  `<view>/legend.edge[<edge-band-id>]`, `<view>/legend.hole.H<n>`
* sheet furniture: `sheet/frame`, `sheet/titleblock`, `sheet/title.<field>[.label]`, `sheet/calibration.*`

## Contoured parts (ADR-0008)

* **Part drawings** draw the exact finished outline (`domain::finishedContour`): lines in `View::segments`, true
  arcs in `View::arcs` (`ViewArc`, rendered as `Arc` primitives → SVG `A` commands, DXF `ARC` entities, Qt
  `arcTo`; never tessellated). Cut-outs are drawn solid (through openings); circular cut-outs as a circle with a
  centre cross. Annotations: `RadiusDimension` (`R 50` per outer arc `<view>/dim.radius[<seg>]`, per arc of a
  cut-out `<view>/dim.radius.cutout[<k>.<seg>]`, `Ø 35` per circular cut-out `<view>/dim.diameter.cutout[<k>]`;
  value = |arcPoint − centre| from the geometry, leader with arrow on the arc), ordinate dimensions of cut-outs
  (`<view>/dim.cutout.x|y[<k>.min|max]`, circles `[<k>]` = centre) merged with hole coordinates, edge-band marks per
  banded segment `<view>/edge.seg[<i>]` (concentric arc marks on arcs), legend "n outline segments, length mm", and
  the cut-size note ends with ", shaped part (routed)". Edits work on radius dimensions (`offset` = leader length).
* **Assembly views**: face-on contoured parts show their exact projected outline and cut-outs, hidden-line
  removed (`removeHiddenLines` with `HlrEdge`, `removeHiddenArcs` exact at circle/rectangle crossings).
  APPROXIMATION: as occluders they count as their bounding box (`HlrBox::drawEdges = false`), so nothing is seen
  through cut-outs or past rounded corners; when this hides a really visible stretch of another part's edge, the
  Warning `drawings.hlr.shape_approximated` names both parts (lines checked exactly, arcs on a 0.05 mm polygon).
  Edge-on contoured parts keep the exact box silhouette. Section planes cut contoured parts as their bounding box
  (`drawings.section.shape_approximated`).

## Bent panels and profile parts (ADR-0009, ADR-0010)

* **Part drawings of bent panels** (`domain::isBent`) show the flat blank (length = developed length) with Center
  lines across the width at the start and end of the bend zone (sourceId `<part-id>/bend`, omitted at part ends)
  and the note `<view>/note.bend` ("Bent: R 300 inner, 90°, inside face A, straights 100 / 50 mm, developed on
  neutral; flat blank shown"; captions in `PartDrawingLabels::bent*`).
* **Assembly views** draw a bent panel as its tessellated body (chord tolerance 0.1 mm: long edges, end rectangles,
  face silhouette lines) at any placement (`view_bend.cpp`). APPROXIMATION: it hides nothing, is not cut by a
  section plane (left out only when entirely on the viewer's side); Warning `drawings.hlr.bent_approximate`.
* **Profile parts** (`Assembly::profiles`, `view_profile.cpp`) are drawn from their section outline on both cut
  surfaces plus lengthwise lines at sharp section corners and arc silhouette points (arcs as chords within 0.1 mm);
  they hide nothing; Info `drawings.profile.approximate`; an invalid profile is left out with a Warning.
  Profiles are also taken into the Drawing Studio views and overview runs.
* **Pictorial views** draw bent panels as a tessellated body with all own edges kept (Warning
  `drawings.pictorial.bent_approximate`); profiles are not drawn there (Info `drawings.pictorial.profile_omitted`).

## Hidden-line removal

Exact for panels whose placement is axis-aligned (every current furniture part). Each box contributes the four
edges of its near face and of its far face. A point of an edge at depth *d* is hidden when it lies strictly
inside (by more than 1e-6 mm) the projected rectangle of a box whose near face is nearer than *d* by more than
1e-6 mm. Edges are split into visible and hidden intervals; then all pieces lying on the same line are cut at
each other's end points, a visible piece wins over hidden ones, the nearest piece (then assembly order) gives
the `sourceId`, and neighbouring pieces with the same style and source are joined. Hidden lines are dashed or
omitted (`HiddenLineMode`).

**Section views** (`ViewOptions::sectionPosition`): the plane is perpendicular to the viewing direction at the
given assembly coordinate (vertical for Front/Back/Left/Right, horizontal for Top/Bottom). Parts entirely on the
viewer's side are removed, intersected parts are truncated at the plane and listed in `View::cuts`, parts behind
are projected with HLR. Hatch lines (alternating 45°/135° per cut part) are produced at render time, properly
clipped to the cut rectangle, with spacing in paper mm.

## Pictorial views (isometric, exploded)

`generatePictorialView` / `generatePictorialDrawing` (`pictorial.hpp`; CLI `fos drawing <p> <item> --view iso|exploded
[--explode F] [--balloons]`). Ids `<assembly>/view.iso|exploded`, sheet `<assembly>/sheet.iso|exploded`,
balloons `<view>/balloon[<part-id>]`.

* **Projection**: isometric *drawing* (ISO 5456-3), true length along X/Y/Z, axes at 120°. `FrontLeft` (default):
  `u = (x − y)·cos30, v = (x + y)·sin30 + z`; `FrontRight`: `u = (x + y)·cos30, v = (y − x)·sin30 + z`.
* **Visibility**: painter's ordering per pair of parts by a separating plane (SAT over face normals and edge
  cross products of the two part boxes; exact for disjoint convex boxes, so no cyclic-overlap failure), applied
  in object space: every edge is clipped against the convex projected silhouette of each part in front of it.
  Own far edges are kept only where an adjacent face looks at the viewer. Hidden lines are omitted.
  **Limits**: occluders are bounding boxes (contoured parts hide what lies behind their cut-outs and rounded
  corners); interpenetrating parts are ordered along the axis of least penetration (Info
  `drawings.pictorial.overlap`); for concave outlines a far edge seen through the part's own notch may be drawn.
* **Contoured parts** are drawn as their extruded finished outline: arcs tessellated (`chordTolerance`, default
  0.5 mm) into Lines (not ellipse primitives), connecting edges at corners and arc silhouette points, cut-outs on
  the viewer-side face only.
* **Exploded**: moving parts are offset by `(factor − 1) × assembly size` along the role axis (`explodeDirection`):
  sides ±X (by side of the centre), top/worktop +Z, bottom/plinth −Z, back +Y (backwards; the front is y = 0),
  doors/drawer fronts and drawer box parts −Y, shelves/partitions/rails/generic stay. Factor in [1, 10].
* **Balloons**: circle + number + leader with dot, numbered like `production::PartRow::number` (1-based over the
  whole model in model order; `firstPartListNumber`). Anchor = midpoint of the part's longest visible segment;
  placed on the ray from the view centre through the anchor, outside the geometry box, pushed outwards on
  collision (heuristic). A completely hidden part gets no balloon (Warning `drawings.pictorial.balloon_hidden`).
* **No dimensions** on pictorial views: only axis-parallel lengths are true on the picture; dimensions belong
  on the orthographic views. Hardware and machining are not drawn. DXF via `pictorialModelSpacePrimitives`.

## Dimensions

`Dimension` = two anchors in view coordinates + orientation + signed paper offset. The value is always
`measuredValue()` (never stored or typed); `textOverride` only replaces the displayed string. Text height,
arrows, gaps and offsets are paper mm and independent of the scale.

Automatic layout (deterministic): horizontal dimensions below the view, vertical ones to the left; nearest to
the view a chain through the faces of all panels seen edge-on, then the overall dimension. Stack distances
follow `stackDimensionOffsets` (documented in `annotation.hpp`). Chain texts that would collide go to a second
(third, …) text row; the next dimension line moves out accordingly. Spans shorter than 2.5 arrow lengths get
outside arrows on a 1.6-arrow tail.

## Edits

`DrawingEdits` (one per drawing) holds `ElementEdit`s keyed by element id (offset override, text shift, hidden,
text override) and user annotations (text, leader, extra dimension, detail marker) bound to a view id. They are
re-applied on every regeneration. `EditReport` lists applied ids and **orphans** (ids that no longer exist) with
one warning each (`drawings.edits.orphan`, `drawings.edits.orphan_annotation`); orphaned edits are never
deleted by this module. Other codes: `drawings.edits.not_applicable`, `drawings.edits.duplicate_id`.

**Stale overrides.** `ElementEdit::measuredAtEdit` / `UserDimension::measuredAtEdit` store the measured value a
text override was made against (`setTextOverride()` fills it). When the regenerated value differs by more than
`kStaleOverrideTolerance`, the Warning `drawings.edits.stale_override` names the dimension and both values, and
the text is drawn with `kStaleOverrideMarker` appended (`"800"` -> `"800 *"`). Overrides without the stored value
(legacy data) cannot be checked.

**Model-anchored user dimensions.** `UserDimension::anchor1/anchor2` (`ModelAnchor{partId, corner 0..7 | localPoint}`,
part frame; corner bits: 1 -> x = L, 2 -> y = W, 4 -> z = T) are resolved in view coordinates at every generation, so
the dimension follows the model. A missing part makes it an orphan; a bad corner gives `drawings.edits.bad_anchor`.
The fixed `p1`/`p2` view points still work but do **not** follow the model.

## Sheets and scale

A4/A3/A2/A1/custom, portrait/landscape, margins (default 20/10/10/10), border frame, 180 × 28 mm title block
(project, title, author, date, scale, sheet n/m; captions from `TitleBlockLabels`, date supplied by the caller),
calibration mark (100 mm line with ticks, or 100 × 50 mm rectangle) labelled with its true size plus a
caller-supplied note about printer scaling.

**ESKD / DSTU sheets** (`SheetOptions::titleStyle = TitleBlockStyle::Eskd`, `DraftSheet::titleStyle`): frame of
GOST 2.301 (margins 20 mm left, 5 mm elsewhere; `SheetOptions::margins` is ignored), main title block form 1 of
GOST 2.104 / ДСТУ ГОСТ 2.104, 185 × 55 mm in the bottom right corner (column lines x = 7, 17, 40, 55, 65, 135,
150, 167 mm; left part 11 rows of 5 mm: change table, Drawn / Checked / Tech. / blank / Std. / Approved with
surname, signature and date columns; name 70 × 25, designation 120 × 15, material 70 × 15, letter 3 × 5 mm cells,
mass, scale, sheet / sheets, organisation) and column 26 (70 × 14 mm, designation rotated 180°) in the top left
corner of the frame. Thick lines 0.5, thin 0.25. Data in `EskdTitleData` (empty designation = project name;
empty developer = author / date of `TitleBlockData`), captions in `EskdTitleLabels`. Values are fitted to their
cells by reducing the text height (heuristic text width). The drawing area excludes the title block strip and
the 14 mm of column 26; the calibration mark goes beside the title block when the frame is at least 300 mm wide,
otherwise above it. Paper narrower than 185 mm inside the frame is refused. `Sheet::titleBlock` records the
title block box for both styles. The simple style is unchanged (golden output identical).

Scale is either explicit (any ratio; generation **fails** with the required and available size if the views do
not fit) or fit-to-page, which takes the largest of 1:1, 1:2, 1:5, 1:10, 1:20, 1:50, 1:100 that fits and
records it in `Sheet::scale` and the title block. No other scale is ever chosen silently.

Three-view arrangement: `ProjectionMethod::FirstAngle` (default, ISO/European): top view **below** the front
view, **left** view to the right. `ThirdAngle`: top view **above**, **right** view to the right. Neighbouring
views share the origin coordinate along the common axis (aligned projection). Each requested section goes on
its own sheet.

## Exporters

* **SVG**: `width="<w>mm" height="<h>mm" viewBox="0 0 <w> <h>"` → one user unit = 1 mm exactly; coordinates are
  flipped individually (`y_svg = h − y`), strokes and dashes in mm, text escaped UTF-8, `data-source` /
  `data-element` attributes.
* **DXF R12 (AC1009)**: model space, 1:1, mm; LINE / CIRCLE / ARC / TEXT on layers VISIBLE, HIDDEN, CENTER,
  DIMENSION, HATCH, TEXT; sections HEADER, TABLES (LTYPE, LAYER, STYLE), BLOCKS (empty), ENTITIES, EOF.
  Annotation sizes are multiplied by an annotation scale (default 10) so they are legible at full size.

## User drafting on sheets (Drawing Studio)

`drafting.hpp`, `drafting_render.hpp`, `drafting_snap.hpp`. A `DraftDocument` (layers + sheets) is plain data the
app stores with the project. A `DraftSheet` has paper, editable title fields (project, title, drawn by, date,
scale text, notes block above the title block; sheet n/N from the position) and:

* **Placed views** (`SheetView`): front/back/left/right/top/bottom (optional section plane, hidden lines, automatic
  dimensions), isometric or exploded of one item (own frame), a group or the whole model (model frame), at any
  scale, positioned by the paper `origin` of view point (0, 0), with a caption under the view. Regenerated from the
  model on every `renderDraftSheet()`; a view that cannot be drawn is an Error `drawings.drafting.view_failed`.
  `ProjectElevation` / `ProjectPlan` show the straight run `runIndex` (0-based) of the chosen items (an index past
  the last run fails the view; with several runs an Info `drawings.overview.runs` names the run shown). `Part`
  draws one part (`partId`, `face` A/B, `quantity`) exactly as `generatePartView` + `annotatePartView` (face view,
  holes, grooves, outline, overall dimensions, notes with material, finished size, cut size from
  `domain::cutSize`, edge bands, quantity), view origin = part origin; captions from
  `DraftRenderOptions::partLabels`. On an ESKD sheet whose only view is a `Part` view, empty material / mass
  columns are filled with the material name and `DraftRenderOptions::partMassKg` (supplied by the app; no value,
  no mass).
* **User entities** in paper mm: line, polyline (rectangle = closed polyline), circle, arc, text (multi-line),
  leader, hatch (polygon, even-odd clipped parallel lines), dimensions (horizontal, vertical, aligned, radius,
  diameter, angular, ordinate X/Y, level mark; chain/baseline are made by the editor as linear dimensions on a
  common line). Style: line type
  solid/dashed/centre (-> Visible/Hidden/Center), weight, layer. Primitives carry `elementId "draft/<id>"`.
* **Anchors**: a point may be anchored to a part of a placed view as FRACTIONS of the part box in the part frame
  (`anchorAt()`: minimum-norm solution of the 2x3 projection around the box centre, values within 1e-6 of 0/0.5/1
  snapped). Corners and midpoints follow size changes exactly; other points keep their relative position in the part
  box (HEURISTIC). Anchored points follow view moves.
* **Dimension values** are always computed: paper distance / scale of the dimension's view (no view = 1:1).
  Angular in degrees. Ordinate X/Y (points {base, measured}): unsigned distance from the base along X/Y, drawn as a
  leader from the point to a common line (`offset` = that line's position across the axis relative to the base) with
  the value along the leader. Level mark (points {base, measured}): signed height difference, ESKD 90° triangle with
  its tip on a horizontal extension line `offset` paper mm beside the point (sign = side of the shelf), stem and shelf
  with the value; `levelUnit` metres (`formatLevel`: "+0,720", "-0,150", "±0,000") or millimetres ("+720").
  On pictorial views only an aligned dimension between two anchored points of the same part
  (any parts for plain isometric) gives the true 3D distance; everything else is flagged
  `drawings.drafting.not_true_length`.
* **Stale**: an anchor whose view or part is gone is NOT dropped: the entity is drawn at its last known position
  (`refreshAnchorPositions()` keeps it current), flagged in `DraftEntityState`, the dimension text gets " ?" and a
  Warning `drawings.drafting.stale_anchor` names entity, view and part.
* **Snapping** (`snapPoint`): endpoints, midpoints, centres, quadrants, intersections, perpendicular foot, on view
  geometry (anchored) and user geometry; nearest wins, ties by kind. Picking: `entityAt`, `entitiesInside`, `viewAt`.
* **Layers**: hidden layers are not drawn, exported or snapped; colour is a screen colour (exports are monochrome).
* **Export**: `toSvg(render.sheet)`, printing module PDF/print, `draftSheetToDxf()` (whole sheet in paper space
  1:1 mm).
* **Modify** (`drafting_modify.hpp`): offset, trim, extend, fillet, chamfer and explode as pure functions on the
  document returning the changed / added / removed entity ids (the Drawing Studio commits each as one undo step).
* Limits: ordinate values are unsigned (no negative side from the base), level marks always put the shelf above
  the level line, no text fonts beyond the generic one, hatch has no
  islands other than even-odd, anchors to hidden-line-removed segments use the part box (not machining).

## Limitations (honest list)

* HLR and section cutting handle axis-aligned boxes only. A rotated part is drawn with all 12 edges visible,
  hides nothing, is not cut, and is reported (`drawings.hlr.not_axis_aligned`). Machining (holes, grooves,
  cut-outs) and hardware are not shown in assembly views; panels are plain boxes there.
* No perspective views; isometric views are pictorial only (see above). No detail views (a `DetailMarker` only marks the region); view captions only on Drawing Studio sheets.
* Automatic dimensions are linear horizontal/vertical plus radius/diameter leaders of contoured parts (aligned
  and angular dimensions only as user dimensions in the Drawing Studio). Edge-face operations of contoured parts are drawn against the bounding rectangle.
* Edge-on contoured parts occlude with their full bounding box depth (only matters for geometry placed inside
  the notch of a rounded corner). Automatic
  dimensioning covers overall sizes and edge-on panel chains; set-backs (e.g. shelf 20 mm behind the front)
  are not dimensioned automatically — add a `UserDimension`.
* Text width is a **heuristic** (0.6 × height per code point); there are no font metrics in the core. Automatic
  layout guarantees no overlap between dimension texts/lines under that estimate; long notes and title-block
  values are not wrapped or clipped. Extension lines may cross other dimension lines (normal for stacked
  dimensions), and edge-band codes, hole labels and the grain arrow are not collision-checked (use text shifts).
* ESKD title block: column 26 is always drawn in the top left corner of the frame; additional columns 19–23 of the filing strip are not drawn; signatures are empty
  cells; text heights are fitted with the heuristic text width.
* Part drawings: pockets on edge faces are not drawn (`drawings.part.unsupported_operation`); edge-face
  operations appear only as hidden outlines in the face view (no separate edge views); `quantity` is supplied
  by the caller.
* Fit-to-page only considers reduction scales down to 1:100 and fails beyond that.
* DXF: R12 has no `$INSUNITS`/`$MEASUREMENT`; they are written only on request
  (`DxfOptions::writeUnitVariables`). No POLYLINE/SOLID/DIMENSION/HATCH entities (polylines → LINEs, arrowheads
  → three LINEs), no line weights, non-ASCII text as `\U+XXXX`, characters beyond U+FFFF as `?`. Generated
  sheets are exported to DXF as view geometry only; Drawing Studio sheets as a whole via `draftSheetToDxf()`.
* SVG text uses a generic font family; exact glyph widths depend on the viewer.
