# Known limitations

Honesty rule (ARCHITECTURE.md 4.7): nothing is labelled as working unless it is implemented and tested. This list starts with limitations that follow from the architectural decisions and is extended as features are added.

## Geometry and drawings
* Hidden-line removal is rule-based and exact **for box-shaped parts only** (ADR-0002). Curved, tilted or free-form parts are not supported by drawings/HLR.
* No STEP import/export. The optional Open CASCADE backend is planned, not implemented. Exchange is limited to the neutral formats listed in `docs/research/interoperability.md`, as and when implemented.
* 2D boolean operations are not available. Offset, trim, extend, fillet and chamfer exist only for Drawing Studio sheet geometry (lines, polylines, circles, arcs), not for part contours.

## Dimensions and data
* Part sizes are finished sizes; cut size = finished size - band thickness + the band's pre-milling allowance (ADR-0004). **No trimming or glue-line allowance** is modelled. CNC programs of rectangular parts assume the finished, banded panel unless the saw blank is chosen as stock.
* Rounding: values are not rounded internally; displayed sums may differ from displayed lines by 0.1 mm (ADR-0003).
* **Hardware dimensions and drilling patterns are generic and unverified**; they are not taken from manufacturer data and are flagged as unverified. Check against the manufacturer's documentation before production.
* Edge-band and material libraries contain example data, not vendor-verified catalogues.

## Cutting and nesting
* Cutting and nesting use **heuristics, not optimal solvers**; results can be worse than commercial or exact solutions. Layouts are validated independently, but optimality is not claimed.
* True-shape nesting is not yet specified as complete; quality is untested against benchmarks.

## CAM
* **No verified CNC postprocessor.** No output has been run on a physical machine. Any generated machine code must be validated and reviewed by a qualified operator (`docs/research/cam-and-postprocessors.md`).
* The machine profile and the built-in tools are fictional. Holes in panel edges are not machined (they are listed as not possible); many back grooves and drawer parts need tools the built-in list does not have.
* Proprietary machine formats (Homag, Biesse, SCM and others) are not supported.

## Project files and plugins
* `.fosp` checksum is an integrity check, not a security signature (ADR-0006). Atomic save behaviour is a design decision; its test status must be checked per release.
* Plugins: only declarative data plugins are planned for phase 1; code-executing plugins are not supported (ADR-0007, status Proposed).

## Licensing
* `LICENSE` holds the AGPL-3.0 text sourced from the **SPDX licence list**, whose line wrapping differs from the text published on gnu.org. It is **to be byte-compared with the gnu.org text when gnu.org is reachable**; until then the legal text equivalence is not verified.
* Qt module licences and OCCT licensing details are recorded as unverified in `THIRD_PARTY_LICENSES.md`; a legal review is outstanding.

## Interoperability
* No import/export with bCAD, Astra, PRO100, GibLab or ViyarPro is implemented; their formats are unverified (`docs/research/interoperability.md`).

## Contoured parts (phase 12, ADR-0008)

* Contours are lines and circular arcs only (no splines); one contour kind per part in furniture
  definitions; custom outlines must be given counter-clockwise; cut-outs are never edge-banded.
* Hardware placement rules do not know about outlines: a fitting in a removed area is reported as an
  error, not moved.
* Drawings: a face-on shaped part hides other parts as its bounding box (diagnostic
  `drawings.hlr.shape_approximated`); sections hatch shaped parts as boxes.
* Validation: two shaped parts that are not parallel get a conservative box-based fallback; outline
  erosion uses miter joins, so slivers thinner than about 0.41 x tolerance at sharp corners can be missed.
* CAM: sharp inside corners stay rounded with the tool radius (warned); no tabs, ramps or part-in-part
  ordering; raw edges lying on the blank boundary are only verified when a blank allowance is set.
* The shared hole triangulator may omit zero-area corners; meshes built from such rings would not be
  closed (covered by watertightness tests; not observed).
