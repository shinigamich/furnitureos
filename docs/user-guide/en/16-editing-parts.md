<!-- SPDX-License-Identifier: AGPL-3.0-only -->
# 16. Editing parts by hand

A template cabinet ([chapter 3](03-editing-cabinets.md)) is driven by parameters: you cannot pull one side out by 50 mm
or delete just the back. When you build a piece by hand, first turn the cabinet into **free panels**. Then every
part is an ordinary panel you can select, move, resize, copy and delete on its own, as in bCAD or BAZIS.

## Convert to panels

**Convert to panels** replaces a cabinet with a **group of free panels**, one panel per part, in one undo step.

**What stays identical** (the program checks every panel against the original part and refuses the conversion if
they would differ):

* Part sizes, positions, material, grain, role and name, so the cut list does not change.
* Edge bands, including those on shaped outlines, and shaped parts with round or rectangular cut-outs.
* All machining (holes, grooves, pockets) and all hardware. Machining becomes the panel's own operations; each
  fitting goes to the first panel it belongs to.
* Joints between parts, and the group's place inside a larger group.

**What is dropped**

* The **template parameters** (width, interior sections, fronts, construction): the panels no longer follow them.
  **Edit ▸ Undo** brings the cabinet back with everything.
* **Group bindings** that drove this cabinet. They are removed, and the status bar names them.

When it is done, the status bar reports e.g. "Converted to 10 free panel(s) (24 machining operation(s) kept,
18 fitting(s) kept)".

**Limits.** Only template cabinets are converted (free panels already are). A part with more than four different edge
bands on its outline, or a cut-out that is neither a circle nor a rounded rectangle, makes the conversion refuse
with the reason; so does a cabinet that cannot be generated. Nothing changes then. There is no "convert back": use Undo.

### Where the command is

* Right-click a cabinet (or one of its parts) in the 3D view or the browser: **Convert to panels**.
* **Edit ▸ Convert to panels**. It is enabled when exactly one cabinet, or one of its parts, is selected.
* **Properties** panel of a cabinet part: the **Edit this part freely** box with the **Convert to panels** button.
* Automatic offer: when you try to edit one part of a template cabinet (see below) the program asks "This part
  belongs to a template cabinet — convert to panels to edit it freely?". **Yes** converts and goes on; **No** leaves
  the cabinet as it is. The offer appears when you press **Delete** on a part (Parts or Edges mode), click a part in
  Edges mode, or start Move, Rotate or Push/pull with a part selected.

## Selection modes: Items, Parts, Edges

The **Model** toolbar has three buttons; the same choice is in **3D tools ▸ Select mode**.

| Mode | A click selects | Use it for |
|---|---|---|
| **Items** | a whole item; a part of a group selects the **whole group** | moving or copying a finished cabinet |
| **Parts** (default) | the single panel or cabinet part under the cursor, also inside a group | moving, rotating, copying, deleting one part |
| **Edges** | a face or narrow edge of a part | pushing, pulling and moving by a typed value |

* **Tab** switches to the next mode (Items → Parts → Edges → Items) while the Select tool or Edges mode is active.
* **Ctrl+click** adds a part or item to the selection or removes it.
* **Box select**: drag on empty space. Left to right selects what lies **completely inside** the box, right to left
  everything the box **touches**. **Ctrl** adds to the current selection. In Items mode the box takes whole groups.
* The status bar shows the current mode for a moment; **Esc** cancels a half-done edit.

## Pushing, pulling and moving a face (Edges mode)

Point at a part: the face or edge under the cursor is highlighted and the status bar gives its sizes. Orange means
the part still belongs to a template cabinet; a click offers the conversion. On a free panel:

* **Narrow edge face** (the end or edge of a board): **push/pull**. The panel gets longer or shorter by the
  distance (the dragged face moves, the opposite one stays).
* **Board face** (the wide side): **move** the whole panel along the face normal, size unchanged. **Shift** at the
  click moves the panel even when you point at an edge.

1. Click the face (or press and drag it).
2. Type the distance in mm and press **Enter**. For a push/pull a negative number pushes in, and **Tab** switches to
   the field for the **new size** in mm. Or just drag and click at the new position (it snaps to other parts;
   **Alt** suspends snapping).
3. The status bar confirms, e.g. "Moved +50 mm along the face normal". **Esc** cancels.

Each edit is one undo step. Other panels do not follow: after moving a part, look at its neighbours, connectors and
holes. Push/pull of a face that cannot be resized, or a zero distance, is refused with a message.

## Moving, rotating, mirroring and copying single parts

Select the part in **Parts** mode (so the group is not taken whole), then:

* **Move** (**M** or **G**): drag with snapping, or type distances; **X / Y / Z** lock an axis. **Ctrl** makes a
  copy instead.
* **Rotate** (**R**): 90° steps or a typed angle. **Shift+R** turns 90° counter-clockwise about the vertical axis.
* **Edit ▸ Move / rotate…** (**Shift+G**): exact offsets and angles in a dialog.
* **Mirror**: right-click ▸ **Mirror copy** ▸ across X (left ↔ right), Y (front ↔ back) or Z (top ↔ bottom). The
  copy is a new panel.
* **Duplicate item** (**Ctrl+D**) and **Edit ▸ Array…** make more copies.
* **Shift+H** isolates the selected part (so you can reach it), **Alt+H** shows everything again.

A moved, rotated or copied part stays a member of its group; the other parts are untouched.

## Properties of a free panel

Select one panel: **Properties** shows its **name**, **placement**, the length, width and position parameters
(type a number or an expression, **Enter**), then **Material and edges** (role, material, grain, edge bands),
**Machining** (holes, grooves, pockets), **Shape** (contour, cut-outs), **Bend** and the **Joints** box with its
connectors. Unlike a cabinet part, everything here is editable directly.

## Worked example: a base cabinet by hand

1. **File ▸ New from template ▸ Base cabinet…**. Choose the Left view (**View ▸ View presets ▸ Left**).
2. Press **Tab** to enter **Edges** mode and click the outer face of the left side. Answer **Yes** to the offer: the
   cabinet becomes a group of free panels; the cut list is unchanged.
3. Click the outer face of the left side again, type `50`, **Enter**. The side moves 50 mm outward at its full size.
4. Select a shelf, press **Shift+H** to isolate it, click its top face in an isometric view, type `32`, **Enter**: the
   shelf is 32 mm higher. **Alt+H** shows everything.
5. Press **Tab** twice to get to **Parts** mode, look from behind (**View ▸ View presets ▸ Back**), click the back
   panel and press **Delete**. Only the back goes; the rest of the group stays.
6. Switch to **Items** mode (**Tab**) and click any panel: the whole group is selected. **Edit ▸ Undo** takes the
   steps back one by one, the first conversion last.

The cut list now lists the other panels with their old sizes, with the side and shelf in their new positions.
