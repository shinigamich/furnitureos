<!-- SPDX-License-Identifier: AGPL-3.0-only -->
# 3. Editing cabinets

Select the **cabinet** (not one of its parts) in the browser or the 3D view. The **Properties** panel shows the
name and three tabs: **Parameters**, **Construction**, **Interior**. Part sizes always follow from these settings;
you never type a part size directly.

## Parameters tab

1. Find the parameter (grouped by kind; each has a title and, in small print, the name used in
   expressions; **Filter parameters** searches titles, names and descriptions).
2. Type a number (`900`, `812.5`, `812,5`, `900 mm`) or an expression over other parameters (`depth + 140`, `width / 2`).
3. Press **Enter**.

* Parameters in *italics* are **derived** (calculated from others). Typing a value **pins** it; **Reset** returns
  to the standard formula.
* A refused value (unknown name, syntax error, a size that cannot be built) is shown in red and nothing changes.
* Each accepted change is one undo step; the Edit menu names it, e.g. "Undo Set width of Base cabinet to 900".

## Construction tab

* **Construction**: top and bottom joints, top panel or rails, back panel mounting, plinth (feet, plinth panel
  with sides to the floor, or none), top, bottom and divider fasteners (confirmat screws or dowels), **Drill shelf-pin holes**.
* **Materials**: **Carcass**, **Back panel**, **Fronts**, **Drawer boxes**, **Drawer bottoms** and the edge bands
  for **Visible edges**, **Hidden end edges** and **Front edges**, chosen from the project library.
* **Hardware**: **Hinge**, **Handle**, **Shelf pin**, **Confirmat screw**, **Dowel**, **Foot**, **Sliding system**,
  **Cabinet hanger** (optional) and **Wall rail**. Only fittings of the matching kind from the project library are
  offered. A cabinet hanger needs a grooved back with enough groove distance (or no back); the panel tells you the
  required distance.

## Interior tab

The interior is a tree of **sections**: "Whole interior" at the top, below it the sections of each split, with
size and content. Select a section first, then use the controls below.

### Splitting into sections

1. Set **Into sections** (2–9).
2. Press **Split vertically** (side by side, separated by partitions) or **Split horizontally** (stacked,
   separated by fixed shelves). The new sections get equal shares.
3. To size a section: select it, type in **Size** and press **Set size**:
   `300` = 300 mm fixed, `1*` / `2*` = share of the remaining space, other text = expression (`width / 3`).

**Remove split** turns a split section back into one empty section (its front is kept). **Empty interior** removes
everything (sections, shelves, fronts).

### Shelves

Select a section that is not split and set **Shelves** (adjustable shelves, evenly spaced).

To place the shelves another way, choose a **Placement**, type the value and press **Place shelves**:

| Placement | Value | Example (clear height 684 mm, 18 mm shelves) |
| --- | --- | --- |
| **Count, evenly** | number of shelves | `2`: equal gaps of 216 mm |
| **Fixed step** | pitch in mm from the bottom of the section to the top face of each shelf; the rest stays at the top | `320`: shelves at 302 and 622 mm |
| **As many as fit (minimum gap)** | smallest clear gap in mm; as many shelves as fit, evenly | `250`: one shelf, gaps of 333 mm |
| **At positions** | distances in mm from the bottom of the section to the underside of each shelf, separated by `;` | `300; 500` |

A step, a minimum gap or a list of positions is **saved with the cabinet** and applied again when you change its
height: with a step of 320 mm, a cabinet made 1000 mm high gets a third shelf. **Count, evenly** is the ordinary
shelf count. A rule that does not fit (a step not larger than the shelf thickness, a position outside the section)
is refused with the numbers. Rules work in rectangular cabinets; corner units, appliance gaps and desks keep the
plain shelf count.

### Partitions and fixed shelves by rule

In the **Partitions by rule** box, choose **Boards**: **Partitions (side by side)** or **Fixed shelves
(stacked)**, then a **Placement** and a **Value** as for shelves (the count is the number of partitions; a step is
measured from the left of the section to the right face of each partition) and press **Place partitions**.

