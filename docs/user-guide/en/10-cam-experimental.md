<!-- SPDX-License-Identifier: AGPL-3.0-only -->
# 10. CNC programs (experimental)

> ## Safety warning: read before any use
>
> * **No machine is verified.** No CNC program from FurnitureOS has been run on, or proven against, any real
>   machine or controller.
> * The only machine profile is the **fictional "FurnitureOS demo profile — not a real machine"**; the default tool
>   library is fictional too. Every output is marked `verifiedForMachine: false`.
> * Hardware drilling positions are **generic** and not taken from manufacturer data.
> * A wrong program can destroy the machine, the tool or the workpiece and can **injure people**.
>
> **Never run generated code unchecked.** A qualified CNC operator must review every line, check work zero, tool
> lengths, tool change, spindle direction and clamps, and prove the program on the actual control: dry run above
> the stock, reduced feed, hand on the emergency stop. FurnitureOS never sends anything to a machine.

## In the application

**File > CNC programs…** (also on the toolbar of the Production tab) lists every part with drilling, grooves or pockets
on face A or B and every shaped part. Identical parts are one row with a quantity; faces A and B are separate programs.

1. **Rectangular parts**: choose what lies on the table. *Finished panel, after banding* or *Saw blank, before
   banding*. For the saw blank the program is shifted by the band thickness (less the pre-milling allowance), so the
   holes are right once the edges are banded. Its file name ends in `_blank`: never run it on a banded panel.
2. **Shaped parts, blank allowance**: how much larger than the part the rectangular blank is on every side.
3. **Tools**: the fictional demo tools or your own `.fostools` table.
4. Read the table: what is done, what is **not possible** and why (edge holes need a horizontal spindle), and the
   result of the simulation. Select a row for the full text.
5. Tick **I will have the program checked by a qualified operator** and press **Save to folder…**. Each program is one
   file named after the part, its size and the face. A program with a simulation error gets no file.

A shaped part machined on both faces has two programs: run face A first; face B routes the outline.

## On the command line

`fos cam` writes a 3-axis program (generic ISO G-code) for the operations on **one face of one part**:

```text
fos cam kitchen.fosp cab1/side.left --face B --out side-left-B.nc
```

* The part id is shown in the inspector (**Id**) when you select a part.
* The program is simulated independently first; on any simulation error **no program is written**.
* The report lists what is machinable in this setup, what needs the other face up, and what is **UNSUPPORTED**
  (edge holes need a horizontal spindle or aggregate; some pockets). Nothing is dropped silently.
* A "Review before use" list is printed with every program (work offset, tool length compensation, M6 behaviour,
  spindle direction and spin-up, clamps).
* Shaped parts are routed along their outline; sharp inside corners keep the tool radius; no tabs, ramps or
  part-in-part ordering.

Options: `--peck DEPTH`, `--blank-allowance MM`, `--stock finished|blank`, `--tools FILE.fostools` (your own tool table; the machine profile
stays the fictional demo profile). Tool tables: `fos tools export-default -o tools.fostools` (fictional starting
point), `fos tools validate`, `fos tools list`.

## Not supported

Real machine profiles, proprietary formats (Homag, Biesse, SCM and others), sending to a machine, edge drilling.
