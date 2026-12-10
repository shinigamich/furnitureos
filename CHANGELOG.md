# Changelog

All notable changes to FurnitureOS are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/); versions follow
[semantic versioning](https://semver.org/). Pre-releases carry a suffix such as `-beta.1`.
The release workflow publishes the section whose heading matches the tag as the release notes
(see `docs/development/releasing.md`).

## [Unreleased]

## [0.1.0-beta.6] - 2026-12-10

### Photorealistic rendering
- New **Render** tab: a progressive path tracer shows the furniture with real materials, wood and stone textures, soft sun shadows, glass and metal handles. Day, Evening (with LED strips under wall cabinets) and Studio light presets, exposure, noise cleanup, HD/Full HD/4K, Save as PNG or JPEG.
- Per-material finish, texture, colour and roughness for the render, saved in the project.

### Room
- Set the room: wall lengths and height, straight or L-shaped, windows and doors, floor, ceiling and skirting colours. Shown in the plan and in 3D, where walls facing the camera hide themselves; the render uses the same room.

### Editing every part by hand
- **Convert to panels** turns a cabinet into a group of free panels in one undoable step; the cut list, edge bands, hardware and machining stay identical.
- Selection modes **Items | Parts | Edges** (Tab cycles): pick a single panel inside a cabinet or group, or an edge/face to push, pull or move it with typed values.
- Move, rotate, mirror and copy single parts without breaking the group; full properties for any free panel.

### Project drawings with dimensions
- **Project overview** in Drawings and Drawing Studio: front elevation of every run with chain dimensions (widths, gaps, overall length, plinth/carcass/worktop and wall-unit heights), plan with depths, and an isometric view with overall sizes. Exports to SVG, PDF and DXF.

### Icon and shortcut
- New app and document icons; the installer creates a desktop shortcut by default and the taskbar shows the right icon.

### Releases
- Release notes end with install steps, the update channel, safety notes and links to the user guides.

## [0.1.0-beta.5] - 2026-12-09

### Releases
- Releases can be published from the Actions page (Release ▸ Run workflow ▸ Publish) without pushing a tag by hand.

### Several projects at once
- Project tabs in one window: Ctrl+N opens a new project tab, Open uses a new tab (or switches to an open file), Ctrl+Tab / Ctrl+Shift+Tab switch, Ctrl+W closes with the usual save prompt; tabs can be reordered.

### New look
- One modern design for dark and light: flat surfaces, thin separators, rounded controls, underlined workspace tabs, cleaner menus, fields, tables and scroll bars; the Diagnostics panel starts smaller.
- On Windows the app draws its own title bar (logo, menus, project name and version, search, theme, window buttons) while keeping Snap, Snap Layouts, the shadow and resizing; Preferences ▸ Appearance ▸ "Use the system title bar" switches back to the Windows frame.
- Editor-style project tabs (close button on hover, "+" after the last tab, middle-click closes) and a new command search card (Ctrl+K).

### New top bar
- Menus, the centred "FurnitureOS / project name" with the version tag and an unsaved-changes dot, a command search (Ctrl+K) that finds and runs any menu action, and a quick theme switch.
- New projects get real names ("Project 1", "Project 2"…) instead of "Untitled"; Save As proposes that name.

## [0.1.0-beta.4] - 2026-12-08

### Projections workspace (2D editing like bCAD)
- New **Projections** tab: front/top/left/right/back/bottom views (Ctrl+1…6) or a three-view layout (Ctrl+0) at one scale; edits in any view update the others and the 3D model.
- Click a part or one of its edges; drag an edge to resize (snaps to other edges and the grid) or type the size; drag to move (Ctrl copies), arrow keys nudge; draw panels as rectangles, mirror, scale and delete; live dimensions you can click and type.
- Free panels are fully editable; cabinets and desks change their overall size from their outline edges.
- 3D tool labels stay inside the view near its edges.

### Building furniture from scratch
- Right-click menus in the 3D view and project browser (size, move, rotate, copy/paste, duplicate, mirror, array, delete, material, edge bands, machining, connect, group, hide/isolate, add shelf/divider, draw panel here).
- Draw panel starts on the clicked face or floor point; Tab changes the plane, Space flips the thickness side; narrow edges are easier to pick.
- Panel between accepts any faces and places panels flush; horizontal/vertical/frontal panels work inside closed carcasses; corners win over midpoints when snapping.
- Grouping makes the group width stretch the carcass; group parameters are edited directly in Properties.
- Double-click a part to edit its size, F2 renames, Ctrl+A selects all, Esc clears the selection.
- Cleaner project browser (one row per free panel); Drawing Studio creates the first sheet automatically.

### Works on more PCs
- The 3D view no longer stays empty on graphics drivers below OpenGL 3.3: the app switches to built-in software rendering automatically; Preferences ▸ 3D view lets you choose; Help ▸ About shows graphics details.

## [0.1.0-beta.3] - 2026-12-02

### Interface redesign
- One consistent icon set; a quick-access bar plus one toolbar per workspace (instead of four stacked toolbars); tooltips show shortcuts.
- Typed values everywhere in 3D: a value box next to the cursor for every tool (Tab between fields, Enter applies, Esc cancels).
- Placement fields in Properties (X/Y/Z, rotation, panel length/width) accepting expressions such as `600-18`.
- Click a resize handle to type the exact size; distances from a selected panel to its neighbours are shown and can be typed to move it.
- Horizontal, vertical and frontal panel tools (Ctrl+Shift+H/V/F) fill the free space under the cursor; Space switches the base point.
- Compact Properties panel with collapsible sections; the Group section only appears for grouped items; the window now fits 1280 px screens.
- Start card in an empty project (draw a panel, add a cabinet, open a sample).

### Also since beta.2
- Themes (light, dark, custom), instant start, 3D navigation (view cube, standard views, hidden-line, X-ray, hide/isolate),
  3D modelling tools, connecting panels with connectors, groups with parameters, per-panel machining and the Drawing Studio.

## [0.1.0-beta.2] - 2026-12-01

Fixes the Windows build of beta.1 (a test used a non-portable constant; GUI tests now use Qt file dialogs on every OS). Same features as beta.1.

## [0.1.0-beta.1] - 2026-12-01 (not published: Windows build failed)

First test version for workshop testing. Everything in 0.1.0 below, plus the CAD core:
free modelling in 3D (draw panel, move/rotate with snapping, push/pull), connecting panels
with connectors, groups with parameters, per-panel machining, the Drawing Studio for your own
drawing sheets, themes (light/dark/custom), instant start and in-app updates.

Hardware sizes are generic and unverified: check every drilling position against the real
fitting's data sheet. CAM output is not verified for any machine. The installer is unsigned.

### Fixed
- Sliding-door recessed grips are generated with the correct winding; the wardrobe sample has handles again.
- Template size dialog labels the height correctly for wall cabinets, shelving, desks and tables.
- Cabinet names were hidden in the project browser by long size descriptions.
- Unit suffixes and quote notes are translated in Ukrainian mode.
- The inspector heading reads "Desk / table" for desks and tables.

### Added
- A generic 4 mm clear float glass material in the default library of new projects.
- A GUI walkthrough test that opens every sample, template, workspace and dialog in English and Ukrainian.

## [0.1.0] - 2026-11-27

First test release. **This is a preview for trying the program, not a production tool**: nothing has
been used in real production yet, and every output that goes to a workshop or a machine must be checked
by hand. The full list of limits is in `KNOWN_LIMITATIONS.md`.

### Added

- **Desktop application** (Windows, Linux; English and Ukrainian): parametric cabinets, wardrobes,
  kitchen units, desks and tables from templates; editors for interior (shelves, partitions, drawers,
  inner drawers, clothes rails), fronts (doors, drawers, lift-up flaps, sliding doors, frame-and-panel and
  glass fronts), hardware choices, part overrides and part shapes; 3D view with measure, section,
  realistic display and resize handles; top-down plan view; undo/redo; autosave with crash recovery.
- **Furniture types**: carcass cabinets, blind-corner and L-shaped corner cabinets, appliance housings
  (oven niche, dishwasher gap), sliding-door wardrobes, desks and tables (panel ends or generic legs,
  drawer pedestal), drawer boxes with generic slides, kitchen worktops and plinths over straight runs.
- **Shaped parts**: corner radii, arched edges, custom outlines and cut-outs; DXF and SVG outline import.
- **Production documents**: cut lists, edge-banding lists and job lists, hardware and bought-in lists,
  packing lists, generic assembly sheets, part labels with Code 128 barcodes, a printable job pack (HTML),
  cost estimates and quotes (missing prices are listed as unpriced, never invented).
- **Cutting**: guillotine sheet cutting optimiser, true-shape nesting for shaped parts, linear (1D)
  cutting and edge-band roll planning, workshop offcut stock; every layout is checked by an independent
  validator.
- **Drawings**: part, assembly, isometric and exploded views with dimensions; SVG, DXF and PDF export;
  exact-scale printing with a calibration mark.
- **Validation**: interference checks, model checks, optional engineering rule checks (labelled heuristics).
- **CAM foundation**: drilling, contour routing with true arcs and pocket clearing, tool library files,
  a simulator that refuses programs that would cut below the stock or miss a feature.
- **Project files** (`.fosp`) with atomic save and backups; reusable components (`.foscomp`), production
  batches (`.fosbatch`), libraries (`.foslib`); declarative data plugins.
- **Command-line tool `fos`** for everything above (create, edit, validate, cut, drawings, CAM, quotes,
  batches, comparisons).
- **Windows packages**: per-user installer (no administrator rights) and a portable ZIP; Linux tarball.

### Known limitations

- **Hardware data is generic and unverified.** Hinges, slides, connectors, tracks, hangers and legs are
  generic models, not manufacturer data. Check every drilling position against the real fitting's data
  sheet before drilling.
- **CAM output is unverified.** The G-code is a generic dialect that has never been run on a physical
  machine; no postprocessor is verified for any controller. It must be reviewed and proven by a qualified
  operator.
- Cutting and nesting are heuristics, not optimal solvers.
- Exact-scale printing has not been checked on a physical printer by the project.
- Worktops and plinths: straight runs only. Contours: lines and arcs only (no splines or Béziers).
- Generated part names are English only; the Ukrainian interface text still needs native review.
- The Windows installer and executables are **not code-signed**: Windows SmartScreen shows a warning on
  first start (see `docs/user-guide/installing-windows.md`).
- No macOS build.

[Unreleased]: https://github.com/shinigamich/furnitureos/compare/v0.1.0...HEAD
[0.1.0]: https://github.com/shinigamich/furnitureos/releases/tag/v0.1.0
