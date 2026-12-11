# Project Status

_Last updated: 2026-12-04._ This file is the authoritative statement of what exists. It is updated only
with facts verified by building and running tests.

## Overall

Early development, **no release**. The engineering core (phases 1–8 of [`ROADMAP.md`](ROADMAP.md)) exists as
tested libraries; a command-line tool and a first desktop application sit on top. Nothing has been used in
real production, no hardware data is verified against a manufacturer, and no CNC machine is supported.

Current phase: **3–4 (furniture CAD and Drawing Studio in the desktop UI)** plus phase 11-style hardening of
the libraries. Code size: ~61,000 lines of C++ in 20 modules (`src/`), plus `tests/` scenarios.

## Build and test status

Verified on 2026-11-13 (after the second review), Ubuntu 24.04, Qt 6.4.2, from clean build directories:

| Configuration | Result |
|---|---|
| Default (all 20 modules incl. Qt app), GCC 13.3, Release, `-DFOS_WERROR=ON`, tests under `xvfb-run` | builds; **852/852 tests pass** (1 skipped: read-only-folder save test cannot run as root) |
| Headless (`-DFOS_BUILD_GUI=OFF`), GCC 13.3, `-DFOS_WERROR=ON` | builds; 761/761 pass |
| Headless, Clang 18, Debug, `-DFOS_WERROR=ON` | builds; 761/761 pass |
| CLI end to end (`fos new` → `set width 900` → `report` → `validate` → `cut` → `drawing` → `cam`) | run by hand; results checked against hand-computed sizes |

GitHub Actions builds and tests every push on Linux (GCC with Qt, Clang headless) and Windows (MSVC, with a portable ZIP).
Not verified: macOS, physical printers, any real CNC machine or controller.

## Tests per module (GoogleTest cases)

core 10 · geometry 77 · parametric 56 · domain 8 · machining 33 · hardware 31 · furniture 52 · validation 43 ·
production 41 · cutting 50 + 7 (model adapter) · nesting 23 · drawings 51 · printing 30 · cam 40 · formats 99 ·
plugins 35 · project 33 · viewport 16 + 2 (OpenGL) · app 27 + GUI smoke · cli 26 · end-to-end scenarios A–E 16.

## Task registry

| ID | Module / task | Status | Verification | Review |
|---|---|---|---|---|
| T-001 | Build system, core, geometry base, domain model | Done | tests above | — |
| T-002 | ADRs, licence inventory, research surveys | Done | several facts marked unverified in the documents | — |
| T-003 | Parametric engine | Done | 56 tests; fuzz test: 4,719 random edits vs full rebuild, 0 mismatches | Independent review: no defects |
| T-004 | Geometry kernel | Done | 77 tests | — |
| T-005 | Machining model | Done | 33 tests | Review: face frames verified |
| T-006 | Hardware catalogue + placement rules | Done (generic, unverified data) | 31 tests | — |
| T-007 | Production documents | Done | 41 tests | Review: grouping and areas verified |
| T-008 | Cutting optimiser (heuristic) + model adapter | Done | 57 tests; independent layout validator | Review: kerf/validator verified; layering fixed |
| T-009 | Formats: container, codecs, atomic save, libraries | Done | 99 tests | Review: byte-identical round trip verified |
| T-010 | Drawings | Done | 51 tests | Review finding fixed (stale overrides, model-anchored dimensions) |
| T-011 | Parametric furniture definitions | Done | 52 tests | 8 review findings fixed (see below) |
| T-012 | Model validation | Done | 43 tests; all 6 templates validate with 0 errors | — |
| T-013 | Nesting (heuristic) | Done | 23 tests; independent validator | — |
| T-014 | CAM foundation (unverified generic G-code) | Done | 40 tests; simulator catches corrupted programs | — |
| T-015 | Plugins (declarative data only) | Done | 35 tests | — |
| T-016 | Project document, `.fosp`, undo/redo | Done | 33 tests | — |
| T-017 | CLI + end-to-end scenarios A–E | Done | 26 + 16 tests | — |
| T-018 | PDF export and exact-scale printing | Done (experimental) | 30 tests; raster and PDF MediaBox measured | Not verified on a physical printer |
| T-019 | 3D viewport | Done (experimental) | 18 tests incl. OpenGL render test | — |
| T-020 | Desktop application | Done (experimental) | 27 tests + GUI smoke test; screenshots reviewed (en, uk) | — |
| T-021 | Website (separate repo) | Done (v1, statuses updated 2026-11-13) | lint, type check, 14 tests, build | Ukrainian text needs native review |
| T-022 | Website backend (separate repo) | Done (v1) | 167 tests | Docker image never built |
| T-023 | Independent review of calculation-critical modules | Done | findings below | — |
| T-024 | Desktop UI: interior/fronts/hardware/part-override/drawing-annotation/cutting editors | Done | 43 app-core tests + 5 GUI tests; en/uk screenshots reviewed | — |
| T-025 | Windows build and portable distribution | Done (2026-11-17) | MSVC + Qt 6.5 on GitHub Actions: 1017/1017 tests incl. GUI; windeployqt folder verified self-contained (24 binaries); packaged fos.exe smoke test; portable ZIP + SHA-256 uploaded as CI artifact (run 44157461371). MinGW cross build: 758/764 under Wine (6 = Wine limits). Fixed on the way: desktop crash on OpenGL < 3.3, MSVC manifest/preprocessor issues, POSIX-only test code, plugin junction safety | — |
| T-026 | Review of project, CAM, validation, nesting, plugins, CLI, printing | Done | all findings fixed with regression tests | — |

