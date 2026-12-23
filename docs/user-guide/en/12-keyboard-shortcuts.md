<!-- SPDX-License-Identifier: AGPL-3.0-only -->
# 12. Keyboard shortcuts

**Help ▸ Keyboard shortcuts** (F1) shows the exact list for your system. Some shortcuts are the operating system's
standard keys and therefore differ between Windows and Linux.

## Main window

| Command | Windows | Linux |
|---|---|---|
| File ▸ New (opens a new project tab) | Ctrl+N | Ctrl+N |
| File ▸ Open… (opens in a new project tab) | Ctrl+O | Ctrl+O |
| File ▸ Save | Ctrl+S | Ctrl+S |
| File ▸ Save As… | none | Ctrl+Shift+S |
| File ▸ Print drawing… | Ctrl+P | Ctrl+P |
| File ▸ Quit | none (close the window, Alt+F4) | Ctrl+Q |
| Edit ▸ Undo | Ctrl+Z | Ctrl+Z |
| Edit ▸ Redo | Ctrl+Y | Ctrl+Shift+Z |
| Edit ▸ Delete item | Del | Del |
| Edit ▸ Duplicate item | Ctrl+D | Ctrl+D |
| Edit ▸ Preferences… | none | depends on the desktop |
| Help ▸ Keyboard shortcuts | F1 | F1 |
| Search commands (command search) | Ctrl+K | Ctrl+K |
| Close project tab | Ctrl+W | Ctrl+W |
| Next project tab | Ctrl+Tab | Ctrl+Tab |
| Previous project tab | Ctrl+Shift+Tab | Ctrl+Shift+Tab |

Project tabs can also be closed with a middle click and reordered by dragging ([chapter 1](01-first-steps.md#project-tabs)).

## Editing items and parts

| Key | Command |
|---|---|
| Ctrl+C / Ctrl+X / Ctrl+V | Copy / cut / paste items |
| Ctrl+A | Select all |
| F2 | Rename the selected item |
| Ctrl+G / Ctrl+Shift+G | Group / ungroup the selected items |
| Tab (Select tool) | Next selection mode: Items, Parts, Edges ([chapter 16](16-editing-parts.md)) |
| Ctrl+click | Add an item or part to the selection, or remove it |

## 3D view (View menu)

| Key | Command |
|---|---|
| Home | Zoom extents |
| F | Zoom to selection |
| Shift+P | Perspective |
| O | Orthographic |
| 1 / 2 / 3 / 4 / 5 | Shaded / shaded with edges / wireframe / realistic / hidden line |
| Alt+X | X-ray |
| H / Shift+H / Alt+H | Hide selected / isolate selected / show all (view only, the project is unchanged) |
| T | Measure (on / off) |
| S | Section plane (on / off) |
| Esc | Cancel the current tool or drag; measure: clear points, second Esc leaves measure mode |
| Shift (while dragging a resize handle) | 10 mm steps instead of 1 mm |

## 3D tools

| Key | Tool |
|---|---|
| Q | Select (drag on empty space for a selection box) |
| M or G | Move (Ctrl = copy; X/Y/Z locks an axis) |
| R | Rotate |
| P | Draw panel |
| B | Panel between two faces |
| U | Push/pull a panel face |
| Ctrl+Shift+H / V / F | Horizontal / vertical / frontal panel in the free space (Space changes the base point) |
| Tab / Shift+Tab | Next / previous field in the value box |
| Enter | Apply the typed value |
| Shift+G | Move/rotate dialog |
| Shift+R | Rotate 90° |

## Projections workspace

These keys work while the Projections workspace has the keyboard focus ([chapter 15](15-projections.md),
[chapter 16](16-editing-parts.md)).

| Key | Command |
|---|---|
| Ctrl+1 / 2 / 3 / 4 / 5 / 6 | Single view: front / top / left / right / back / bottom |
| Ctrl+0 | Three views (front, top, right) |
| S | Select tool |
| R | Draw panel (type `600x400` and press Enter for an exact size) |
| M | Mirror (Shift: about a horizontal line, Ctrl: move instead of copy) |
| K | Scale the selected free panels |
| E | Stretch (crossing box, then base and target point) |
| I | Fill an opening with shelves, partitions or a frontal panel |
| V / C | Move / copy the selection from a base point to a target point |
| A / Shift+A | Array / array between two points |
| Shift+R / Ctrl+Shift+R | Rotate the selection 90° counter-clockwise / clockwise |
| W / Shift+W | Round corner / chamfer |
| N / Shift+N | Notch / opening rectangle |
| D / Shift+D | Hole / hole row |
| J / Shift+J | Groove / pocket |
| L | Measure between two points |
| H / Shift+H / Alt+H | Hide selected / isolate selected / show all (shared with the 3D view) |
| F3 | Object snap on / off |
| Digits, `@` | Type a point (`x,y`, `@dx,dy`, `@dist<angle`) while a tool waits for one |
| Arrow keys | Move the selection (or the selected edge, hole, groove, pocket or opening) by 1 mm; **Shift** = 10 mm |
| Ctrl+drag | Copy the item, or the selected hole, hole row, groove, pocket or opening |
| Home | Fit the view to the window |
| Del | Delete the selected hole, groove, pocket or opening, otherwise the selection |
| Esc | Cancel the current step, then the selected edge, then back to Select, then the selected hole or opening, then clear the selection |

## Drawing Studio sheet

These keys work while the sheet of the Drawing Studio has the keyboard focus.

| Key | Tool |
|---|---|
| O | Offset |
| T | Trim |
| E | Extend |
| F | Fillet |
| Shift+F | Chamfer |
| X | Explode the selected polylines and rectangles |
| Tab / Shift+Tab | Next / previous field in the value box (chamfer distances) |
| Enter | Apply the typed value; ends an ordinate or level mark series |
| Esc | Clear the typed value, then the half-done step, then back to Select |

## Mouse

| Action | 3D view | Plan |
|---|---|---|
| Left drag | Orbit (or drag a resize handle) | Move the item |
| Middle drag / Shift + left drag | Pan | Middle or right drag: pan |
| Wheel | Zoom to the cursor | Zoom |
| Click | Select a part (Ctrl / Shift + click adds) | Select an item |

On the **Plan**, the arrow keys move the selected item by 1 mm (**Shift** = 10 mm); each move is one undo step.

## Other

* **Enter** confirms a parameter, a section size and other text fields in the inspector.
* The **Ctrl+W** of the main window closes the current project tab; in the library window the same key closes that window.
* Library window: **Library ▸ Close** uses the system's close-window key (Ctrl+W, or Ctrl+F4 on Windows).
