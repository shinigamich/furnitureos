<!-- SPDX-License-Identifier: AGPL-3.0-only -->
# 2. Creating furniture from templates

## Start a project or add a unit

* **File ▸ New from template ▸ …** starts a new project with one unit.
* **Edit ▸ Add cabinet ▸ …** adds a unit to the open project, to the right of the existing ones.
* **Edit ▸ Duplicate item** (Ctrl+D) copies the selected item; **Edit ▸ Delete item** (Del) removes it.

Steps:

1. Choose the template.
2. In the dialog enter **Width**, **Height (including plinth)** and **Depth** in mm. The fields start with the
   template's own default size.
3. Press **OK**. All other parameters keep the template defaults; change them later in the inspector
   ([chapter 3](03-editing-cabinets.md)). An impossible size is refused with the reason.

New projects use **generic placeholder materials and fittings without prices**. Set up your real boards, edge
bands and prices in **Project ▸ Libraries…** ([chapter 4](04-materials-and-libraries.md)).

## Templates in the desktop application

| Template | Default W × H × D (mm) | What you get |
|---|---|---|
| Base cabinet | 600 × 820 × 560 | Kitchen base unit with door pair and adjustable shelf |
| Wall cabinet | 600 × 720 × 320 | Wall unit with a single door and two shelves |
| Tall cabinet | 600 × 2100 × 560 | Tall unit: two stacked sections with shelves behind one door |
| Drawer unit | 600 × 820 × 560 | Drawer stack, **fronts only** (no boxes) |
| Drawer unit with boxes | 600 × 820 × 560 | Same, with a drawer box on generic ball-bearing slides behind every front |
| Wardrobe section | 1000 × 2200 × 580 | Two columns (shelves left, one shelf right) behind a door pair |
| Open shelving | 800 × 1800 × 300 | Two stacked sections with shelves, no fronts |
| Blind corner cabinet | 1000 × 820 × 560 | Base corner unit with a 500 mm fixed blind panel on the left |
| L-shaped corner cabinet | 900 × 820 × 560, leg B 900 × 560 | 90° L-shaped base corner unit with two independent doors |
| Tall oven housing | 600 × 2100 × 560 | Two drawers, an open oven niche (595 mm high) and a door above |
| Dishwasher gap with decor front | 618 × 820 × 560 | 600 mm appliance gap, end panel on the right, decor front fixed to the appliance door |

The default sizes are those reported by `fos new --help`; the dialog always shows the current defaults.

### Corner units

Select the corner cabinet. The **Parameters** tab has a **Corner** group:

* **Blind corner:** **Blind side** (left or right, seen from the front; the door is hinged on the other side) and
  **Blind panel width**.
* **L-shaped corner:** **Width** and **Depth** are those of leg A (rear wall); **Leg B length** and **Leg B depth**
  set the leg along the left wall.

Only blind corners and 90° L-shapes exist. Bi-fold corner hinges are not modelled.

### Appliance units

* **Tall oven housing:** the niche is a section with the front type **Appliance niche (open)**. Under **Niche
  ventilation** choose none, a slot in the shelf below, or a cut-out in the back panel, with its size and distances.
* **Dishwasher gap:** no carcass, only end panel(s) and a decor front that is fixed to the appliance door.

> **Appliance sizes are generic.** Niche height, gap width and ventilation are never matched to a real appliance.
> Always check the appliance's installation sheet. No plinth notching, appliance fixings or worktop support over
> the gap are generated.

### Wardrobes

Start from **Wardrobe section** and build the interior on the **Interior** tab: split into columns, add shelves, a
**clothes rail**, **inner drawers** behind the doors, or **sliding doors** ([chapter 3](03-editing-cabinets.md)).
For a wider wardrobe, add several sections side by side (**Edit ▸ Add cabinet**) and align them in the **Plan** tab.

### Desks and tables (command line only)

Desk and table templates exist in the engine, but **not yet in the desktop menus**. Create them with the
command-line tool, then open the file in the desktop application:

```text
fos new desk.fosp --template desk       (1400 × 740 × 700: end panels, modesty panel, cable slot, 3-drawer pedestal on the right)
fos new table.fosp --template table     (1600 × 750 × 800: top on four generic legs)
```

In the desktop application you can change the general parameters (width, height, depth, …), materials and produce
all documents. Desk options (legs or panel ends, modesty panel, cable slot, pedestal) cannot be changed in the
desktop window yet. The legs are **generic** fittings: check the real legs' data sheet.

## Free panels

