# FurnitureOS

Free, open-source furniture CAD/CAM: parametric cabinet and panel design in 3D and in 2D projections, technical
drawings, photorealistic rendering, production documents, sheet cutting optimisation and (experimental) CNC
output — in one offline desktop application, with no account and no paid features. English and Ukrainian
interface.

> **Status: 0.1.0 beta — a test version, not a production tool.** Test builds are published on
> [GitHub Releases](https://github.com/shinigamich/furnitureos/releases): a per-user Windows installer and a
> portable ZIP (not code-signed); a Linux tarball when the release is built with Linux packages. The code is
> covered by about 2,000 automated test cases, built in CI on Linux (GCC with Qt, Clang headless) and Windows
> (MSVC). Nothing has been used in real
> production yet: **hardware data is generic and unverified** and **no CAM output is verified for any machine**.
> Check every dimension and drilling position before cutting. [`KNOWN_LIMITATIONS.md`](KNOWN_LIMITATIONS.md)
> lists the limits; [`PROJECT_STATUS.md`](PROJECT_STATUS.md) records what has been verified.

## Why

Furniture designers today move a project through several unrelated tools (CAD, cutting optimiser, drilling
and CNC software) and re-enter or manually correct dimensions on the way. Changing one cabinet width means
recalculating shelves, fronts, edge banding, hardware positions and drawings by hand. FurnitureOS keeps one
parametric model and derives everything else from it. It must work equally for a workshop with a panel saw
and a drill, and for a factory with CNC machines.

## Features

**Modelling and 3D tools**
* Parametric engine: parameters and expressions, dependency graph, incremental recalculation, constraints, undo.
* Free modelling in 3D: draw panels, horizontal / vertical / frontal panels that fill a cavity, move / copy /
  rotate with snapping, push/pull, mirror, array, align; typed values (expressions such as `600-18`) for every
  tool and in the Properties panel; resize handles; gap distances to neighbouring panels.
* Connecting panels with connectors (confirmat, dowels, cam locks, shelf pins, screws); per-panel machining
  (holes, hole rows, grooves, pockets); shaped parts (corner radii, arched edges, custom outlines, cut-outs;
  DXF and SVG outline import); groups with their own parameters; reusable components (`.foscomp`).
* Editing by hand down to single parts: **Convert to panels** turns a template cabinet into a group of free
  panels (cut list unchanged); selection modes **Items / Parts / Edges** pick a whole item, one panel inside it,
  or one edge or face to push, pull or move with typed values.
* **Projections** workspace: front, top, side, back and bottom views or a three-view layout at one scale; drag
  or type part edges, move, copy, mirror, scale, delete and draw panels as rectangles in 2D.
* Bent panels (one arc with straight lead-in and lead-out, flat blank in the cut list) and profile parts
  (cornices, plinth and frame profiles, rails; section library with DXF import, square or mitred ends).
* Shelves and partitions by count, fixed step, as many as fit, or explicit positions, kept as a rule when the
  cabinet is resized; joint patterns, replacing connectors, closing open edges with edge band.
* 3D view: view cube, standard views, perspective / orthographic, shaded, wireframe, hidden-line, realistic
  materials, X-ray, hide / isolate, section plane, measurement; top-down plan view.
* **Room**: wall lengths and height, straight or L-shaped, windows and doors, floor, ceiling and skirting; shown
  in the plan and in 3D, where walls facing the camera are hidden.
* **Render** workspace: progressive CPU path tracer with wood, stone and other procedural textures, glass,
  metal handles, sun and sky, Day / Evening / Studio lighting, denoising; PNG or JPEG output up to 4K.
* Several projects open at once as tabs in one window; command search (Ctrl+K); dark and light themes.

**Furniture types** — from templates, all parametric: base, wall and tall cabinets; drawer units with drawer
boxes on generic slides and inner drawers; wardrobes with clothes rails and sliding doors; open shelving;
blind-corner and L-shaped corner cabinets; appliance housings (oven niche, dishwasher gap); desks and tables.
Doors, drawer fronts, lift-up flaps, frame-and-panel and glass fronts; kitchen worktops and plinths over
straight runs of cabinets.

**Drawings and Drawing Studio**
* Assembly, part, isometric and exploded views with automatic dimensions, sections and editable annotations;
  SVG, DXF and PDF export; exact-scale printing with a 100 mm calibration mark (not yet checked on physical
  printers by the project).
* **Project overview**: a front elevation of every run of cabinets with chain dimensions (widths, gaps, overall
  length, plinth, carcass, worktop and wall-unit heights), a plan with depths and an isometric view with
  overall sizes.
* Drawing Studio: your own sheets with model views at any scale, 2D drafting with offset, trim, extend, fillet,
  chamfer and explode, dimensions anchored to the model (they follow later changes), ordinate dimensions and
  level marks, layers, title block; ESKD / DSTU frame and title block (GOST 2.301, GOST 2.104 form 1); part
  drawing sheets grouped as in the cut list; PDF, SVG and DXF export.

**Production** — part and cut lists, materials, edge-banding reports and job lists, hardware and bought-in
lists, machining summary, part labels with Code 128 barcodes, packing lists, generic assembly sheets, a
printable job pack (HTML), cost estimates and customer quotes (missing prices are reported, never invented);
CSV / HTML / SVG output. Profile bill and profile bar cutting from stock lengths, profiles priced per metre. Model validation (interference, mating holes, completeness, optional engineering
rule-of-thumb checks).

**Cutting and nesting** — guillotine sheet cutting optimiser (kerf, trim, grain, remnants, workshop offcut
stock), true-shape nesting of shaped parts for routing, linear (1D) cutting and edge-band roll planning,
production batches of several projects (`.fosbatch`). All optimisers are **heuristics** (not optimal); every
layout is checked by an independent validator.

**CAM (experimental, unverified)** — drilling, grooves, rounded pockets and contour routing with true arcs,
tool tables (`.fostools`), an independent simulator that refuses programs that would cut below the stock or
miss a feature, one generic ISO G-code postprocessor. **No machine is verified**; output must be reviewed and
proven by a qualified operator.

**Files and updates** — native project file `.fosp` (versioned, checksummed, atomic save, rotating backups,
autosave with crash recovery, undo/redo); libraries (`.foslib`); declarative data plugins (materials, edge
bands, hardware; no code plugins); merging and comparing projects; OBJ export; the command-line tool `fos`
for scripting every output ([`src/cli/README.md`](src/cli/README.md)); optional in-app updates from GitHub
Releases (opt-in, nothing is installed without confirmation, downloads are checksum-verified; in-place
installation on Windows; still works when GitHub's anonymous API limit is reached).

Not available: import from other furniture CAD products (research only, `docs/research/`), macOS builds.

## Build and test

Prerequisites: C++20 compiler (GCC 13+, Clang 16+ or MSVC 2022), CMake 3.24+, Ninja, nlohmann/json 3.11+,
GoogleTest, and for the desktop application Qt 6.4+ (Widgets, OpenGLWidgets, PrintSupport, Svg,
LinguistTools). Windows CI uses Qt 6.5.

On Ubuntu 24.04:

```bash
sudo apt install g++ cmake ninja-build nlohmann-json3-dev libgtest-dev libgmock-dev qt6-base-dev libqt6opengl6-dev libqt6svg6-dev qt6-tools-dev qt6-l10n-tools libgl1-mesa-dev xvfb
```

Build everything and run the tests (GUI tests need a display; use `xvfb-run -a` on a headless machine):

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
xvfb-run -a ctest --test-dir build --output-on-failure
```

Start the desktop application with `./build/src/app/furnitureos`, or use the command-line tool, e.g.
`./build/src/cli/fos new kitchen.fosp --template base --width 800`.

CMake options: `-DFOS_BUILD_GUI=OFF` (headless build without Qt: libraries and `fos`), `-DFOS_BUILD_TESTS=OFF`,
`-DFOS_WERROR=ON` (warnings as errors, as in CI), `-DFOS_MODULES="core;geometry;domain;cutting"` (a subset of
modules). `cmake --install build --prefix <dir>` installs the application with its documentation (on Windows a
self-contained portable folder; Qt is deployed by `windeployqt`). How releases are built:
[`docs/development/releasing.md`](docs/development/releasing.md).

## Documentation

* User guide: [English](docs/user-guide/en/README.md) · [Українською](docs/user-guide/uk/README.md);
  [installing on Windows](docs/user-guide/installing-windows.md);
  [getting started from source](docs/user-guide/getting-started.md).
* [`CHANGELOG.md`](CHANGELOG.md) — changes per version.
* [`ARCHITECTURE.md`](ARCHITECTURE.md) — modules, dependency rules, units, coordinate systems, conventions.
* [`MODULES.md`](MODULES.md) — module map; module READMEs in `src/<module>/README.md`.
* [`TECHNICAL_DECISIONS.md`](TECHNICAL_DECISIONS.md) and `docs/decisions/` — decision records.
* [`PROJECT_STATUS.md`](PROJECT_STATUS.md), [`ROADMAP.md`](ROADMAP.md), [`KNOWN_LIMITATIONS.md`](KNOWN_LIMITATIONS.md).

## Contributing

See [`CONTRIBUTING.md`](CONTRIBUTING.md) and [`CODE_OF_CONDUCT.md`](CODE_OF_CONDUCT.md). Security reports:
[`SECURITY.md`](SECURITY.md).

## License

FurnitureOS is licensed under the **GNU Affero General Public License v3.0 only** (AGPL-3.0-only) — see
[`LICENSE`](LICENSE). Third-party components: [`THIRD_PARTY_LICENSES.md`](THIRD_PARTY_LICENSES.md).
