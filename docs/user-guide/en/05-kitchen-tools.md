<!-- SPDX-License-Identifier: AGPL-3.0-only -->
# 5. Kitchen tools

Plinths, and each side of a worktop, are added over a **straight run** of cabinets that share the same rotation, do not overlap and
stand level (within 1 mm). They become ordinary free panels, so they appear in the cut list, cutting plans,
drawings and quote.

> Worktops and plinths do not change by themselves when you edit cabinets: use **Edit ▸ Update worktops and
> plinths…** (below).

## Worktop

**Edit ▸ Add worktop…**

1. Under **Cabinets of the run** tick the cabinets (the first ticked one is the reference).
2. Set **Front overhang** (default 20 mm), **Left overhang**, **Right overhang**, **Gap to the wall**.
3. Choose **Material** (if none is chosen, a generic 38 mm worktop board, stock 4100 × 650, cost 0, is added to the library) and
   **Edge band**; tick the **Banded edges** (front edge, back edge, left end, right end).
4. **Cut-outs (sink, hob)** ▸ **Add cut-out**: kind (sink or hob), **Centre x** (from the left face of the leftmost cabinet),
   **Length**, **Depth**, **Corner radius**, **Front setback** (or **Centred**).
5. Check the **Preview** and **Longest piece** against your **Stock length**, then **OK**.

* A run longer than the stock is split into equal pieces with plain **butt joints** (no mitres, no connector-bolt
  pockets).
* Minimum distances are rules of thumb: 50 mm from a cut-out to the front/back edge, 100 mm to a free end,
  150 mm to a joint, 100 mm between cut-outs. A violation is refused with the distances. Always check the sink and
  hob installation sheets.

## Plinth (toe-kick)

**Edit ▸ Add plinth…** (cabinets must stand on feet; appliance gaps are allowed).

1. Tick the **Cabinets of the run**.
2. **Setback** behind the foremost carcass front (default 50 mm, rule of thumb).
3. **Height**: **From the cabinets** or a value (not higher than the cabinets' plinth height).
4. **Material** (default: the carcass material of the first cabinet).
5. **End returns**: **Left** and/or **Right**.
6. Check **Preview** and **Longest piece**, then **OK**.

The plinth is interrupted at dishwasher end panels. Long pieces are split with butt joints; plinth clips and
connectors are not modelled. Integrated dishwashers often need a lower or notched plinth: check the appliance.

## L-shaped worktop

Tick the cabinets of both walls in **Add worktop…**: those turned 90° form the second run (left or right corner).
Choose which top **Runs through to the wall**; the other ends at its front edge. Each run has its own front and end
overhang, and each cut-out its **Run** (**Centre x** counts from that run's left cabinet). The corner is a plain
**butt joint**: no mitre and no connector bolts. Cut-outs stay at least 150 mm from it.

## Changing and updating

* **Edit worktop…** (select a worktop piece): the dialog opens with the settings it was made with; move or add a
  sink or hob and **OK** replaces the pieces in one undo step.
* **Edit ▸ Update worktops and plinths…** after changing cabinets: it shows old and new lengths, then rebuilds with
  the same settings in one undo step. A sink or hob stays over its cabinet; one placed over the joint of two cabinets
  keeps its distance from the left end of the run.
* **Cabinets added beside the run:** tick **Also cover the cabinets beside it** in the same window. Offered are cabinets
  that touch the run in the same direction (for a worktop also at the same height); Diagnostics notes them too.
* A piece you changed by hand is named and left alone unless you agree to overwrite it. A turned cabinet
  is named and that top stays unchanged.
* **Cabinet deleted or replaced:** the window names it and shows the new length; tick **Rebuild over the cabinets that
  are left** to agree. A new cabinet in the same place takes over that part of the top and its sink or hob; without one
  the cut-out is left out, and the window says so.
* Worktops and plinths made by an earlier version have no stored settings and
  cannot be updated: delete and add them once.

## The Plan (room layout)

The **Plan** tab shows all items from above.

* **Drag** an item to move it. It snaps to other items' edges and to room walls; otherwise moves in 1 mm steps.
  Gaps to the right neighbour and to the walls are shown.
* **Rotate 90°** turns the selected item counter-clockwise about its centre.
* **Add room**: inner width (**W**), depth (**D**), optional height (**H**), position (**X**, **Y**) and **Wall**
  thickness (drawing only). **Remove room** deletes it. The room is saved with the project.
* **Fit**, **Zoom in/out** (or mouse wheel), middle/right drag to pan. **Export SVG…** saves the plan (1 unit = 1 mm).

Each move or rotation is one undo step. Footprints exclude handles and feet.