A free panel (for example a single shelf or a shaped board) is created with **File ▸ Import DXF outline…**
([chapter 11](11-files.md#importing-a-dxf-outline)), by a worktop or plinth ([chapter 5](05-kitchen-tools.md)),
or comes from a component.

### Bent panels

A free panel can be **bent** along its length, like a radius door or a curved end panel: a straight part, one
arc and another straight part. Add a panel (**Edit ▸ Add panel…**), select it and open the **Bend** section in
Properties:

* tick **Bent panel**;
* **Radius** and **Radius measured on** (inner surface, neutral layer or outer surface);
* **Angle** in degrees, up to 180;
* **Inside of the bend**: face A or face B on the concave side;
* **Straight before** and **Straight after** the arc, in mm;
* **Flat blank measured on**: the layer whose length is the flat blank (developed) length. The neutral layer is
  the usual choice; use another one if your bending table says so.

Press **Apply** (one undo step). The panel's length becomes the flat blank length (straight before + arc + straight
after); the summary line under the fields shows it. If the length is an expression, **Straight after** follows from
it and cannot be typed. Untick **Bent panel** and apply to make the panel flat again (it keeps the flat blank
length).

What you get:

* the 3D view, the photo render, the OBJ export, snapping and collision checks use the bent shape;
* assembly drawings draw the bent outline from short straight pieces, and the isometric view draws the bent body.
  Hidden-line removal is **approximate** for bent panels: other panels hide them, but a bent panel hides nothing,
  not even its own far edges; a note in the drawing's diagnostics says so;
* the part drawing shows the **flat blank** with centre lines at the start and end of the arc and a note such as
  "Bent: R 300 inner, 90°, inside face A, straights 100 / 50 mm, developed on neutral; flat blank shown";
* the part list, cut list and labels get a **Bend** entry; cutting plans, nesting and CAM use the flat blank and
  say that **bending is a manual step** (CAM machines the flat blank in its flat coordinates);
* validation warns when the inner radius is smaller than 8 × the thickness. This is a **generic rule of thumb**,
  not data for your material: check with your supplier how tightly the board (for example a bendable plywood or a
  kerfed board) may be bent.

Not yet possible: more than one arc, an angle above 180°, a bent panel that also has a shape (contour), bent
cabinet parts.

## Profiles

A **profile** is a cross-section extruded along a length: a cornice, a plinth or skirting profile, an aluminium
frame profile, a handle profile, a rail, a tube post or leg, a glazing bead or a trim. It is a project item of its
own, next to cabinets and panels.

### Add a profile

Choose **Edit ▸ Add profile…**:

* **Section**: a section of the project library, or one of the generic built-in sections (rectangle bar 40 × 20,
  square tube 20 × 2, round tube 25 × 2, L angle 30 × 30 × 3, quarter round R 20, cove cornice 60 × 60). The
  built-ins are **generic shapes without price**; the one you choose is copied into the project library, where you
  can enter its price per metre and stock length;
* **Length**: the long-point length. With mitred ends it is measured between the long points;
* **Runs**: along X (left to right, the section stands with its width towards the back and its height up), along
  Y (front to back) or along Z (upright, a post or leg);
* **Start cut** and **End cut**: 0° is a square cut, 45° a corner mitre (up to 80°). The sign chooses on which side
  of the section the long point lies; the plane chooses whether the mitre runs across the section width or height;
* **X / Y / Z**: the minimum corner of the profile's box. With a cabinet selected it starts on top of the cabinet
  (a cornice), otherwise right of the model.

The line under the fields shows the resulting box or the reason the profile cannot be made (for example two mitres
that meet inside a short piece). **OK** adds the profile in one undo step.

### Edit a profile

Select the profile. **Properties** shows its name, the **Placement** fields (position and rotation about all three
axes) and the **Profile** section: section, length and both end cuts. Press **Apply** (one undo step). The summary
shows the section size and area, the short length between the mitres, the price per metre and the stock length, or
says that they are unknown. The 3D move, rotate, copy, array and mirror tools work on profiles as on panels; pushing
an end of a profile in the 3D view changes its length.

### Profile sections in the library

**Project ▸ Libraries… ▸ Profiles** lists the sections of the project. A section has an id, a name, manufacturer,
code, supplier, material and finish (free text), the **stock length** of a bought bar and the **price per metre**
(0 = unknown in both), a colour and its outline:

* **Shape**: rectangle bar, rectangular tube, round tube or bar, L angle, quarter round or cove cornice, with their
  sizes; the drawing on the right shows the section;
* **Import DXF outline…**: the largest closed loop of the file is the outline, closed loops inside it are holes
  (tubes). Lines, arcs, circles and polylines are read; units come from the file, otherwise millimetres;
* **Current outline (kept)** leaves the stored outline as it is.

A section that a profile uses cannot be deleted; a change that would break a profile (for example a section too wide
for its mitres) is refused with the reason. Sections are also written to and read from `.foslib` library files.

### What you get

* 3D view, snapping (corner and middle points of the long edges), selection and collision checks. Collisions with
  panels and other profiles are checked **by bounding boxes**: the section shape and the mitres are not taken into
  account, and the warning says so;
* assembly drawings show the section outline at both ends and lines along the length; on mitred ends the drawn
  outline follows the cut. Hidden-line removal is **approximate**: panels hide profiles, a profile hides nothing. The
  isometric view and the overview drawings do not show profiles yet (a note says so); there are no part drawings of
  profiles;
* **Production** has the tabs **Profiles** (one row per length and end cuts, with the short length, quantity and
  metres) and **Profile sections** (pieces, metres, stock length, a lower bound of bars, cost); both export as CSV.
  The job pack gets a **Profiles** section when the project has profiles;
* the **Cutting** workspace plans the bars per section (see [chapter 8](08-cutting-and-nesting.md));
* **Quotes** price profiles per metre. A section without a price is listed as **unpriced** and is not in the total;
  no price is ever guessed;
* on the command line, `fos report <file.fosp> profiles` and `fos report <file.fosp> profilesections` print the
  tables, and `fos profile-cut <file.fosp>` prints the bar plans.

Not yet possible: curved or swept profiles, copes and notches, end caps, profiles inside cabinets (profiles are free
items), per-section saw settings in the application (the command and file support them).
