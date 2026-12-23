<!-- SPDX-License-Identifier: AGPL-3.0-only -->
# 15. Projections

The **Projections** tab is a 2D editor like the orthographic views of bCAD. Every part is drawn as its rectangle in
the view; you resize, move, copy, mirror and draw panels directly in the view, and the 3D model and all other tabs
follow. Lengths are in mm. Every edit is one step of **Edit ▸ Undo**.

## The views

The tab opens with one large view. Related tools share a button of the tool bar: the button starts the last tool used,
its arrow opens the list (**Draw**, **Move and copy**, **Change**, **Shape**, **Machining**). While a tool with options
is active, its values stand beside the tools. The tool bar also has:

* a view button: **Front**, **Back**, **Left**, **Right**, **Top**, **Bottom** (Ctrl+1 … Ctrl+6);
* **Three views** (Ctrl+0): top view above the front view and the right side view beside it, third-angle layout, all at
  one scale with the axes lined up. Choosing a single view switches the three-view layout off.
* **Show machining**: holes, grooves and pockets (see [below](#machining)).
* **Hide**: hide or isolate parts (see [below](#hiding-parts)).
* **Display ▸ Hidden edges**: parts behind other parts as dashed lines.
* **Display ▸ Material colours**: fill parts with the colour of their material instead of the colour of their role.
* **Snap**: snapping to the edges of other parts and a 10 mm grid (hold Alt while dragging to switch it off for
  that drag).
* **Fit** (Home): fit the model into the views.

The wheel zooms about the cursor; the middle or right button drag pans. The bold line under the views says what the
active tool waits for; the line below it lists the main keys.
Hardware (hinges, connectors) is not drawn.

## Selecting

* Click a part to select it (Ctrl adds more). The selection is shared with the 3D view and the project browser.
* Drag on empty space to select with a box, as in bCAD:
  * **left to right** – a *window* (solid blue): only what lies completely inside the box;
  * **right to left** – a *crossing* box (dashed green): everything the box touches.

  Shift adds to the selection, Ctrl toggles. Inside one cabinet the box picks the parts it hits; otherwise it
  picks whole items.
* Click an edge of the part to select that edge. The edges of the selected part win over parts lying in front of it.
* Right-click a part: the same context menu as in the 3D view.
* Click a hole, groove, pocket or opening to select it (it wins over the part it lies in).
* Esc cancels the current drag or entry, then clears the selected edge, then goes back to **Select**, then clears the
  selected hole or opening, then the selection.

## Resizing by an edge

1. Select the part (tool **Select**, key S).
2. Drag one of its edges. The opposite edge stays where it is. A live dimension shows the size.
3. Or click the dimension (or double-click the edge, or just start typing a number with an edge selected) and type
   the new **Size**; Tab switches to **Grow by**. Enter applies, Esc cancels.

Arrow keys with an edge selected move that edge by 1 mm (Shift: 10 mm); without an edge they nudge the selected
parts.

> What can be resized depends on the item:

| Item | Edges you can change | Edges that refuse |
|------|----------------------|-------------------|
| Free panel | All four edges. Length and width edges change the size; a board-face edge changes the thickness: the panel switches to a library material of that thickness, or, when the library has none, to a copy of its material with the new thickness (named e.g. "Particleboard 16 mm (generic)", price left empty for you to fill in) | — |
| Cabinet or desk | The outline edges change width, height and depth; the top edge of the plinth sets the plinth height. Every other edge of a part (shelf, side, top, back) can be moved too: the cabinet is first converted to free panels with exactly the same parts (**Edit ▸ Convert to panels**), then the part changes. You are asked once per session; one **Undo** brings the cabinet and its parameters back | — |
| Any part placed at a non-right angle | None (read-only; the view shows its enclosing box) | All |

A refused edit changes nothing; the reason is shown in the status bar, for example "Resize refused: …".

## Moving and copying

Drag a part to move it; snapping and the grid help, and a value box lets you type the shift (**→** and **↑**).
Ctrl while starting the drag makes a copy instead. Moving always acts on the whole item: dragging a shelf of a
cabinet moves the cabinet, because a cabinet part has no position of its own. Move in one view only changes the two
coordinates of that view; the depth stays.

## Tools

| Tool | Key | How it works |
|------|-----|--------------|
| **Select** | S | Select, resize, move (above). |
| **Draw panel** | R | Drag a rectangle (or click, type `600x400` and Enter). A thin rectangle (shorter side up to twice the thickness) becomes a panel seen edge-on, 500 mm deep; otherwise the panel lies parallel to the view. It uses the material chosen in the 3D tools. Drawn inside a cabinet outline, it spans the cabinet's depth (shelf, partition, back). |
| **Mirror** | M | Select parts first, then click a point: mirrored copies about a vertical line through it (Shift: horizontal line). Ctrl mirrors without keeping the originals. |
| **Scale** | K | Select free panels, click the base point, type the new **W** and / or **H**, Enter. |
| **Stretch** | E | Drag a crossing box over the edges to move (or click its two corners), then click the base point and the target point (or type `@dx,dy`). Parts the box crosses get longer or shorter, parts completely inside it move. One undo step. |
| **Fill opening** | I | Point into a gap between panels: the opening, its width × height and the planned panels show. Click to add shelves, partitions or a frontal panel (back, front) sized to the opening. Options in the tool bar (below). |
| **Move by points** | V | Select items, click the base point, click the target point (or type `@dx,dy`). Gaps to the neighbours show while you move. |
| **Copy by points** | C | Like Move, but copies; it keeps copying from the same base point until Esc. Each copy is one undo step. |
| **Array…** | A | Number of copies, Tab, step to the right, Tab, step up; Enter. |
| **Array between points** | Shift+A | Click the base point and where the last copy goes, type the number of copies: they are spaced evenly. |
| **Rotate 90°** | Shift+R / Ctrl+Shift+R | Rotates the selection 90° counter-clockwise / clockwise as seen in the view, about its centre. |
| **Align / Distribute** | tool bar menu | Align left, right, top, bottom or centre to the **first selected** item; distribute three or more items evenly (the outer ones stay). |
| **Round corner**, **Chamfer**, **Notch**, **Opening rectangle**, **Opening circle** | W, Shift+W, N, Shift+N, – | Change the shape of a panel, see [Shaping panels](#shaping-panels). |
| **Hole**, **Hole row**, **Groove**, **Pocket** | D, Shift+D, J, Shift+J | Drill and mill, see [Machining](#machining). |
| **Measure** | L | Click two points: distance, ΔX, ΔY and angle show until the next click or Esc. Nothing in the project changes. |
| **Delete** | Del | Deletes the selected hole, groove, pocket or opening; without one, the selected items. |

Limits: **Scale** refuses cabinets (resize them by their outline), profiles and shaped panels. A mirrored copy of a
cabinet, shaped or rotated panel is placed mirrored but its content is not reflected; the status bar says so.
Without a selection Mirror and Scale only ask you to select parts first. Rotate refuses a cabinet that is already
turned about a horizontal axis, and only quarter turns are possible here (use **Edit ▸ Move / rotate…**, Shift+G, for other angles).

## Shaping panels

These tools work on a panel seen face-on. Each use is one undo step.

* **Round corner** (W): the corner under the cursor is highlighted; click it, type the radius, Enter. The last radius is
  remembered, so Enter alone repeats it.
* **Chamfer** (Shift+W): click the corner, type the size along the horizontal side, Tab, along the vertical side.
  One value alone is used for both.
* **Notch** (N): drag a rectangle over a side or corner of the panel, or click its two corners, or click one corner, move
  towards the panel and type the size (`100x50` Enter). The part of the panel inside the rectangle is cut out.
* **Opening rectangle** (Shift+N): the same, completely inside the panel (sink, hob, cable outlet). **radius** in the
  tool bar rounds its corners. The distances to the panel edges show while you drag.
* **Opening circle** (in the **Shape** list): click the centre and type the diameter, or click a point of the circle.
* **Shape ▸ Reset shape**: back to a plain rectangle.

To delete an opening, click inside it with **Select** and press Del. A selected opening is
moved, copied, mirrored and changed like [machining](#machining): drag it, click a distance to an edge, or double-click
to type its width, height and corner radius, or its diameter (the centre stays). It must stay inside the panel and
apart from other openings.
What does not fit is refused with the reason in the status bar, for example a radius larger than the corner allows.

## Machining

With **Show machining** on, holes are circles with a centre mark, grooves and pockets are outlines. Solid lines are on the
side you look at, dashed lines on the far side; machining seen from the side is a thin dashed rectangle as deep as the
machining. Details of a few pixels are left out until you zoom in.

| Tool | Key | Options in the tool bar | How it works |
|------|-----|-------------------------|--------------|
| **Hole** | D | **Ø**, **depth**, **through**, **centred** | Click the place on the face or edge you look at. |
| **Hole row** | Shift+D | the same, **×** (number of holes), **pitch** (32 mm at first) | Click the first hole, then the direction; the row runs parallel to a panel edge. |
| **Groove** | J | **width**, **depth**, **full length** | Click where the centre line starts and ends; it runs parallel to a panel edge. With **full length** it crosses the whole panel. |
| **Pocket** | Shift+J | **radius**, **depth**, **through** | Drag a rectangle on the face, or click a corner and type the size. |

**centred** (on at first) puts a hole drilled into a board edge in the middle of the thickness, wherever you click across
it. The distances to the panel edges show before you click. The options are remembered until you close the program.

To change machining, take **Select** (Esc after placing keeps the new hole selected) and click it:

* the distances from its centre to the panel edges show; click one, type the exact value, Enter;
* drag it to move it (only a selected hole moves; otherwise the drag moves the panel). Arrow keys move it by 1 mm,
  Shift: 10 mm. A hole in the middle of a board edge stays in the middle while **centred** is on;
* double-click it to type its diameter, depth (0 = through), pitch and count, or width, or corner radius;
* Del deletes it. A hole row is moved, copied, changed and deleted as a whole;
* Ctrl+drag places a copy;
* **Mirror ↔** / **Mirror ↕** (in the tool bar while something is selected, and in the **Machining** list) add a mirrored
  copy about the middle of the panel: the second row of shelf-pin holes, the second hinge cup. A hole on the middle line is
  refused.

**Copy machining to…** (in the **Machining** list) copies all holes, grooves and pockets of the selected panel to the panel
you click; the result shows before the click. **mirrored** (on at first) is for a pair, such as the two sides of a cabinet:
what is drilled into the inner face of one goes into the inner face of the other, at the same height and depth. Switched
off, the machining goes to the face turned the same way, at the same distances from the lower left corner of the view and
from the side nearest to you. What the target already has is left out. If one operation does not fit, nothing is copied and
the message names it. Openings, and the holes of joints between free panels, are not copied.

**Parts of a cabinet** can be shaped and drilled too. The cabinet is first converted to free panels, as when resizing a
part: you are asked once per session, and one **Undo** takes back both the change and the conversion.

Not possible here: glass, bent panels and panels at a non-right angle; the reason is shown.

## Hiding parts

**H** hides the selected parts, **Shift+H** shows only them, **Alt+H** shows everything again; the same commands are in the
**Hide** button. Hidden parts are hidden in the 3D view too, and the other way round. Here they are not drawn, clicked,
snapped to or box-selected, and they leave the selection when you hide them in this tab. A label in the upper right corner says how
many parts are hidden. The project itself does not change: hidden parts stay in the cut list and all documents.

## Filling an opening

The **Fill opening** tool (I) adds panels into the free space between parts, the way you fill a carcass in bCAD.
An opening is bounded by panels seen edge-on in the current view (in Front: sides, top, bottom, shelves,
partitions). While the tool is active the tool bar shows:

| Option | Meaning |
|--------|---------|
| list | **Shelves** (horizontal), **Partitions** (vertical) or **Frontal** (a panel parallel to the view: back, front) |
| **×** | Number of panels; *n* panels split the opening into *n* + 1 equal gaps |
| **front** / **back** | Setback from the front / back of the opening (for example 20 mm for a shelf behind a door) |
| **sides** | Clearance that shortens both ends of each panel |

The panels take the material chosen in the 3D tools; if none is chosen, the material of the panels around the
opening. Panels added inside a cabinet join its group. The options are remembered until you close the program.

## Object snaps and typed points

Every tool that asks for a point (Draw panel, Stretch, Move, Copy, Array, Mirror, Scale, the shape and machining tools,
Measure) snaps to the parts:

| Marker | Snap |
|--------|------|
| square | Corner, also of a shaped panel |
| ✕ | Intersection of two edges |
| triangle | Midpoint of an edge |
| circle | Centre of a part, hole, pocket or opening |
| ⊥ | Perpendicular from the last point |
| hourglass | Nearest point on an edge |
| dotted line | Tracking: horizontal / vertical from the last point |

**F3** switches object snap on and off; the arrow beside the **Object snap** button chooses which snaps are used
(by default corner, midpoint, centre and intersection).

Instead of clicking you can type the point: when a tool waits for a point, start typing and a field opens at the
bottom of the view.

| Input | Meaning |
|-------|---------|
| `600,400` | Absolute point *x*, *y* in the view, mm |
| `@100,0` | Relative to the last point |
| `@500<90` | Distance and angle (degrees, counter-clockwise from the right) from the last point |
| `350` | Distance along the direction of the cursor |

Expressions such as `@600/2,0` work. With `;` as the separator the comma is a decimal comma: `12,5;0`.
Enter applies, Esc cancels; a mistake shows in red in the hint line and changes nothing.