* Nesting settings are project-wide (not per material). Shaped parts are nested separately from the
  saw layouts of the same material (no combined sheet use of guillotine and nested parts).

## Kitchen and wardrobe features (T-044 … T-059)

- **Generic hardware only.** The sliding-door track system, cabinet hangers, wall rail, inset/half hinges and lift fittings are generic models with `dimensionsVerified = false`. Check every drilling position against the real fitting's data sheet before production.
- **Sliding doors:** one inset two-lane system; no face-mounted tracks, soft-close or door-weight checks. A sliding section cannot hold other fronts.
- **Corner cabinets:** blind corner and 90° L-shape only. Bi-fold corner hinges are not modelled; the L-shape uses two independent doors.
- **Appliance housings:** niche and gap sizes are generic parameters, never matched to a real appliance; no plinth notching, appliance fixings or worktop over a dishwasher gap are generated.
- **Worktops and plinths:** straight runs and L shapes of two runs at 90° with a square butt joint (no mitres, connector-bolt pockets, U shapes, wall scribing or plinth clips; no L-shaped plinth). *Update* does not pick up cabinets added beside a run, and cut-outs keep their distance from the left end of the run. Worktops and plinths made before this feature must be added again once.
- **Frame-and-panel fronts:** generic frame defaults; the panel uses the front material (with a thickness warning) until a panel material is chosen. Not available for sliding doors, appliance fronts, L-corners or contoured fronts.
- **Quotes:** batch quotes (`fos batch`) ignore own lines, discounts and the other terms saved with a project, and the customer version exists only in the desktop app. The rounded total goes to the nearest step, so it can be lower. Missing prices are listed as unpriced, never estimated.
- **Packing lists:** weights need a material density; hardware and packaging weight are not included. Assembly sheets give a generic, role-based order, not a verified instruction.
- **Plan view:** footprints exclude handles and feet; gaps are measured along X between bounding boxes.

## Desktop test version (0.1.0)

- **Installer and updates:** the Windows installer is not code-signed, so SmartScreen warns on first run. The update apply step (folder swap or silent installer run) has not yet been exercised on a real Windows machine.
- **Language:** changing the language needs an app restart (only the Welcome dialog switches live). Engine messages, packing/worktop notes and generated part names stay in English.
- **Free modelling:** the 3D view has no drag-move; move items with the Move/rotate dialog or in the Plan view. Mirror truly reflects only rectangular panels aligned with the mirror plane; cabinets and shaped panels get a mirrored position only.
- **Drawings:** recessed grip pockets are not drawn in the 3D view and are left out of DXF export (with a warning).

## Modelling tools, joints and Drawing Studio (0.1.0-beta.3)

- **3D tools:** faces must be square to the project axes; snapping and gap dimensions use part bounding boxes and only nearby parts; Move shows an outline preview rather than moving the model live.
- **Oriented panels (Ctrl+Shift+H/V/F):** where a cavity is open on one side (e.g. an open front) its edge is estimated from the surrounding panels; a typed thickness needs a library material of exactly that thickness.
- **Joints:** panels are treated as bounding boxes (shaped outlines are ignored) and only axis-aligned panels are detected; face-to-face screws go in one row; project compare and merge do not include joints yet.
- **Groups:** there is no automatic `thickness` parameter (add it to the group); a formula typed into a panel's length/width in Placement is stored as the resulting number.
- **Drawing Studio:** layer colours are screen-only (exports and prints are black); DXF is exported at paper scale; dimensions snapped to points other than corners/midpoints keep their relative position in the part box; ordinate dimensions, trim, offset and fillet are not available.

## Drawing Studio drafting

* Offset, trim, extend, fillet and chamfer work in paper millimetres, not model millimetres; typed values are remembered only while the program runs. Engine error messages in the status line are English only.
* Ordinate values are unsigned and one series ends on a common line 10 mm from the base. The shelf of a level mark is always drawn above the level line.
* Picking takes the nearest object, so a dimension lying on a line can be picked instead of the line.

