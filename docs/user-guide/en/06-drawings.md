<!-- SPDX-License-Identifier: AGPL-3.0-only -->
# 6. Drawings

Open the **Drawings** tab. Drawings are regenerated after every change to the model.

## Choosing a drawing

The **Drawing** list starts with **Project overview** (the whole project, see below) and then offers, for each item:

* **— assembly drawing**: front view, top view below and left view to the right (ISO first angle) with automatic
  dimensions;
* **— isometric view**: pictorial view; **View from** front left or front right; **Balloons** adds part numbers (as
  in the part list) in circles with leaders;
* **— exploded view**: like the isometric view, with **Explode** factor (1 = not exploded; 1.5 = moving parts travel
  half the assembly size along their axis);
* for the selected item, one **part drawing** per part (indented).

## Project overview

**Project overview — dimensioned elevations, plan and isometric** is the first entry of the **Drawing** list (it
appears as soon as the project has at least one item). It is the overall drawing of the whole project, for example a
kitchen, that you hand to the customer or the fitter. Nothing is typed in: every number is measured from the model
and follows it when it changes.

The items are grouped into **runs**: straight lines of cabinets with the same direction and standing against the
same wall (the same back line, within 25 mm). An island or the run on the opposite wall is a run of its own. Each run
gets:

* **Front elevation** with chain dimensions. Below the view: the width of every floor-standing cabinet (base and
  tall) with the gaps between them, and under that the overall length of the run. Above it: the same chain for the
  wall units. At the left: the height chain (plinth, carcass, worktop, gap, wall unit) and the overall height. At
  the right: the heights from the floor to the worktop, to the lower edge of the wall units and to the top of the
  tall units.
* **Plan** (top view, front at the bottom) with the widths below and the **depths** at the left: the distinct front
  and back lines of the base and wall units and the overall depth.

After the runs comes one **isometric view** of the whole project with the **overall sizes** along the three axes
(length, depth, height); with a single run the chain of cabinet widths is added to the length. **View from** chooses
front left or front right. Items are classed automatically as base, tall or wall units by their height above the
floor, and a continuous worktop or plinth strip is attached to the run it overlaps.

**Sheets.** The program arranges the views itself. If all of them fit on the chosen paper at a readable scale, they
share one sheet; if not, each row of views gets its own sheet, and as a last resort each view gets one. Use **Sheet**
to page through the result. **A3** is enough for one or two short runs; a long run, an L- or U-shaped kitchen or a
project with many items usually needs **A2** (or A1) to keep the dimensions readable at **Fit to sheet**. A fixed
scale that does not fit is refused with the required and available size, as for other drawings.

**Export and print** work as for every drawing (PDF, SVG, DXF and **Print…**, see below). The elevations and plans
export to DXF at 1:1 mm; the isometric view exports as SVG or PDF. A project overview carries no manual dimension
edits: to add or change dimensions, place the same views in the Drawing Studio (next sections).

## Sheet settings

* **Paper**: A4–A1, **Landscape** or **Portrait**.
* **Scale**: **Fit to sheet** (largest standard scale that fits) or a fixed scale 1:1 … 1:50. A fixed scale that
  does not fit is refused with the required and available size, never silently changed.
* **Sheet**: when a drawing needs several sheets.
* **Zoom**: 100 % = real paper size on a correctly calibrated screen.
* **ESKD**: ESKD / DSTU sheet instead of the simple title block (see below). The default comes from **Edit ▸
  Preferences ▸ General ▸ Drawing sheets**.

## ESKD / DSTU sheets

With **ESKD** switched on, the sheet has the frame of GOST 2.301 (20 mm filing margin on the left, 5 mm on the other
sides) and the main title block form 1 of GOST 2.104 / ДСТУ ГОСТ 2.104 (185 × 55 mm) in the bottom right corner,
plus the 70 × 14 mm box (column 26) with the designation turned upside down in the top left corner. The program
fills in what it knows:

* **Name**: the drawing title; **designation**: the project name unless you type one;
* **Scale**, **Sheet** / **Sheets** (the sheet number and count of the drawing);
* **Drawn**: the author and date of the project;
* **Material** and **Mass** only on a sheet with a single part: the material name, and the mass from the material
  **density** in the library (left empty when the density is not set; the mass is never estimated).

Signatures are left empty for signing by hand. The paper must be at least 185 mm wide.

In the **Drawing Studio** every sheet has its own **ESKD title block** group in the sheet panel: tick it, then type
the designation, material, mass, letter, organisation and the surname and date of each person (Drawn, Checked,
Tech. control, Std. control, Approved) and press **Apply sheet**. Empty fields keep the automatic values. New sheets
take the ESKD setting from the preferences.

## Drawing Studio: project elevation and project plan

In the Drawing Studio, **View** in the view panel offers, besides Front, Back, Left, Right, Top, Bottom, Isometric
and Exploded, two project kinds: **Project elevation** and **Project plan**. They draw the front elevation and the
plan of a run exactly as in the project overview (item width chain with gaps, wall units, heights, depths, overall
sizes), but as ordinary views on your sheet: you choose the scale, move them, add your own dimensions, notes and
lines, and combine them with part views on one sheet. Tick the items to include (none ticked = the whole project),
choose the kind and press **Place view…**. The dimensions are measured from the model and follow its changes.

