# Changelog

All notable changes to FurnitureOS are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/); versions follow
[semantic versioning](https://semver.org/). Pre-releases carry a suffix such as `-beta.1`.
The release workflow publishes the section whose heading matches the tag as the release notes
(see `docs/development/releasing.md`).

## [Unreleased]

### Added
- **Projections: machining.** Holes, grooves and pockets are drawn in every view. Place a hole (D), hole row (Shift+D), groove (J) or pocket (Shift+J) on the face or edge you look at, drag it, click a distance to an edge to type it, double-click to change its values.
- **Projections: panel shapes.** Round (W) or chamfer (Shift+W) a corner, cut a notch (N), cut a rectangular (Shift+N) or round opening, reset the shape. On a cabinet part the cabinet is converted to panels first.
- **Projections: measure (L)** and **hide / isolate / show all** (H, Shift+H, Alt+H), shared with the 3D view. The toolbar is grouped into menus.
- **Pre-milling allowance on edge bands.** Enter how much board the edgebander mills off one edge; saw sizes, cut lists, labels, nesting and routed outlines grow by it on every edge with that band, and the documents say so. The default 0 changes nothing. Older versions ignore the value and show the smaller cut sizes.
- **Plan: drag walls** in 10 mm steps, snapping to furniture (Alt: 1 mm, no snapping), or type their length. A selected window or door shows its width and its distances to both ends of the wall, all editable. Furniture that runs into a wall gets a red frame and a warning.
- **Render: decor pictures.** Put your own picture (JPG, PNG, BMP) on a board material at its real size; it follows the grain, can be mirrored or turned, and is saved with the project.
- **Projections: openings and copies.** Openings can be dragged and resized by typing. Ctrl+drag copies a hole, groove, pocket or opening; one click mirrors it across the panel. **Copy machining to…** drills another panel the same way, or as a mirrored pair (left and right side, two doors), with a preview.
- **CNC programs… (File menu, experimental, UNVERIFIED).** One file per part and face, with a list of what can and cannot be machined and a simulated run. Choose the finished panel or the saw blank before edge banding; `fos cam --stock finished|blank` does the same. The machine is fictional and no program has been run on a real one: a qualified operator must check every program. The tool table you choose is remembered.
- **Worktops and plinths follow the cabinets.** *Update worktops and plinths…* rebuilds them after cabinet changes, keeps the sink and hob over their cabinets and can also cover cabinets added beside the run; *Edit worktop…* changes an existing one. When a cabinet was deleted or replaced, the update shows the new length and rebuilds after you agree; the replacement keeps the sink or hob. Pieces changed by hand are only replaced if you agree. Worktops and plinths made with earlier versions must be added again once. Diagnostics warns when one no longer matches its cabinets.
- **L-shaped worktops** for two runs at a right angle, with a plain butt joint in the corner.
- **Quotes for customers.** Own lines (delivery, installation…), a discount, waste per material, whole sheets and edge band rolls, a rounded total, and a customer version for print, PDF or HTML without purchase prices or markup. Customer details are saved in the project file. Delete and Ctrl+D work on the selected own line, and saved files are named after the quote number and customer.
- **Warnings and refusals in Ukrainian.** Diagnostics and the reasons for a refused edit follow the program's language (about 575 messages); a few rare ones stay in English.
- **Ukrainian names of parts, standard boards, edge bands and fittings** in cut lists, labels, drawings and quotes. The project file keeps the original names, so files open the same in both languages.
- **Job pack in Ukrainian**: headings, notes, tables, packing list, assembly steps, sheet captions and legends; before, only the names were. The pictures in the Cutting tab have the same legend. Package labels, packing list, assembly sheets and edge-banding sheets are exported in Ukrainian too.
- **Parameters are named in words** ("Plinth setback", «Заглиблення цоколя»), with the name used in expressions below; the filter finds both as well as the descriptions, which are translated. Undo texts use the same words.

### Fixed
- Alt+H (Show all) works in the English interface; the Help menu had the same key.
- Names of neighbouring cabinets in the plan no longer overlap.
- Delete with a window or door selected in the plan, or in the interior and remnant lists, no longer deletes the selected cabinet.
- `fos batch quote` says when it leaves out a project's own lines, discount or other quote terms.
- CNC programs and their file names are written in plain ASCII: Ukrainian names are transliterated ("Polytsia"), because many machine controls cannot read other letters.
- The part list and cut list of the job pack are printed smaller, so that all columns fit on an A4 page.
- Sizes can be typed with «мм» as well as "mm", and group parameters accept a decimal comma.
- Exports are offered in the folder of the project file, no longer always in the home folder.
- The Rotate window takes "22.5" and "22,5" in both languages; room corners and drawing scales ("1:2,5") take a
  decimal comma.
- Counts in the on-canvas value box (copies, holes) are shown without "mm".

## [0.1.0-beta.8] - 2026-12-21

### Added
- **Projections: 2D modelling in the style of bCAD.**
  - **Box selection**: left to right selects what lies inside the box, right to left everything it touches.
  - **Stretch (E)**: a crossing box, then base and target points; crossed parts get longer or shorter, parts inside move.
  - **Fill opening (I)**: point into the gap between panels to see its size, click to add shelves, partitions or a back / front sized to it, with count, setbacks and side clearance.
  - **Move (V) and Copy (C) by base point and target point**, with repeated copies and live gaps to the neighbours; **Array (A)** by count and step or between two points (Shift+A); **Rotate 90°** (Shift+R, Ctrl+Shift+R); **Align** and **Distribute** to the first selected item.
  - **Object snaps** to corners, intersections, midpoints, centres, perpendicular and nearest points, with tracking (F3 on / off), and **typed points**: `x,y`, `@dx,dy`, `@distance<angle`.
  - **Every edge of a part can be moved.** Dragging the board face of a panel to a thickness the library does not have adds a copy of its material with that thickness (price left empty) instead of refusing. Edges of cabinet parts that have no parameter of their own (shelf ends, inner faces of sides, the top between the sides) convert the cabinet to panels first, after one question per session; one Undo brings the cabinet back.
- The Render tab draws profile parts (cornices, plinth and frame profiles, rails, tubes), mitred ends included, in the section's colour; aluminium and steel sections look metallic.
- The render recognises Ukrainian material names (дуб, горіх, паркет, ламінат, мармур, граніт, бетон, цегла, плитка, алюміній, сталь, глянець, матовий…) as well as English ones when it picks textures and finishes. A floor named "Parquet" or «Паркет» renders as wood instead of tiles.

### Fixed
- Check for updates works when GitHub's limit for anonymous API requests (60 per hour per network) is reached: it then reads the latest release's update.json from github.com directly.

## [0.1.0-beta.7] - 2026-12-11

### Drawing Studio: editing the drawing
- **Offset (O), Trim (T), Extend (E), Fillet (F), Chamfer (Shift+F) and Explode (X)** for lines, polylines, circles and arcs on a sheet. Trim and extend work against model view edges too. Distance, radius and chamfer sizes are typed in the on-canvas value box; each edit is one undo step.
- **Ordinate dimensions** along X and Y from a clicked base, and **level marks** (ESKD triangle on a shelf) with signed values in metres (+0,720) or millimetres (+720).

### ESKD sheets and part drawings
- **ESKD / DSTU sheets**: GOST 2.301 frame with the 20 mm filing margin and the main title block form 1 of GOST 2.104 / ДСТУ ГОСТ 2.104 (185 × 55 mm). Available in the Drawings tab and per Drawing Studio sheet, with a default in Preferences ▸ General. Scale, sheet n of N, name, designation, developer and date are filled automatically; material and mass of a single-part sheet come from the model (mass only when the material density is set).
- **Create part drawings…**: sheets with one drawing per distinct part, grouped as in the cut list, each with its face view, holes and grooves, finished and cut (blank) size, edge bands and quantity. Filters: all parts, parts with machining, shaped parts; A4 or A3.
- Project elevations and plans of items forming several straight runs get **one view per run**; the run of a view can be chosen in the view panel.

### Bent panels
- A free panel can be **bent along its length**: a straight lead-in, one arc of up to 180° and a straight lead-out (Properties ▸ Bend). The radius can be measured on the inner, neutral or outer surface, and you choose which layer gives the flat blank. The 3D view, render, OBJ export, snapping and the interference check use the bent shape; drawings draw it as outlines; the part drawing, cut list and labels show the flat blank with the bend data; CAM machines the flat blank and warns that bending is manual.

### Profile parts
- **Profiles** (cornices, plinth and frame profiles, rails, tubes, glazing beads, trims): a 2D section run straight along a length with square or mitred ends. Edit ▸ Add profile…, editing in Properties, a Profiles tab in the library with a shape editor and DXF import, six generic built-in sections.
- Profiles appear in 3D, drawings, validation, reports and quotes (priced per metre; unpriced sections are flagged). **Profile bar cutting** from stock lengths in the Cutting tab and with `fos profile-cut`.

### Shelves, partitions, connectors, edge bands
- Shelves and partitions **by count, fixed step, as many as fit with a minimum gap, or explicit positions**; the rule is saved and applied again when the cabinet is resized. "Shelves / partitions between…" for two free panels.
- Joint pattern editor (count, edge distance, maximum spacing, positions) with an optional dowel beside each cam lock; **Same on the opposite end** and **Mirror to the symmetric panel**.
- **Edit ▸ Replace connectors…** swaps one connector type for another in the selection or the whole project in one undo step; drilling is regenerated.
- **Close with edge band**: bands all open (or only visible open) edges of the selection in one step.

### Fixes
- Fixed a crash when the project was edited while the Render tab was rendering, and a possible crash when closing a project window or tab.
- Project overview: the isometric depth dimension no longer crosses the furniture in the front-left view, dimension values no longer overlap their lines, and views keep clear of the frame and title block when a standard scale allows it.

### Files
- New optional keys (`bend`, `profileSections`, `profiles`, `shelfRule`, `dividerRule`, joint `maxSpacing`/`addDowels`/`dowelOffset`, Drawing Studio `titleBlock`/`eskd`/`run`/`part`, level and ordinate dimensions) are written only when used; older files load and save unchanged.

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