## ESKD sheets and part drawings

* ESKD title block: column 26 is always at the top left; columns 19–23 of the filing strip are not drawn; signature cells stay empty; long values are shrunk to fit (estimated text width), not wrapped.
* The ESKD designation defaults to the project name. Mass is filled only on a single-part sheet and only when the material density is set.
* Per-run project views are stacked around the click point and may run off the sheet.
* Part drawing sheets use scales 1:1 … 1:20 only; a part that does not fit at 1:20 stops the command.

## Bent panels (ADR-0009)

* One arc only (no S-curves or several radii), at most 180°, bent along the length only. A bent panel cannot also have a contour; cabinet parts cannot be bent (free panels only).
* Hidden lines of bent panels in drawings are approximate: a bent panel is hidden by other panels but hides nothing, is not cut by section planes, and occludes as its bounding box in the isometric view.
* Machining on bent panels is kept and drawn in flat coordinates (part drawing, CAM); the 3D view and assembly drawings do not show it on the bent body.
* The minimum bend radius warning (8 × thickness) is a generic rule of thumb, not material data. The render shows bent panels with flat-shaded facets. The CLI cannot edit a bend.

## Profile parts (ADR-0010)

* Straight runs only; no coping, notches or holes along a profile; end cuts are square or mitre only. Profiles are free items only, not inside cabinets or templates.
* Pictorial views and overview runs leave profiles out (with a diagnostic); orthographic views flag them approximate; there are no part drawings for profiles.
* The overlap check uses oriented bounding boxes, so a hollow or L-shaped section counts as its full box.
* Bar plans do not nest mitred ends against each other. Only the default profile saw settings are editable in the app. Mirrored copies do not reflect the section.

## Shelves, connectors and edge bands

* Spacing rules work only in rectangular cabinets; a partition rule repeats one template in every compartment. Boards placed between two free panels do not follow later edits of those panels.
* The companion dowel and its 32 mm offset are generic. Cabinets have no cam-lock construction, so replacing with cam locks changes only free-panel joints. Mirror works only for edge-to-face joints of axis-aligned panels.
* "Close with edge band" judges visible edges from geometry only (walls and appliances are not considered; the floor is z = 0); on cabinet parts it writes per-edge overrides.
* The project overview's isometric overall dimensions measure the bounding box of all items, so for L-shaped layouts their extension lines may start in empty space.

## Projections: shapes and machining

* Shapes and machining are edited on flat panels square to the project axes; glass, bent and tilted panels are refused there. Notches cannot cut through curved edges.
* An edit of a cabinet part converts the cabinet to panels first (asked once per session, one Undo brings it back).
* *Copy machining to…* does not copy openings or the joint holes of free panels. A hole row is moved and deleted as a whole.
* The reasons for a refused shape or machining edit are in English only.

## Room

* The room is for display and planning only (plan, 3D view and render): walls, windows and doors never appear in production documents, and furniture is not checked against openings. The warning about furniture running into a wall uses bounding boxes.
* Walls can be moved and resized in the plan, but corners cannot be added or dragged there; a wall that continues in line with its neighbour is edited in Project ▸ Room…. Openings are rectangular and must fit inside one wall without overlapping another opening.

## Render

* A CPU path tracer: a clean Full HD or 4K picture can take minutes on an ordinary PC; light through windows converges slowly.
* Decor pictures are flat colour, for board materials only, and start at the same point on every panel; the project stores the path of the file, not the picture, and files on network shares are refused. No bump or normal maps. Without a picture, wood, stone, marble, concrete, brick and tiles are generated patterns, chosen from keywords in the material name and texture text (English and Ukrainian); unknown names get a plain colour.
* Holes, grooves and other machining are not modelled; of the hardware only bar handles are drawn (as generic bars). Bent panels show flat-shaded facets.
* Profile parts take the section's colour; metal or wood is guessed from the section's name, material and finish text.
