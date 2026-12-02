<!-- SPDX-License-Identifier: AGPL-3.0-only -->
# UI redesign brief — for a panel-furniture maker coming from bCAD

Status: proposal (research + plan, no code changed). Audience: GUI contributors.
Target user: experienced cabinet maker who models in bCAD Мебель / БАЗИС / PRO100 daily and judges a tool
by how fast a carcass of panels can be built *by typed numbers* and turned into drawings and a cut list.

## 1. What the established tools do (summary of public sources)

Research was done with web search only; direct page fetches were blocked by this session's network policy
(dtf.ru, slideshare.net, cdn.bazissoft.ru), so most points come from search-result excerpts of official
PDFs, wikis and forums. **[unverified]** marks points from general knowledge not confirmed by a source found here.

| Tool | Layout | Panel creation / positioning | Editing sizes | Materials, edges, fittings | Drawings |
|---|---|---|---|---|---|
| **БАЗИС-Мебельщик** | Classic CAD window: menus + many toolbars, auxiliary docked panels (e.g. "Библиотекарь"), an object tree with a flat-list mode. | Three explicit commands: *horizontal*, *vertical*, *frontal* panel; orientation is "by front view" or "by active projection". Typical case: place a horizontal panel *between two verticals* — the extent is taken from them. **Space/Tab** cycle the panel's base point, **Ctrl** jumps to the left/right extreme, **LMB or Enter** fixes it. | Numeric fields during placement; object properties dialog **[partly unverified]**. | Library-driven materials, edge band, fasteners; separate modules for cutting, estimate, CNC, packing. | Separate drawing/specification modules; strong production output. |
| **bCAD Мебель** | "Classic CAD environment", steep start, needs some engineering background (reviews). Multi-viewport (front/top/side + 3D) **[unverified]**. | Panels of any shape (flat, shaped, bent); grid snapping in panel-thickness steps (16 mm in the official exercise); object snaps to endpoints, intersections, projections; node highlighting since 3.92. Panel extent can be set with the mouse inside the panel edit window. | Panel edit window with numeric fields + mouse "extent" button. | Built-in material and hardware base is praised; complaints that hardware holes are not visible in the project and the library is "raw". | Automatic part drawings incl. bent-panel developments; drawing settings; ESKD-style output and estimate; bCUT cutting module. |
| **PRO100** | Three zones: toolbars on top, work area, *Library* panel. Status bar shows count, position and size of the selection. | Drag items from the library; elements snap/stick to each other **[unverified]**. | **Double-click opens the element's properties window**, sizes typed there. Grouping edits several elements together; Ctrl+A selects all. | Materials via properties/sliders (forum: preview only updates after closing the window). | Weak: users say dimensioning is awkward and drilling maps are almost impossible. Praised as simple, light and fast; called dated. |
| **K3-Мебель** | Numbered view windows (auto-dimension works "in view window №1"). Furniture-panel parameter tab. | Panels, fronts, profiles, fasteners, hardware as product objects. | Linear dimension with typed base-point input. | Fasteners and drilling per joint; materials, edges. | Panel drawings with chain or from-base dimensions; auto-dimension chain between panels inside a window. |
| **Астра Конструктор Мебели** | Work scene + object/library panels (video tutorials). | Create part → assemble product → edge → fasten. | Typed sizes **[unverified]**. | Edges applied per part; **fasteners placed manually or automatically**, auto rules configurable in a reference book (confirmat, minifix, rafix, Blum). | Part drawings and drilling maps with hole coordinates; cut-list transfer, CNC. |
| **Woodwork for Inventor** | Inventor ribbon + browser tree + property panel. | Top-down: model an overall solid ("skeleton"), then *DressUp* converts its faces into boards; joints next; materials/edges last. Parametric: changing overall width updates all boards. | Inventor parameters/dimensions. | Board materials, edge treatment, joints from a library. | Inventor drawings + Woodwork specification. |
| **SketchUp** (modelling reference) | Tool icons on top/left, right-side tray with *Entity Info* (selected object's properties, editable) and *Outliner* (tree, filter box, two-way selection). | Inference snapping (endpoints, midpoints, on-face, axis colours). | **Measurements box**: start a gesture, type a value, Enter — no focus click; works for draw, push/pull, move, scale. Known pitfalls: typing after an approximate push/pull, Shift breaking typed input. | Paint bucket / materials tray. | LayOut (separate app); forum: assembly → shop drawing workflow is painful. |

Recurring patterns worth copying:
1. **Typed numbers first, mouse second.** Every serious tool lets the user place a panel and type its
   size/offset without leaving the viewport (Bazis Enter, SketchUp VCB, bCAD fields).
2. **Panel between / by base point.** "Put a shelf between these two sides" is the core gesture; base point
   cycling (Bazis Space/Tab) chooses which corner the typed offset is measured from.
3. **Orientation is explicit** (horizontal / vertical / frontal) and tied to the active view.
4. **Object tree + properties panel always visible**; properties editable in place (SketchUp Entity Info,
   Inventor), not only via modal dialogs (PRO100's modal dialog is a common complaint).
5. **Fasteners by rule, then manual override** (Astra auto + manual; Bazis/K3 joint libraries).
6. **Drawings are generated, then tweaked** (K3 chain / from-base dimension choice, bCAD part drawings).
7. Complaints to avoid: dated cluttered toolbars, steep start, hidden hardware holes, modal property windows
   that don't preview, awkward dimensioning.

Sources: Bazis quick start https://cdn.bazissoft.ru/documentation/ru/BazisQuick_start.pdf ·
Bazis manual https://cdn.bazissoft.ru/documentation/ru/Bazis.pdf · Bazis "My first nightstand"
https://cdn.bazissoft.ru/documentation/ru/my_first_tumb.pdf · forum https://promebelclub.ru/forum/showthread.php?t=9523&page=2 ·
bCAD exercise (third-party upload) https://es.slideshare.net/guestb7041/furniture-exercise · bCAD release notes
https://www.bcad.ru/ver/39, https://bcad.ru/news/bCAD_news_4_1_1464-1481.pdf, https://www.bcad.ru/news/bCAD_news_old.pdf ·
bCAD reviews https://forum.sdelaimebel.ru/topic/69-preimushhestva-bcad/, https://promebelclub.ru/forum/showthread.php?t=14845 ·
PRO100 https://irecommend.ru/content/pro100-programma-dlya-proektirovaniya-intererov-polnostyu-opravdyvayushchaya-svoe-nazvanie,
https://promebelclub.ru/forum/showthread.php?t=1821&page=18, https://www.scribd.com/doc/212681909/Manual ·
K3 https://wiki.k3-mebel.ru/index.php/Линейный_размер, http://wikik3mebel.labutin4.beget.tech/index.php/Авторазмер_от_базы,
https://wiki.k3-mebel.ru/index.php/Настройка_чертежей_К3-Мебель · Astra https://astra-km.ru/software/astra-konstruktor-mebeli/,
https://www.youtube.com/watch?v=uljraQnFb3g, https://forum.promebelclub.ru/topic/7/ · Woodwork for Inventor
https://woodworkforinventor.freshdesk.com/support/solutions/articles/17000034388-dressing-up-the-skeleton-body-with-boards,
https://www.symetri.co.uk/products/woodwork-for-inventor/features/ · SketchUp https://help.sketchup.com/en/using-measurements-box,
https://help.sketchup.com/en/sketchup/dialog-boxes-and-trays, https://help.sketchup.com/en/sketchup/working-hierarchies-outliner,
https://forums.sketchup.com/t/need-to-adjust-from-an-approximate-to-an-exact-length/23351.
No proprietary text, screenshots or icons were copied; all of the above is paraphrased.

## 2. What FurnitureOS has today (read 2026-12-02)

* `MainWindow` (`src/app/src/gui/main_window.cpp`): central `QTabWidget` with **8 workspace tabs**
  (3D, Drawings, Production, Cutting, Quote, Packing, Plan, Drawing Studio). Docks: *Project browser* and
  *Components* tabbed on the left, *Properties* (inspector, min 390 px) right, *Diagnostics* bottom.
* **Four toolbars** stacked at the top (`main_window_actions.cpp::buildMenus`, `tool_controller.cpp`,
  `view_navigation.cpp`, `view_tools.cpp`): Main (New/Open/Save/Undo/Redo + text-only Zoom extents, Measure,
  Section), 3D tools (Select Q, Move M/G, Rotate R, Draw panel P, Panel between B, Push/pull U + Material
  combo + Grid spin + Snap checkbox), View (Zoom sel., X-ray, Hide, Isolate, Show all), Section plane.
* **Icons:** only 7 `QStyle::standardIcon`s (file/open/save/arrows); every other action is text-only. No
  icon resources exist (`resources/samples.qrc` only).
* **Typed entry exists** (`tools3d_entry.hpp`, `tool_base.cpp::feedEntry`): "600x400", axis lock X/Y/Z, Enter;
  but the typed buffer is shown only in the status-bar hint — no on-canvas field.
* **Resize handles** (viewport `manipulator.hpp`): drag arrows with "W 912 mm" label; values cannot be typed
  on the handle (Behaviour: drag → `resizeRequested`).
* **Panel between** tool (B) and *Edit ▸ Add panel…* modal dialog with placements (on top/below/left/…/fill gap).
* **Inspector** (`inspector_panel.cpp`, `inspector_cabinet.cpp`): cabinet tabs Parameters / Construction /
  Interior; panel item = name + parameters; part = read-only facts + override editor. **No X/Y/Z position or
  rotation fields** — position changes only via Move tool or *Move / rotate…* dialog (Shift+G).
* **Project browser** (`project_browser.cpp`): item → assembly → parts tree; no viewport context menu.
* **Single 3D viewport** with view cube, presets in a submenu, perspective default (O / Shift+P).
* **Empty state:** modal Welcome dialog (`welcome_dialog.cpp`); an empty 3D view has no guidance; inspector
  says "Select a cabinet or a part…".
* Connectors: *Edit ▸ Connect panels…* dialog (`joint_dialog.cpp`) with detected contacts; hardware is not
  drawn in 3D (viewport README Limitations).

## 3. Top 15 changes, ranked by impact for a bCAD user

**1. On-canvas numeric input box (VCB) for every tool.** Today: typed buffer hidden in the status bar.
Change: a floating, always-visible input field anchored near the cursor (and mirrored at the right of the
status bar, SketchUp-style) that shows the live value ("L 600 × W 400", "ΔX 32") and the typed text; Tab moves
between fields (length → width → offset), Enter commits, Esc cancels. Files: new `gui/value_box.{hpp,cpp}`
(QWidget overlay on the viewport), `tool_base.{hpp,cpp}` (expose `entryFields()` instead of a hint string),
`tool_draw_panel.cpp`, `tool_move.cpp`, `tool_push_pull.cpp`, `tool_rotate.cpp`, `tool_controller.cpp`
(route keys to the box, keep `ShortcutOverride` filter).

**2. Typed values on resize handles and dynamic dimensions.** Today: drag-only handles with a label.
Change: click (not drag) on a handle or its label opens an inline edit with the current value; show temporary
dimension lines from the selected panel to the nearest neighbouring panel/carcass faces on each axis (gap
left/right/above/below), each clickable to type a new gap — this is how bCAD/Bazis users think ("shelf 320 from
the bottom"). Files: `viewport/include/fos/viewport/manipulator.hpp` + `src/viewport_widget*.cpp` (new
`gapDimensions` overlay + `valueEdited` signal), `app/include/fos/app/resize.hpp` (+ `gapCommand` via
`tools3d_snap.hpp` neighbour planes), `main_window.cpp` (connect signal like `resizeRequested`).

**3. Orientation-first panel tools: Horizontal / Vertical / Frontal panel + base-point cycling.**
Today: Draw panel picks a plane with Tab; Panel between guesses orientation. Change: three explicit tools
(H, V, F keys — see #10) that create a panel filling the *cavity under the cursor* (bounded by the nearest
panels on the free axes, like Bazis "between two verticals"), with Space cycling the base point
(min / centre / max) and the value box asking only the offset from that base. Keep "Panel between" as the
two-click fallback. Files: `tools3d_entry.hpp`/`tools3d_edit.hpp` (`cavityAt(point, orientation)` from
`partSnapBoxes`), new `gui/tool_oriented_panel.{hpp,cpp}`, `tool_controller.cpp` (register), `panel_tools.hpp`
(reuse `planAddPanel` FillGap logic).

**4. Position & rotation fields in the Properties panel.** Today: none; only modal Shift+G dialog.
Change: a top "Placement" group for any item/panel: X, Y, Z (min corner, with base-point combo), rotation
about Z (and X/Y for free panels), size L/W/T for panels — each a parameter-style line edit accepting
expressions, Enter commits one `commands::setPlacement`. Files: `inspector_panel.cpp` (new
`buildPlacement`), `app/include/fos/app/edit_tools.hpp` (`moveItemsToCommand` already exists), tests in
`src/app/tests`.

**5. Consistent icon set and a single tool ribbon/toolbar per workspace.** Today: 4 stacked toolbars, mostly
text, 7 generic Qt icons. Change: ship one monochrome SVG set (24 px, 1.5 px stroke, theme-tinted via
`ThemeManager`), ~45 icons: file, undo, select/move/rotate/push-pull, H/V/F panel, panel between, back panel,
door, drawer, shelf, connector, edge band, material, measure, section, views (front/top/left/iso, 1-/4-view),
display modes, hide/isolate, drawings, cut list. Reorganise into: *Quick access* (file/undo) + one context
toolbar per workspace tab (Model, Drawings, Production…), grouped with separators and labels-under-icons
option. Files: new `src/app/resources/icons/*.svg` + `icons.qrc` (CMake `src/app/CMakeLists.txt`), new
`gui/icons.{hpp,cpp}` (`fosIcon("panel-horizontal")` tinted per theme), `main_window_actions.cpp` (`make`
lambda takes an icon name), `tool_controller.cpp`, `view_navigation.cpp`, `view_tools.cpp`. Licence: draw
own icons or use an AGPL-compatible set (e.g. Tabler/Lucide, MIT/ISC) and list it in `THIRD_PARTY_LICENSES.md`.

**6. Object tree as the primary structure view.** Today: browser tree item → assembly → parts, tabbed with
Components. Change: give it its own always-visible left dock (Components moves to a right-side "Library"
dock, PRO100-style), add eye (visibility) and lock columns, a filter box (SketchUp Outliner), part icons by
role (side/shelf/back/door/drawer), rename with F2, drag to group, and a context menu (Select, Hide, Isolate,
Zoom to, Duplicate, Delete, Connect panels, Save as component, Properties). Files: `project_browser.{hpp,cpp}`,
`app/include/fos/app/browser_tree.hpp` (role/visibility in nodes), `main_window.cpp::buildDocks`.

**7. Optional 4-view layout (front / top / left / 3D).** Today: one viewport. Change: View ▸ Layout: Single /
Two (front + 3D) / Four; each pane an orthographic preset with its own camera, shared scene and selection;
double-click a pane title or press the layout key to maximise it. Ortho panes default to *Shaded with edges*,
no perspective. Files: new `gui/viewport_layout.{hpp,cpp}` (QSplitter grid of `ViewportWidget`s sharing the
model), `main_window.cpp` (central widget of the 3D tab), `viewport_widget` (allow a locked preset per
instance), tools must take `ToolContext` from the pane under the cursor (`tool_controller.cpp` installs the
filter on every pane).

**8. Material & edge "brush" with visible edges.** Today: materials/edges per role in Construction tab,
per-part via override editor; edge bands only visible in Realistic mode. Change: a Material & edges dock
(library list with swatches) + two tools: *Apply material* (click part = `partMaterialCommand`) and *Apply
edge band* (click a part edge = `partEdgeCommand` for that side, Shift = all four); draw banded edges as a
coloured strip in all shaded modes. Files: new `gui/tool_apply_material.{hpp,cpp}`, `cabinet_parts.hpp`
(commands exist), `viewport/src` edge colour in non-realistic modes, `main_window.cpp` (dock).

**9. Connectors: rule-based with in-model display.** Today: Connect panels dialog; hardware/holes not drawn.
Change: (a) project-level "Connection rule" (e.g. confirmat 7×50 at 50 mm from edges, step 32) applied
automatically to new contacts, (b) *Connector* tool: click a contact edge → place/remove/override, (c) draw
connectors and holes as simple cylinders, toggle in View ▸ Show. Addresses the top bCAD complaint (holes not
visible). Files: `joint_rows.hpp`, `joint_dialog.cpp`, new `gui/tool_connector.{hpp,cpp}`, viewport hole
rendering (README Limitations lists the gap).

**10. bCAD/Bazis/PRO100-friendly shortcut scheme (selectable).** Today: Blender/SketchUp-like single letters
(Q, M/G, R, P, B, U, T, S, 1–5, F, H). Change: Preferences ▸ Keyboard scheme: *FurnitureOS* (current) or
*Furniture CAD classic*: Enter/LMB fixes, Space/Tab cycles base point, Esc cancels, Delete deletes,
double-click opens properties (PRO100), Ctrl+A select all, arrows nudge by grid / Shift+arrows ×10, F-keys for
views (assign F5 front, F6 top, F7 left, F8 iso — **choose after verifying bCAD's actual keys**), H/V/F
oriented panels, Ctrl+D duplicate. Make all shortcuts editable in `ShortcutsDialog` and stored in QSettings.
Files: `dialogs.cpp` (ShortcutsDialog editable), `settings.{hpp,cpp}` (scheme), `main_window_actions.cpp`,
`tool_controller.cpp`, `view_navigation.cpp`.

**11. Defaults tuned for workshop use.** Today: perspective default, grid 1 mm-ish via spin box, snap on,
default material = PB 18. Change: orthographic in ortho panes, *Shaded with edges* default, grid = material
thickness step option ("grid = 16/18 mm" like the bCAD exercise), units label on every numeric field,
last-used material and edge band remembered per project, new-panel edges default from the project rule.
Files: `settings.cpp` (Preferences), `tool_controller.cpp` (grid/material defaults), `view_navigation.cpp`
(`orthoDefault`).

**12. Empty-state guidance in the 3D view.** Today: modal Welcome dialog; empty viewport is blank. Change:
when the project has no items, overlay a centred card in the viewport: "Start from a cabinet template",
"Draw a horizontal / vertical panel (H / V)", "Open sample", plus a 3-step mini tour (place panel → type size
→ panel between). Hide after the first item; "Don't show again" in QSettings. Keep Welcome for language only.
Files: new `gui/empty_state_overlay.{hpp,cpp}`, `main_window.cpp` (show on `projectChanged` when
`items.empty()`), `welcome_dialog.cpp` (slim down).

**13. Properties panel layout: compact, sectioned, non-modal.** Today: 390 px-wide scroll area with tabs,
groups and inline notes. Change: collapsible sections (Placement, Size, Material & edges, Construction,
Interior, Hardware, Shape) with remembered expand state; 2-column label/value rows; units right-aligned;
derived values greyed; change preview applied on Enter without closing anything; header shows item icon +
name + size "600 × 720 × 560". Files: `inspector_panel.cpp`, `inspector_cabinet.cpp`, `inspector_desk.cpp`,
`form_widgets.hpp` (collapsible section widget).

**14. Workspace tabs → mode switcher with production flow.** Today: 8 equal tabs incl. Drawing Studio,
Quote, Packing. Change: a left-edge or top segmented switcher ordered as the workflow: Model → Drawings →
Cut list & cutting → Quote/Packing (secondary in a "More" menu); each mode swaps the context toolbar (#5) and
hides docks it does not use (Diagnostics collapsed to a status-bar badge that opens it). Files:
`main_window.cpp` (tabs → `QStackedWidget` + mode bar), `main_window_actions.cpp` (per-mode toolbars),
`diagnostics_panel.cpp` (badge).

**15. Drawings: chain vs. from-base dimensioning and per-part sheets.** Today: generated drawings with offset /
text / hide edits and two-corner user dimensions. Change: drawing settings toggle "chain" / "from base corner"
(K3 pattern), one-click "Part drawings of all panels" sheet set, and drilling-map view with hole coordinate
table. Files: `drawings_workspace.cpp`, `app/include/fos/app/drawing_request.hpp`, drawings module options.

## 4. Suggested order

Phase A (fast wins, mostly GUI): #5 icons/toolbars, #12 empty state, #11 defaults, #6 tree, #13 properties.
Phase B (modelling core): #1 value box, #4 placement fields, #2 typed handles + gap dimensions, #3 oriented
panels. Phase C: #7 four-view, #8 material/edge brush, #10 shortcut schemes, #9 connectors, #14 modes, #15.
Each change must keep the rule from `src/app/README.md`: the GUI only issues `project::Command`s (one undo
step per user action) and never computes manufacturing values itself.

## 5. Open questions / to verify

* bCAD's exact view and panel shortcuts and whether its default is a 4-view layout — get from a bCAD user
  or the official help (not reachable here) before fixing #10 key assignments.
* PRO100 snapping/sticking behaviour when dragging — unverified.
* Allow-list `cdn.bazissoft.ru`, `dtf.ru`, `bcad.ru`, `wiki.k3-mebel.ru` to fetch the manuals for a second pass.