Example: an interior 1164 mm wide with a step of 400 mm gets partitions at 400 and 800 mm (their right faces);
made 1600 mm wide, it gets a third one at 1200 mm.

The section gets one child, shown as **Section 1 (every compartment)**: what you put there (shelves, a shelf
rule, a clothes rail, inner drawers, a further split) is repeated in **every** compartment, so after a resize the
new compartments are furnished too. The size of this child is not used. **Remove partitions** turns the section
back into one section with that content. The rule is saved with the cabinet.

### Clothes rail

1. Select a section that is not split.
2. Tick **Clothes rail**, set **Height from top** (rail axis below the panel above) and choose the **Rail** and
   **Supports** from the library.
3. Press **Apply clothes rail**.

Refused (with the reason): a section that is split, has adjustable shelves, is less than 500 mm deep, leaves
less than 800 mm hanging space below the rail, or has a front other than door, door pair or sliding doors. These
limits are generic rules of thumb.

### Fronts

Select the section, choose **Type** under **Front of the section**, fill the fields and press **Apply front**.

| Type | Notes |
|---|---|
| **No front** | Open section. |
| **Single door** | Hinged left or right; overlay; **Cup hinges**; handle position. |
| **Door pair** | Two doors over the opening. |
| **Drawer stack** | **Drawer heights** bottom to top, separated by `;`, e.g. `140; 1*; 1*`. |
| **Lift-up flap** | Hinged at the top edge; one generic lift mechanism per side. Not possible in a section closed by stretcher rails; a cabinet too low, too tall or too shallow for the lift is refused. |
| **Sliding doors** | Number of doors 2–6, or an expression such as `if(width > 2000, 3, 2)`. Inset doors in a generic two-lane track (**Sliding system** on the Construction tab). A sliding section cannot hold other fronts. |
| **Appliance niche (open)** | Open niche for an appliance, with optional ventilation ([chapter 2](02-templates.md#appliance-units)). |
| **Appliance decor front** | A front fixed to an appliance door, no hinges. |

**Overlay**: full overlay, half overlay, or inset (inside the opening). **Handle**: none, centred, top, bottom.

### Drawer boxes

For a **Drawer stack**, set **Drawer boxes** to **Box on slides** to get a box (two sides, inner front, back,
bottom) behind every front, carried by two **Slides** (library entries of kind drawer slide: ball-bearing or
undermount), with the **Drawer bottom** in grooves or nailed under. The box size follows the opening, the cabinet
depth and the slide rules. Impossible combinations (nailed-under bottom on undermount slides, cabinet too shallow
for the shortest slide) are refused. Box materials: **Drawer boxes** and **Drawer bottoms** on the Construction tab.

### Inner drawers (behind a door)

For wardrobes and pantry units: drawers inside a section that is **not split**, behind a door, door pair or sliding
doors (no adjustable shelves or rail in that section).

1. Tick **Drawers behind the door**.
2. **Heights**: one compartment per drawer, bottom to top, e.g. `200; 1*; 1*`.
3. Choose **Slides**, **Drawer bottom**, **Box joints**, **Front** (box front only, or a facia in front of the box)
   and the **Facia handle** (grip cut-out or none).
4. Press **Apply inner drawers**.

### Frame-and-panel fronts

For a single door, door pair, flap or drawer stack set **Style** to **Frame and panel** (instead of **Slab**):
two stiles, two rails and a panel in a groove. Set **Stile width**, **Rail width**, **Panel thickness**, **Groove
depth**, **Panel clearance**, **Frame joint** (stub tenon or dowels) and **Panel material** (empty = the front
material, with a thickness warning). The frame values are generic defaults. Not available for sliding doors,
appliance fronts, L-shaped corners or shaped fronts.

**Glass-panel fronts:** the engine can build frame fronts with a glass pane in a rebate (the pane is listed as a
bought-in item, [chapter 7](07-production.md#bought-in-items)), but the desktop application **cannot switch a front
to glass yet**. Such fronts appear only in projects or components made elsewhere.

## A single part: facts, overrides and shapes

Select a part to see its finished size, cut size (finished size minus edge band thickness, plus any pre-milling allowance), material, grain,
edges and number of machining operations, plus its **Id** (needed for some command-line tools).

* **Override for this part**: another material, and each edge L1 / L2 / W1 / W2 as "Cabinet rule", raw (no edge
  band) or a library edge band. **Remove override** returns to the cabinet rules.
* **Shape**: rounded corners, an arc edge or a custom outline, plus rectangular or round cut-outs; press **Apply**.
  Shaped parts are routed, not sawn ([chapter 8](08-cutting-and-nesting.md#router-nesting-for-shaped-parts)).
  Details: [Getting started](../getting-started.md), section 5.

## Free panels: shelves between, connectors, edge bands

### Shelves or partitions between two panels

Select two free panels with a gap between them (for example two sides), right-click and choose **Shelves /
partitions between…**. Choose the **Boards** orientation (suggested from the two panels: shelves between two sides,
partitions between a bottom and a top), the **Material**, an optional edge band for the **Front edge (L1)**, a
**Placement** (count, fixed step, as many as fit, at positions, as above) and its **Value**. The dialog shows the
number and size of the boards and where they go; **OK** adds them all as one undo step.

Example: two sides 720 mm high, 764 mm apart, **Count, evenly** `2` gives two 764 × 560 mm shelves at 228 and
474 mm; **Fixed step** `300` gives shelves at 282 and 582 mm.

These boards are ordinary free panels: unlike shelves by rule in a cabinet, they do **not** follow when the two
panels move or change size.

### Connectors: edit, copy to the opposite end, mirror, replace

Select a free panel; the **Joints** box lists its connectors. **More** on a joint offers:

* **Edit pattern…**: the **Connector** type, **Count** (Automatic = from the **Maximum spacing**, otherwise the
  usual rule of thumb), **Edge distance** (first and last connector from the ends), **Maximum spacing**,
  explicit **Positions** (mm from the start of the contact, separated by `;`, overriding the count) and, for cam
  locks, **Dowel beside every cam lock** with its **Dowel distance** (an 8 × 30 mm dowel, generic, towards the middle
  of the contact). The preview shows connectors and holes before you press **OK**.
* **Same on the opposite end**: the same connectors on the other end of the panel, against the panel that touches
  it there (for a shelf between two sides: the right side gets what the left side has).
* **Mirror to the symmetric panel**: the same connectors for the panel at the mirrored position on the same face
  (left side on a bottom -> right side on that bottom). Refused, with the position looked at, when no panel is
  there.

Example: a 560 mm contact with **Edge distance** 50 and **Maximum spacing** 200 gets four connectors (at 50,
203.3, 356.7 and 510 mm). With cam locks at 50, 280 and 510 mm and a dowel distance of 32 mm, the dowels go to 82,
312 and 478 mm.

**Edit ▸ Replace connectors…** replaces one connector type by another in the **Selected items** or the **Whole
project** in one undo step, for example **Confirmat** with **Cam lock** and **Dowel beside every cam lock**. Joints
keep their count, spacing and positions and the drilling is regenerated. Cabinets in the scope switch their
confirmat / dowel construction (top, bottom, partitions, drawer boxes); cabinets have no cam lock construction, so
"confirmat -> cam lock" changes only free-panel joints. If nothing in the scope uses the connector, the dialog says
so.

### Close with edge band

Select panels, cabinet parts or whole cabinets, right-click and choose **Close with edge band ▸ Open visible edges**
or **All open edges**, then the edge band. Every edge without a band gets it in one undo step; banded edges keep
their band. **Visible** skips edges that are hidden: at least half of the edge lies against another part (within
2 mm, so shelf ends at the sides count as hidden), or the edge stands on the floor. Back panels and drawer bottoms
are skipped. Cabinet parts get a part override (see above), free panels their own edge setting. The visibility test
is geometric only: check edges that are hidden by something not modelled (a wall, an appliance).
