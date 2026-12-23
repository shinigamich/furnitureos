<!-- SPDX-License-Identifier: AGPL-3.0-only -->
# `cam` — machine-independent CAM foundation (UNVERIFIED)

> **No machine is verified.** Nothing in this module has been run on, or proven against, any
> real machine or controller. Every profile and every output is labelled unverified. Output
> must be reviewed and proven by a qualified operator on the actual control (dry run above the
> stock, hand on the emergency stop) before any use. FurnitureOS never sends anything to a machine.

Depends on `core`, `geometry`, `domain`, `machining`.

## Architecture

```
domain::Part (operations)            machining::validateOperations / orderOperations
      │
      ▼
planSetup (setup.hpp) ── partition: machinable now / needs other setup / unsupported
      │
      ▼
generateProgram (generate.hpp) ── Program: ordered Motion IR, absolute machine coordinates
      │
      ▼
simulate (simulate.hpp) ── independent checks + heightmap material verification
      │      (expectations come from the domain operations, never from the generator's motions;
      │       the face mapping in setup.cpp is shared — see Safety model)
      ▼
Postprocessor::generate (postprocessor.hpp) ── re-runs simulate(), REFUSES on any error
      │
      ▼
GenericIsoPostprocessor ── text  ──►  parseGenericIso / checkRoundTrip (roundtrip.hpp)
```

| Header | Contents |
|---|---|
| `tool.hpp` | `Tool`, `ToolKind {Drill, EndMill}`, `ToolLibrary` (validation, `selectDrill`, `selectGrooveCutter`) |
| `machine.hpp` | `MachineProfile` (envelope, safe Z, clearance, limits, `verified = false`), `validateProfile` |
| `setup.hpp` | `Setup`, `SetupFrame`, frame mapping, `planSetup`, `HoleTarget`/`GrooveTarget` |
| `toolpath.hpp` | `Motion` (Rapid, Linear, ArcCW, ArcCCW with exact centre, ToolChange, SpindleOn, SpindleOff, Dwell), `Program` |
| `contour.hpp` | `ContourTarget`, `needsContourRouting`, `contourToMachineXY`, `contourTargets` (shaped parts) |
| `pocket.hpp` | `PocketTarget`, `pocketUnsupportedReason`, `pocketTarget` (rectangular face pockets) |
| `generate.hpp` | `CamOptions`, `ContourDirection`, `generateProgram` (drilling, pecking, grooves, pockets, contour routing) |
| `simulate.hpp` | `simulate`, `SimulationReport` (diagnostics, path lengths, time estimate) |
| `postprocessor.hpp` | `Postprocessor` (NVI: `generate` simulates then `emit`s), `PostprocessorRegistry` |
| `generic_iso.hpp` | the single reference postprocessor |
| `part_program.hpp` | `makePartProgram`: the whole chain for one face of one part |
| `demo.hpp` | FICTIONAL demo machine, tools and stock origin |
| `roundtrip.hpp` | parser for the emitted subset and IR comparison |

## Frames

Machine frame: right-handed, X/Y on the table, Z up, mm; origin = work zero set on the control
(Z = 0 normally the spoilboard top). `Setup::stockOrigin` = machine position of the clamped
stock's min corner (the fixture offset). The part's length always runs along machine +X.

| Face up | part (x, y, z) → machine | face point (u, v) → machine XY | surface Z |
|---|---|---|---|
| A | o + (x, y, z) | (o.x + u, o.y + v) | o.z + T |
| B | o + (x, W − y, T − z) | (o.x + u, o.y + W − v) | o.z + T |