## Drawing Studio: one view per run

A project elevation or plan shows one straight run of items. When the items you place form several runs (for
example an L-shaped kitchen), **Place view…** puts one view per run on the sheet, one above the other, each
captioned with its run ("Run 1", "Run 2", …). For an existing view, choose the run in **Run** in the view panel and
press **Apply view**.

## Drawing Studio: part drawings

**Create part drawings…** in the view panel adds sheets with one drawing for each distinct part of the ticked items
(none ticked = the whole project), like bCAD's part drawings and blank sizes. Identical parts (same material, size,
edge bands, machining and shape, as in the cut list) are drawn once with their quantity and part numbers. Each
drawing shows the face view with holes, grooves and the outline, automatic dimensions, the part name, material,
**finished size**, **cut size** (blank size after the edge band allowance, the same value as in the cut list), edge
bands on each edge and the quantity.

Choose which parts to draw: **All parts**, **Only parts with machining** or **Only shaped parts**, the **paper** (A4
portrait, A4 landscape or A3 landscape) and the **ESKD title block**. Each drawing gets the largest scale of 1:1, 1:2,
1:5, 1:10 or 1:20 at which it fits the sheet; small parts share a sheet, and a new sheet is started when one is
full. The **Quantity** of a part drawing can be changed in the view panel.

## Drawing Studio: modify tools

The tool bar of the Drawing Studio has the drafting edits of a 2D CAD program. Each finished edit is one step of
**Undo**. Values are paper millimetres, like all lines you draw on the sheet. The tool keys work while the sheet has
the keyboard focus (click the sheet first).

| Tool | Key | How it works |
|------|-----|--------------|
| **Offset** | O | Click a line, polyline, circle or arc, then click the side for the parallel copy. The tool stays on the same object, so more clicks add more copies; Esc picks another object. |
| **Trim** | T | Click each piece to remove: it is cut at the nearest crossing objects. Click piece after piece; Esc stops. |
| **Extend** | E | Click near the end of a line, arc or open polyline: it is lengthened to the next object. Click end after end; Esc stops. |
| **Fillet** | F | Click two lines on the parts to keep: they are joined by an arc of the typed radius (radius 0 makes a sharp corner). |
| **Chamfer** | Shift+F | Click two lines: they are joined by a bevel at the two typed distances (the first distance on the first line). |
| **Explode** | X | Splits the selected polylines and rectangles into separate lines. |

Offset distance, fillet radius and chamfer distances are shown in a value box near the cursor. Type a number (for a
chamfer two numbers, for example `5x10`; Tab moves between them) and press Enter: the value is used and remembered
for the next use of the tool while the program runs. The status line shows the current value and what to click; if an
edit is impossible (for example the lines are parallel or the radius does not fit), the reason appears there and the
drawing does not change. After an edit the new or changed objects are selected.

## Drawing Studio: ordinate dimensions and level marks

**Ordinate X** and **Ordinate Y** dimension many points from one base, as ESKD ordinate dimensions: click the base
point (it gets the value 0), then click each point to dimension. Every point gets a leader to a common line beside
the base with its distance from the base along X (or Y), in model millimetres at the view scale. Snap to the corners
of a model view so the values follow the model when it changes. Enter or Esc ends the series.

**Level mark** marks heights as on building drawings (a triangle with its tip on the level, on a shelf with the
value): click the base point (zero level), then the point to mark, then where the mark goes; the shelf points away
from the point. The value is signed: in metres with three decimals (`+0,720`, `-0,150`, `±0,000`) or in millimetres
(`+720`). Choose the unit in the menu of the **Level mark** button; with level marks selected, the choice also
changes them (one Undo step).

Ordinates and level marks on a pictorial (isometric or exploded) view are marked as not true lengths, as other
dimensions there.

## Editing dimensions (annotations)

The panel to the right of the sheet:

1. Click a dimension on the sheet (it turns blue).
2. Change **Offset** (paper mm; negative = below / left), replace the **Text** (empty = measured value), **Hide** it,
   or **Reset** it.
3. To add a dimension: choose horizontal or vertical, press **Pick two corners**, click near two part corners in the
   same view. It follows later size changes.

All edits are saved in the project and are undoable. A replaced text whose measured value has changed is marked
**STALE** and drawn with `*` (e.g. "800 *"); an edit whose element no longer exists is **ORPHAN**. Select it and
press **Remove edit**, or re-type the text.

## Export

Buttons in the workspace or **File ▸ Export**:

| Format | Result |
|---|---|
| **PDF…** | Vector PDF, exact scale, one page per sheet |
| **SVG…** | One SVG file per sheet |
| **DXF…** | One DXF file per view, model space 1:1 mm (assembly and part drawings only; pictorial views export as SVG or PDF) |

## Printing at exact scale

1. **File ▸ Print drawing…** (Ctrl+P) or **Print…** in the workspace.
2. In the printer dialog **switch off "fit to page" / scaling**.
3. If the sheet does not fit the printable area, you are asked whether to print it fitted to the page; such a print
   is stamped "not to scale" with the factor.
4. **Measure the 100 mm calibration mark** on the printout with a ruler. If it is not exactly 100 mm, the printer
   driver scaled the page. The program cannot detect driver scaling.

Limitation: hidden lines are exact only for box-shaped parts; a shaped part hides other parts as its bounding box.