### Phase 12 — Geometry kernel II: curves and contoured parts (ROADMAP.md)

| ID | Task | Status | Depends on |
|---|---|---|---|
| T-027 | Contour geometry: exact line/arc contours (bulge), intersection, offset, tessellation (`fos/geometry/contour.hpp`) | Done | 32 tests, hand-derived values |
| T-028 | Domain: `PartShape`, generalised cut rule (`cutContour`, ADR-0008) | Done | 5 tests; all rectangular cut sizes unchanged |
| T-029 | Persistence: shapes in `formats` codec and `.fosp` (lossless); OBJ export of real outlines | Done | strict schema validation; rectangular JSON/OBJ byte-identical to golden hashes |
| T-030 | Furniture: parametric contours (corner radii, arched edges, custom outlines, cut-outs) for cabinet parts and panels; project commands and codec | Done | 25 tests; machining outside the outline is an error |
| T-031 | Consumers: drawings (true arcs, R/Ø dimensions, cut-outs; SVG/DXF), viewport (extrusion with holes, picking), validation (exact outline interference, shape checks), production (outline areas, banding along arcs, routing length) | Done | rectangular drawings/meshes/reports unchanged (golden tests) |
| T-032 | Manufacturing route: shaped parts to nesting (raw outline), guillotine for rectangles; CAM contour routing with exact arcs (G2/G3), lead arcs, simulator check | Done | corrupted arc radius caught; G-code round trip with arcs |
| T-033 | Desktop UI: Shape editor (corner radii, arc edges, custom outlines, cut-outs) with undo and inline errors; shaped-part info; routed-parts list in Cutting; en/uk | Done | 7 app-core tests + GUI test through the widgets; screenshots reviewed |
| T-034 | Integration: project cutting plans = guillotine for rectangles + nesting for shaped parts (persisted nesting settings); `fos cut` nesting SVGs; `fos cam` routes shaped parts | Done | scenario F end to end; 7 new tests |

### Further features (2026-11-18)