Face B up means the panel is turned over about its **length axis** (180° about local X, a proper
rotation). The face-B mapping is computed with `machining::flippedFaceCoordinates(…, FlipAxis::Length)`;
tests check it against an independently written rotation and against the physical spot
(the left side's front pin stays 37 mm from the front edge L1, which is now at max Y).

## Supported / unsupported

Supported (3-axis, single vertical spindle, tool along −Z):
* Holes on the upward face with a drill of exactly the hole diameter; blind holes to depth,
  through holes to stock bottom − breakthrough allowance (≤ profile spoilboard limit); optional pecking
  (retract to the clearance plane, *feed* back down), optional dwell.
* Straight grooves on the upward face with a centre-cutting end mill ≤ groove width: step-down by
  `maxDepthOfCut`, several lateral passes when the groove is wider than the tool, tool-centre offsets
  computed in the IR (no G41/G42). Open ends (axis-parallel groove ending on the panel edge) are run out
  past the edge; closed ends are rounded with the tool radius (warning `cam.groove.rounded_end`).

* Contour routing of shaped parts (ADR-0008; `needsContourRouting(part)` = `!domain::isRectangularOutline`),
  see below.

* Bent panels (ADR-0009, `domain::isBent`): the program machines the FLAT BLANK in its flat coordinates
  (`Part::length` is the developed length); Warning `cam.part.bent_manual` states that bending is a manual step
  after machining and not part of the program. Profile parts (ADR-0010) are bars and are not handled by this module.

Unsupported — always reported explicitly in `SetupPlan::unsupported`, never silently skipped:
* Every operation on an edge face (L1, L2, W1, W2): needs a horizontal spindle or aggregate.
* Through pockets, non-rectangular pockets, sharp-cornered pockets (`Pocket::cornerRadius` 0) while
  `pocketCornerRadius` is 0,
  open-sided pockets on a blank with allowance (see Pockets below).
* Rebates `op.rebate.glass` (frame stiles/rails) are Grooves on the EDGE faces L1/L2 in the domain, so
  they stay unsupported (edge face). Stub-tenon cheeks `op.tenon.*` are face A/B Grooves open at both
  ends and are already milled by the groove strategy (several lateral passes).
* Holes larger than any drill (no helical interpolation of holes), canned cycles, tabs/bridges, ramped
  entries, clamps/fixtures, tool-length offsets, multiple parts per program.

## Pockets (`pocket.hpp`, `src/pocket*.cpp`)

* **Shape.** Blind, axis-parallel rectangular `domain::Pocket` on the upward face (e.g. the sliding-door
  grip `rule.sliding_grip`, face B).
* **Corner radius — precedence.** (1) The operation's own `domain::Pocket::cornerRadius` when > 0 (the
  sliding-door grip carries a generic 6 mm, so any end mill <= 12 mm fits); the options are ignored for
  that pocket and no `cam.pocket.rounded_corner` warning is issued. (2) For a SHARP pocket
  (`cornerRadius` 0) the caller's fallback `CamOptions::pocketCornerRadius` (and the same value in
  `SimulationOptions::pocketCornerRadius`) is used, with the warning. Neither set = the pocket is
  unsupported, and the reason names both. `effectivePocketCornerRadius()` implements this rule.
* **Open sides.** A side on the part boundary (blank allowance 0) is open: the tool-centre region runs
  r + (path corner radius) past it; only corners between two closed sides are inner corners.
* **Tool.** `pocketToolNumber` or the largest flat end mill with diameter <= 2 x corner radius (and <= the
  narrowest closed width), flute >= depth, centre-cutting or with room to ramp; the refusal names the
  needed diameter.
* **Strategy (chosen: contour-parallel, inside out).** Per level (step-down `maxDepthOfCut`): entry at the
  centre, the centre segment, then rounded-rectangle loops (exact G2/G3 corners) at insets spaced <=
  `pocketStepoverFraction` (default 0.4) x d out to `pocketFinishAllowance` (default 0.2 mm). Then a
  finishing loop exactly on the wall offset per level. Climb = counter-clockwise loops.
* **Entry.** Centre-cutting: plunge at the plunge rate. Otherwise: feed down to the previous (cleared)
  level and a linear zigzag ramp at `pocketRampAngle` (default 3 deg) along the centre segment; refused
  when that segment is shorter than d. No helical entry.
* **Simulation.** Expected: the rectangle with inner corners rounded to the accepted radius cut to the
  floor (`cam.sim.pocket_not_cut`); removal allowed inside the sharp rectangle (open sides extended),
  otherwise `cam.sim.gouge`; below the floor `cam.sim.too_deep`. New check
  `cam.sim.plunge_not_centre_cutting`: a vertical feed of a non-centre-cutting tool below the material
  surface at the cell nearest its centre (one-cell heuristic). Nothing here is proven on a machine.

## Tool tables in files (`.fostools`)

`cam::ToolLibrary` is built in code; to keep tool tables in files use `fos::formats_cam`
(`fos/formats/tool_table.hpp`, schema in `src/formats/README.md` section 4.1). It lives beside the
`formats` module (cam may not depend on formats in the module order). Only the two tool kinds CAM models
are accepted: `drill` (ToolKind::Drill) and `flat_end_mill` (ToolKind::EndMill); ball-nose, compression,
V-bits etc. are refused, not approximated. `toToolLibrary()` converts a validated table and requires
spindle rpm, feed and plunge rate on every tool (optional in the file). Overall length and notes are kept
in the file only. Nothing checks a table against real tools or a machine.

