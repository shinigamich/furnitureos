<!-- SPDX-License-Identifier: AGPL-3.0-only -->
# 17. Room

The room is the space your furniture stands in: floor, walls, windows, doors, optionally a ceiling and a skirting
board. It is **only for display and planning** (Plan, 3D view and Render). Walls, windows and doors never appear in
the cut list, cutting plans, drawings or quote. The room is saved with the project and every change is one undo step.

## Create or edit the room

**Project ▸ Room…** (or the **Room…** button on the **Plan** tab). The same dialog creates the room if there is none.
The **Remove room** button in it deletes the room. All lengths are in mm.

1. **Width (inner, X)** and **Depth (inner, Y)**: the clear size between the finished walls, not counting wall thickness.
2. **Height**: floor to ceiling. **not set** (0) means the room has no height; walls are then drawn 2500 mm high.
3. **Wall thickness**: walls are drawn outside the inner size, so furniture coordinates do not change. 0 hides the walls.
4. **Corner X** / **Corner Y**: where the inner corner with the smallest X and Y lies in the plan.
5. **Ceiling (needs a room height)**: adds a ceiling slab. **Skirting height**: **none** or a height; the skirting
   runs along the walls and stops at doors.
6. Press **OK**. If something is wrong, the red message under the lists says what, and **OK** stays disabled.

For a quick rectangular room you can also use **Add room** on the **Plan** tab and type **W**, **D**, **H**, **Wall**,
**X**, **Y** in the row of fields next to it.

## L-shaped and other rooms

Under **Polygon outline** enter one corner per line as `x, y` in mm (with a decimal comma:
`3000,5; 2000`), going around the room. Leave it empty for a
rectangle. An L-shaped room has six corners, for example:

```
0, 0
4000, 0
4000, 2000
2500, 2000
2500, 3500
0, 3500
```

* The outline must not cross itself. Width, depth and corner then follow the outline and are greyed out.
* Walls are numbered from 1: wall 1 runs from the first corner to the second, and so on. A rectangular room has
  wall 1 at the front (small Y), 2 on the right, 3 at the back, 4 on the left.
* Set the outline **first**; changing the number of corners changes the numbering, so check the windows afterwards.

## Floor and wall finishes

* **Floor** and **Walls**: click the colour button to choose a colour; **Default** returns to the standard colour.
* **Floor finish** and **Wall finish**: a free name such as "Oak parquet" or "Matt white paint". The name is shown in
  the room and in the Render: words like parquet, brick or tile also choose the matching texture (see chapter 18).

## Windows and doors

In the dialog, under **Windows and doors**: **Add window**, **Add door**, **Edit…**, **Remove** (double-click an
entry to edit it). Each opening has:

* **Wall** (the dialog shows its length), **Offset along the wall** (from the start corner of the wall to the near
  edge of the opening), **Width**, **Height**, **Sill height** (windows only; a door always starts at the floor).
* New openings are 1200 × 1200 mm with sill 900 mm (window) or 900 × 2050 mm (door), in the middle of wall 1.
* An opening must fit inside its wall and must not overlap another opening on it.

On the **Plan** tab it is quicker: press **Add window** or **Add door**, **click a wall**, type the numbers, **OK**.
**Drag** an opening along its wall to move it, double-click it (or **Edit opening…**) to change numbers,
**Remove opening** deletes the selected one. A door is drawn with its leaf and swing into the room.

## Move walls on the Plan

**Drag a wall** on the **Plan** tab to move it at right angles to itself. The two neighbouring walls get longer or
shorter; the other walls and **all the furniture stay where they are**. While you drag, the old position is shown as a
dashed ghost, and a label gives the new room size (width × depth) and how far the wall has moved.

* The wall moves in **10 mm steps** and **snaps** to the side or back of furniture standing in front of it, so it can
  be put flush; the label then says which item. Hold **Alt** to move freely (1 mm, no snapping).
* **Esc** during the drag cancels. One drag is one undo step.
* **Exact length:** click a wall; its length is shown beside it. **Click the number** (or just start typing digits),
  type the length and press **Enter**. The left (or front) end stays and the wall at the right (or back) end moves,
  so a rectangular room keeps its front left corner.
* Windows and doors keep their distance from the corner of their wall that did not move.
* A move is **refused** when a wall would become shorter than 100 mm, a window or door would no longer fit (move or
  remove it first), or walls would cross. Where two walls continue in one straight line, edit the outline in the dialog.
* Furniture that a wall runs into is **not** blocked: it gets a red dashed frame, a note **Overlaps a wall** appears
  in the corner of the plan, and the line under the plan names it.

## Windows and doors on the Plan

Click a window or door to select it. Three numbers appear along its wall: the distance to **each end of the wall**
and its **width**. Click a number, type the exact value and press **Enter**. A new width keeps the distance from the
wall's start corner. A value that does not fit is refused.

## Hiding walls

In the dialog, tick walls in **Hidden walls (checked)**. A hidden wall disappears in the 3D view and is drawn dashed
in the plan, together with its windows and doors. Useful when a wall blocks your view of a cabinet.

## How the room looks

* **Plan**: wall thickness is hatched, windows and doors are marked. Sizes can also be changed in the dialog or in the
  **W**, **D**, **H**, **Wall**, **X**, **Y** fields.
* **3D view**: walls are semi-transparent. **View ▸ Hide walls facing the camera** (on by default) leaves out the
  walls between the camera and the furniture, so you always look into the room. Turn it off to see all walls.
* **Render**: the room is rendered with its colours and finishes; windows get glass, doors stay open.