| ID | Task | Status | Verification |
|---|---|---|---|
| T-035 | Drawer boxes behind drawer fronts (sides, box front/back, grooved or nailed bottom) with generic ball-bearing / undermount slides and slide holes on cabinet and drawer; desktop front editor and drawer materials | Done | 7 engine + 4 app tests |
| T-036 | DXF outline import (LINE, ARC, CIRCLE, LWPOLYLINE, POLYLINE; units; loop chaining) into shaped panels; `fos import-dxf`; File ▸ Import DXF outline… | Done | 12 engine tests + app core test |
| T-037 | Linear (1D) cutting: `fos::linear` optimiser + independent validator + SVG; edge-band roll planning from the model; `fos linear`, `fos edgeband-rolls` | Done (heuristic) | 14 focused tests |
| T-038 | DXF export of shaped panels and drawings | Done | focused tests |
| T-039 | Drawer box joints (dowel/confirmat) and per-drawer boxes in the desktop app | Done | engine + app tests |
| T-040 | Measure and section tools in the 3D view | Done | viewport tests |
| T-041 | Reusable component library (`.foscomp`), in-use checks for all library references | Done | project tests |
| T-042 | Inset and half-overlay hinges, lift-up flaps (generic lift) | Done | hardware/furniture tests |
| T-043 | Realistic display mode and resize drag handles in the 3D view | Done | viewport tests |
| T-044 | Sliding-door wardrobes: generic two-lane track system, interior set back behind tracks, codec, desktop front choice | Done (generic system, dimensions unverified) | 9 engine + 1 codec + 1 app test |
| T-045 | Production batches (`.fosbatch`): merged projects with quantities, explicit material substitution, batch cut list / plans / labels / summary; `fos batch` | Done | 8 tests |
| T-046 | Desktop component browser (insert with conflict policy, save as component) | Done | 3 app core tests |
| T-047 | Cost estimation and quotes (`fos quote`, `fos batch quote`); unpriced items flagged, never invented | Done | 11 tests |
| T-048 | Desktop production batch window (entries, substitutions, batch cutting settings, summary, exports) | Done | 5 app core tests |
| T-049 | Desktop quote workspace and pricing settings; quote sheet usage shared with the CLI | Done | 2 app core + 1 project test |
| T-050 | Desktop library editor (materials, edge bands, hardware prices; .foslib import/export) | Done | 6 app core tests |
| T-051 | Corner cabinets: blind corner and L-shaped corner (engine, codec, templates, desktop Corner group) | Done (bi-fold hinges not modelled) | 6 furniture + 1 project + 4 app tests |
| T-052 | Kitchen worktops over straight cabinet runs: overhangs, butt-joint splits, sink/hob cut-outs; `fos worktop`; desktop dialog | Done (straight runs only) | 6 project + 2 cli + 2 app tests |
| T-053 | Packing lists (weight from material density, never guessed) and generic assembly sheets; `fos packing`, `fos assembly` | Done | 12+ production/cli tests |
| T-054 | Appliance housings: open oven niche with vents, dishwasher gap with decor front; oven-tall/dishwasher templates; desktop editing | Done (generic sizes) | 12 furniture + 1 project + 2 app tests |
| T-055 | Kitchen plinths over cabinet runs on feet (`fos plinth`), shared run analysis with worktops; cabinet codec split | Done (straight runs only) | 5 project + 2 cli tests |
| T-056 | Desktop plan view: top-down footprints, gaps, snapping drag/rotate, SVG export | Done (room saved in the project) | 10 app core tests |
| T-057 | Wall-cabinet mounting: generic concealed hangers + wall rail; desktop Hardware tab choices (hanger, rail, sliding system) | Done (generic, dimensions unverified) | hardware/furniture/project + 2 app tests |
| T-058 | Linear hardware lengths priced per metre; optional project room settings (`commands::setRoom`) | Done | production + project tests |
| T-059 | Frame-and-panel (five-piece) door/flap/drawer fronts with stub-tenon or dowel joints; desktop style and frame fields | Done (generic defaults) | 7 furniture + 1 project + 2 app tests |
| T-060 | Wardrobe clothes rails with generic supports (section option) | Done (generic, dimensions unverified) | hardware/furniture/project tests |
| T-061 | Code 128 barcodes on part labels; `--barcode` on `fos labels` / `fos batch labels` | Done | production + cli tests |
| T-062 | Merge furniture items between projects (`fos merge`, `commands::mergeItems`) | Done | 5 project + 1 cli tests |
| T-063 | CAM tool library files (`.fostools`), `fos tools`, `fos cam --tools` | Done (no machine claims) | 7 formats + 3 cli tests |
| T-064 | Desktop autosave to a recovery store, startup recovery dialog, recent files skip missing | Done | app core tests |
| T-065 | Engineering rule checks (shelf sag, hinge count, drawer depth, tipping); `fos validate --engineering`, off by default | Done (heuristics, labelled) | 8 validation tests |
| T-066 | Glass-panel frame fronts (rebates, optional glazing beads), MaterialKind Glass | Done (generic limits) | 4 furniture + 1 project tests |
| T-067 | Desktop: clothes rails in the interior editor, barcode options for label export | Done | app core tests |
| T-068 | Compare projects (`fos diff`, optional model-level diff) | Done | 8 project + cli tests |
| T-069 | Edge-banding job list per band (`fos edgeband-jobs`) | Done (generic banding order) | production + 3 cli tests |
| T-070 | Glass panes as bought-in items: excluded from cutting, nesting, banding and CAM; bought-in list; quoted by area | Done | production/project/cam/cli tests |
| T-071 | CAM pocket clearing (contour-parallel, finishing wall, ramp/plunge entry, simulator checks) | Done (rectangular face pockets) | 9 cam tests |
| T-072 | Desktop: edge-banding jobs and bought-in tabs, Compare with…, engineering checks toggle | Done | 5 app core tests |
| T-073 | Isometric and exploded isometric assembly views with part balloons (`fos drawing --view iso|exploded`) | Done (painter's hidden-line removal) | 11 drawings + 1 cli tests |
| T-074 | Inner drawers behind doors with hinge packers | Done (generic clearances) | 9 furniture + 1 project tests |
| T-075 | Job pack: single printable HTML for the workshop (`fos jobpack`) | Done | 9 production + 4 cli tests |
| T-076 | Pocket corner radius in the model; sliding-door grips machined end to end | Done | domain/formats/furniture/cam tests |
| T-077 | Desks and tables (panel ends or generic legs, modesty panel, cable slot, drawer pedestal); desk/table templates | Done (generic legs) | 11 furniture/project tests |
| T-078 | Nesting: NFP candidate placement, rotation sets, multiple orderings/scores, optional part-in-part | Done (heuristic) | 32 nesting tests, benchmarks not worse |
| T-079 | Workshop offcut stock (`.fosremnants`, `fos remnants`), usable offcuts from guillotine plans | Done | cutting/project/cli tests |
| T-080 | SVG outline import for shaped panels (`fos import-svg`), hardened parser | Done (no Béziers) | 13 formats + 2 project + 3 cli tests |
| T-081 | Desktop: inner drawers editor, isometric/exploded drawing views, Export job pack | Done | app core tests |
| T-082 | Release pipeline: version 0.1.0, per-user Windows installer (Inno Setup), release workflow with checksums and update.json | Done (not yet run on a tag) | workflow lint |
| T-083 | In-app updates: opt-in check, verified download, safe apply with rollback | Done (apply untested on Windows) | 23 app core tests |
| T-084 | Free modelling: multi-selection, add panel, move/rotate, mirror, array, align, distribute, copy/paste | Done | 17 app core + GUI tests |
| T-085 | Language change relaunches the app; first-run Welcome dialog with sample projects | Done | relaunch + samples tests |
| T-086 | User guide in English and Ukrainian | Done | link check |
| T-087 | QA walkthrough GUI test over every workspace and dialog; fixes found by it | Done | 1539 tests pass |
| T-088 | Instant start, light/dark/custom themes | Done | 8 theme tests |
| T-089 | 3D navigation: view cube, animated standard views, adaptive grid, hidden-line, X-ray, hide/isolate; viewport tool API | Done | 65 viewport + 6 GL tests |
| T-090 | 3D modelling tools: box select, move/copy with snapping, rotate, draw panel, panel between, push/pull | Done | 17 app core tests |
| T-091 | Connecting free panels with connectors (confirmat, dowels, cam locks, shelf pins, screws) | Done (axis-aligned panels) | 10 project tests |
| T-092 | Groups with parameters bound to member dimensions; group components | Done | 13 project + 3 app tests |
| T-093 | Panel properties and user machining (holes, hole rows, grooves, pockets) | Done | 11 project + 4 app tests |
| T-094 | Drawing Studio: user sheets, placed views, drafting tools, live dimensions, layers, export | Done | drawings + 4 app tests |
| T-095 | Interface redesign: icon set, per-workspace toolbars, value box, placement fields, typed handles, gap dimensions, H/V/F panel tools, compact Properties | Done | 1658 tests pass |
| T-096 | Drawing Studio modify tools (offset, trim, extend, fillet, chamfer, explode), ordinate dimensions, level marks | Done | 21 drawings + 1 app core + 4 GUI tests |
| T-097 | ESKD/DSTU frame and title block form 1, one view per run, part drawing sheets with blank size | Done | 10 drawings + 6 app core + 2 GUI tests |
| T-098 | Bent panels (ADR-0009): one arc with straights, through 3D, drawings, production, cutting, CAM, validation, app | Done (single arc, free panels) | 64 tests across 15 modules |
| T-099 | Profile parts (ADR-0010): section library, mitred ends, 3D, drawings, bill, quotes, linear cutting, app, CLI | Done (straight runs, free items) | about 60 tests across 11 modules |
| T-100 | Shelves/partitions by step, max count or positions; joint pattern editing, copy to opposite end, mirror, replace connectors; close with edge band | Done | 29 tests |
| T-101 | Render crash on edit during rendering, window-close crash, overview isometric layout fixes | Done | 1999 tests pass |

## Independent review 2026-11-12 (calculation-critical modules)

Verified correct by probes: single cut-size formula everywhere; machining face frames; parametric incremental
recalculation; cutting validator independence; byte-identical model round trip; a 1203.5 mm / 16 mm /
OverSides / grooved-back / 3-partition cabinet checked by hand.

Confirmed defects — all **fixed** with regression tests:
intermediate hinges not moved off adjustable shelves at default clearance · coincident confirmat
through-holes in shared partitions (now blind dowels) · pinned derived parameters surviving construction
changes silently (now a warning plus a generator interpenetration check) · drawer fronts with the opposite
face-A convention · back grooves notching banded ends · shelf-pin depth reduced on outer sides · drawing
text overrides going stale silently · missing edge bands not reported by the cutting adapter · duplicated
grain rule · cutting optimiser layering · five empty furniture test files.

## Independent review 2026-11-13 (newer modules)

Verified correct by probes: undo/redo over 300 random mixed commands restores the exact model; save is
byte-identical; malformed/truncated/newer files refused cleanly; 2,775 fuzzed CAM programs never go below the
stock bottom and output is always refused when simulation fails; validation detected all 1,207 injected 1 mm
overlaps across 72 template configurations; plugin path-escape attempts all refused; printing never scales
silently.

Confirmed defects — all **fixed** with regression tests (documented limits on file contents and model size,
O(1) generator lookups, capped backups, bounded regular-file reads, simulator safe-Z/clearance, coverage and
envelope checks, CLI exit 1 on incomplete output, single bounded plugin read, pin/joint collision rule):
* HIGH: a crafted `.fosp` (e.g. 10,000 shelves) hangs loading/generation — no size limits; quadratic generator lookup.
* HIGH: the CAM simulator trusted the machine's safe Z, so a hand-built program with a rapid into the stock passed
  and was post-processed (generated programs were not affected).
* A hostile backup count makes every save hang; `readFile` accepts devices/FIFOs and has no size cap.
* `fos cut` / `fos report` exit 0 with silently incomplete output when an item fails to generate.
* Simulator coverage gaps (sub-cell tools, last partial cell strip, negative stock z); plugin read TOCTOU;
  a dowel/shelf-pin hole collision in the wardrobe template at low heights.

## Known bugs and technical debt

* Documents may be saved while the generator reports errors (deliberate, to allow intermediate states);
  front ends must show the diagnostics (the app and `fos set` do).
* Interference depth is reported as minimum separation distance in validation but as overlap extent in the
  furniture self-check — both correct, worded differently.
* Part names from the generator are English only; the app cannot translate them yet.
* `formats::importLibrary` has no size limit of its own (plugins check size before reading).
* `core::Error` has no stable machine code field; `core::Diagnostic` carries a single entity id.
* Geometry: contours are lines and arcs only (no splines); some checks still have brute-force complexity.

## Open items

1. **Open CASCADE + AGPL-3.0-only** compatibility needs legal review before any OCCT backend ships.
2. **LICENSE text** was taken from the SPDX licence list; compare it with the canonical gnu.org text.
3. **Verified hardware and machine data**: no manufacturer's fittings and no CNC controller are verified yet.
   This needs data sheets and, for CAM, the actual machine or its simulator.

## Next priorities

1. Remove the remaining quadratic costs (pairwise hole validation, hardware placement scans) so model limits can be raised.
2. Feedback from workshop testing of the 0.1.0 betas; fix what blocks daily use.
3. Verified data: one real hinge/connector system and one controller (e.g. LinuxCNC simulation) end to end.
4. macOS build.