## Rectangular parts and edge banding

`Setup::stockState` says what is clamped for a rectangular part:

* `FinishedPanel` (default): the finished panel, length x width, edge bands on.
* `SawBlank`: the panel from the saw, before pre-milling and edge banding: size `domain::cutSize()`, minimum corner
  at `stockOrigin`. The part origin sits at `stockOrigin - (inset(W1), inset(L1), 0)`, with face B up at
  `stockOrigin - (inset(W1), inset(L2), 0)` (L2 is then at minimum Y); inset = `domain::edgeBlankInset()` (band
  thickness - pre-milling allowance, ADR-0004), negative when the blank overhangs the finished edge. Every operation
  so lands at its place measured from the FINISHED edges once the panel is banded. `Setup::model` provides the bands;
  a banded edge without the model, or with a band the model does not have, is refused.

  Example: 600 x 400 panel, 2 mm band all round: blank 596 x 396, a hole at (50, 50) is drilled at stock origin
  + (48, 48).

  - Open groove ends and open pocket sides run out past the blank edge, also when the blank overhangs.
  - An operation that reaches into the strip the band will fill without opening on that edge (a hole 1 mm from the
    edge under a 2 mm band) is Unsupported: make it after banding.
  - An operation that opens on a banded edge is made, with the warning `cam.blank.band_closes_opening`: the band
    applied later closes the opening.
  - The simulator and the program header use the same blank.

Shaped (routed) parts ignore the stock state; they are always routed from their raw blank, see below.

## One part, one face, one program

`makePartProgram()` (`part_program.hpp`) runs set-up, toolpaths, simulation and the generic postprocessor and returns
text only when the simulation has no error. `fos cam` and the desktop dialog "CNC programs" both use it, with the
fictional machine and tools of `demo.hpp`. `PartProgramRequest::routeContours = false` leaves the outline of a shaped
part to its second program, so that the part is still a rectangular blank when it is turned over.

## Contour routing

* **Source.** No new domain operation type: the targets come straight from the domain
  (`contourTargets`): every cut-out of `PartShape` (as given; cut-outs are never banded) and the
  **raw** outline `domain::cutContour(part, model)` — the panel is routed before edge banding. Synthetic
  ids `contour.cutout.<k>` and `contour.outline` (a part operation with such an id is refused).
  Edge bands come from `CamOptions::model` / `SimulationOptions::model` (required when any outline
  segment is banded). Routing runs after holes and grooves: cut-outs first, then the outline.
* **Blank.** `Setup::blankAllowance` (shaped parts only) makes the clamped stock the part bounding box
  grown by that much per side; `stockOrigin` is the blank's min corner, the part origin is
  `stockOrigin + (a, a, 0)`. With 0 the stock is the bounding box and straight raw edges on it cut air.
  A pre-milling allowance larger than its band thickness puts the raw outline outside the finished part;
  a blank allowance too small for it is refused.
* **Compensation in the IR.** Tool-centre path = `geometry::offsetContour(raw, +r)` (outline, tool
  outside) / `offsetContour(cut-out, −r)` (inside). Arcs stay concentric arcs, emitted as exact
  `ArcCW/ArcCCW` (R50 outline corner, 8 mm cutter → R54; R50 cut-out corner → R46). Sharp corners whose
  waste side is a wedge stay rounded with the tool radius (`cam.contour.rounded_corner`).
* **Tool.** `CamOptions::contourToolNumber`, or the largest centre-cutting end mill whose flute covers
  T + breakthrough and for which every offset exists.
* **Direction.** Spindle CW (M3). `Climb` (default): part on the right of the tool — outline clockwise,
  cut-outs counter-clockwise (seen from +Z). `Conventional`: reversed.
* **Depth.** Step-downs of `maxDepthOfCut` to stock bottom − `breakthroughAllowance` (≤ spoilboard limit).
* **Lead-in/out.** Tangential quarter-circle **arcs** (radius `contourLeadRadius`, default tool radius) on
  the waste side at the midpoint of the longest straight path segment; plunge at plunge rate at the
  lead-in start (in the waste), loop, lead-out, retract — per level. No tabs.
