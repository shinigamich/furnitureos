<!-- SPDX-License-Identifier: AGPL-3.0-only -->
# 15. Projections

The **Projections** tab is a 2D editor like the orthographic views of bCAD. Every part is drawn as its rectangle in
the view; you resize, move, copy, mirror and draw panels directly in the view, and the 3D model and all other tabs
follow. Lengths are in mm. Every edit is one step of **Edit ▸ Undo**.

## The views

The tab opens with one large view. The tool bar has:

* a view button: **Front**, **Back**, **Left**, **Right**, **Top**, **Bottom** (Ctrl+1 … Ctrl+6);
* **Three views** (Ctrl+0): top view above the front view and the right side view beside it, third-angle layout, all at
  one scale with the axes lined up. Choosing a single view switches the three-view layout off.
* **Hidden edges**: parts behind other parts as dashed lines.
* **Snap**: snapping to the edges of other parts and a 10 mm grid (hold Alt while dragging to switch it off for
  that drag).
* **Material colours**: fill parts with the colour of their material instead of the colour of their role.
* **Fit** (Home): fit the model into the views.

The wheel zooms about the cursor; the middle or right button drag pans. The hint line under the views lists the keys.
Hardware (hinges, connectors) is not drawn.

## Selecting

* Click a part to select it (Ctrl adds more). The selection is shared with the 3D view and the project browser.
* Click an edge of the part to select that edge. The edges of the selected part win over parts lying in front of it.
* Right-click a part: the same context menu as in the 3D view.
* Esc cancels the current drag or entry, then clears the selected edge.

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
| Free panel | Its length and width edges; the board-face edge changes the thickness by switching to a library material of that thickness | Thickness when the library has no material of that thickness: the move is refused and the available thicknesses are listed |
| Cabinet or desk | The outline edges: width, height, depth; the top edge of the plinth sets the plinth height | Every other edge of a cabinet part (shelves, sides, back): it comes from the cabinet construction. Change the cabinet's parameters or interior, or use **Edit ▸ Convert to panels** first |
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
| **Delete** | Del | Deletes the selected items. |

Limits: **Scale** refuses cabinets (resize them by their outline), profiles and shaped panels. A mirrored copy of a
cabinet, shaped or rotated panel is placed mirrored but its content is not reflected; the status bar says so.
Without a selection Mirror and Scale only ask you to select parts first.