* **Simulation.** Arcs are rasterised exactly (covered angular window per cell). Expected: on each
  contour's waste side, every cell within r of the contour and reachable (within r of the ideal offset
  path) is cut through to the stock bottom (`cam.sim.contour_not_cut`); waste may be cut down to the
  spoilboard limit; anything removed inside the finished part area beyond `contourTolerance` (0.001 mm)
  and outside holes/grooves is `cam.sim.gouge`. `cam.sim.arc_invalid` for inconsistent radii/full circles.
  The raw outline comes from the domain; the offset used for the reach test is computed by the
  simulator, not taken from the program. The face-B mapping of contours (`contourToMachineXY`) is shared
  with the generator and tested separately from first principles.

## Safety model

1. `generateProgram` refuses bought-in parts (`domain::isBoughtIn`: glass panes, Unsupported),
   parts with machining validation errors, invalid profiles/options,
   missing tools, tools above machine rpm/feed limits, safe Z below the clearance plane, a stock origin
   below Z = 0 (`makeSetupFrame`: Z = 0 is the spoilboard top), and any generated position outside the
   machine envelope (e.g. a groove lead-out past an open end with the stock clamped near the envelope
   origin) — with a message naming the operation, the position and the envelope.
2. `simulate` checks: safe Z against this stock's clearance plane (top + clearance; `validateProfile` cannot,
   it does not know the stock), envelope, unknown start position, rapids below the clearance plane
   over the stock (pure upward retracts allowed; a move from an UNKNOWN X/Y counts as sweeping the whole
   table, so it must be at or above the clearance plane), spoilboard penetration, cutting with no tool / spindle off,
   feed and rpm limits, flute length vs. depth, tool changes with spindle on or below safe Z, and a sparse
   heightmap (default 0.5 mm cells over the whole stock, the last row/column clipped to the stock edge;
   flat-bottomed cylinder tool; tools thinner than 2 cells are refused with `cam.sim.tool_below_resolution`
   because their cuts could miss every cell centre) verifying that every hole/groove is cut to its
   floor and that nothing is removed outside an operation volume (`cam.sim.gouge`) or below its floor
   (`cam.sim.too_deep`). It is coarse: features smaller than a cell are only warned about (`cam.sim.unresolved`),
   drill tips and tool deflection are ignored. Time is an estimate (no acceleration).
   **Not independent on face mapping:** the simulator derives its expected hole/groove volumes with the
   same setup mapping as the generator (`holeTarget`, `grooveTarget`, `faceToMachineXY` in `setup.cpp`).
   A wrong face-B flip would move generator and expectations together and pass the simulation. The mapping
   is therefore tested separately against first principles: `CamHardening.FaceBHoleMachineXYFromFirstPrinciples`
   recomputes the machine XY of every face-B hole of the left side from the domain face definition
   (B = z 0 plane, u = x, v = y) and a rotation of π about the length axis, without calling `setup.cpp`.
3. `Postprocessor::generate` always re-simulates and refuses when any error is reported. `PostOutput::verifiedForMachine`
   is `verified() && profile.verified`, i.e. always false here, and `reviewWarnings` lists dialect assumptions.
4. The output starts with a comment block stating the dialect is unverified and describing origin, face up,
   stock and tools; `checkRoundTrip` proves the text encodes exactly the simulated IR.

## Reference postprocessor

`generic-iso` — "Generic ISO G-code (RS-274 style), UNVERIFIED": `G21 G90 G17 G94`, `Tn M6`, `Sn M3`, `M5`,
`G0`/`G1` with explicit X Y Z (3 decimals) and F (1 decimal), `G2`/`G3` X Y Z I J F (I/J = centre
**incremental from the arc start**, computed from the rounded centre and start so the printed centre is
exact to 0.001 mm; review warnings about G90.1 controls and arc end-point tolerance), `G4 P<seconds>`
(warned: some controls read ms), `M30`. No canned cycles, R-format arcs, cutter compensation, work-offset
or tool-length words. `parseGenericIso`/`checkRoundTrip` read G2/G3 back and compare end points and centres.

## Adding a postprocessor

1. Derive from `Postprocessor`, implement `id()`, `name()` (say UNVERIFIED) and `emit()`; never override
   `verified()` to true unless the dialect has been proven on that control with documented evidence.
2. Emit only what the IR contains; missing data is an error, never a default. Start with an unverified header.
3. Add a parser for the emitted subset (or extend `roundtrip.hpp`) and golden/round-trip tests.
4. Register it in `builtinPostprocessors()` (no global registry).
