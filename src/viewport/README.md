# viewport — 3D view of a domain::Model (Qt 6 + OpenGL 3.3 core)

Module `fos::viewport` (deps: `fos::geometry`, `fos::domain`, Qt6 Widgets/OpenGL/OpenGLWidgets).
It only **displays** a resolved `domain::Model`; it never modifies it and never defines
authoritative geometry.

| Header | Content |
|---|---|
| `viewport_widget.hpp` | `ViewportWidget` (QOpenGLWidget) — integration contract; additions: `camera()`, `setCamera()` |
| `camera.hpp` | Qt-free orbit camera: presets, perspective/orthographic, matrices, pixel ⇄ ray |
| `scene.hpp` | Qt-free display scene: flattened parts, hidden/isolated/selected state, CPU picking, vertex arrays, Realistic-mode surface attributes |
| `view_options.hpp`, `grid.hpp` | display modes and options, navigation options, adaptive grid |
| `view_cube.hpp` | Qt-free view cube regions (26 faces / edges / corners) |
| `viewport_tool.hpp` | extension point for interactive 3D tools (below) |
| `snap.hpp` | Qt-free snapping and distance measurement |
| `manipulator.hpp` | Qt-free math of the resize handles |
| `section.hpp` | axis-aligned section plane |
| `shape_mesh.hpp` | display meshes of contoured parts (outline extruded, through cut-outs) |
| `profile_mesh.hpp` | display meshes of profile parts (ADR-0010): `makeProfileGeometry` (section outline with holes extruded along X between the two end-cut surfaces, square or mitred), `profileChordTolerance` |
| `room_display.hpp` | `RoomDisplaySolid` (mesh, colour, alpha, outward direction) for `ViewportWidget::setRoom`; drawn by the private `room_pass` |
| `gl_support.hpp` | OpenGL 3.3 requirement, start-up probe (`probeOpenGl`), copyable `glInfoText`; `ViewportWidget::glInfo()/glError()` and a selectable "not available" message instead of an empty view |

## Tool extension point (`viewport_tool.hpp`) — for interactive 3D tools

```cpp
class MyTool : public fos::viewport::ViewportTool {
    bool mousePress(ToolContext& ctx, const ToolMouseEvent& e) override;   // left button only
    bool mouseMove(ToolContext& ctx, const ToolMouseEvent& e) override;    // drag AND hover
    bool mouseRelease(ToolContext& ctx, const ToolMouseEvent& e) override;
    bool mouseDoubleClick(ToolContext& ctx, const ToolMouseEvent& e) override;
    bool keyPress(ToolContext& ctx, QKeyEvent& e) override;
    void paintOverlay(ToolContext& ctx, QPainter& p) override;              // after each frame
    void activated(ToolContext&) / deactivated(ToolContext&) / hoverLeft(ToolContext&);
    QCursor cursor() const override;                                        // default cross
};
viewport->setActiveTool(&tool);   // non-owning; nullptr = none; emits activeToolChanged(tool*)
viewport->activeTool();
```

* Handlers return `true` to consume the event; `false` = default behaviour (left drag orbits, left
  click emits `partClicked`). Navigation is handled by the widget first and never reaches the
  tool: middle drag = pan, right drag = orbit (Shift+right = pan), wheel = zoom to cursor.
* An Esc that the tool does not consume deactivates it. Mouse tracking is on while a tool is
  active (hover = `mouseMove` with `buttons == NoButton`). Measure mode and resize handles are
  inactive while a tool is active.
* `ToolContext` (valid during the callback): `camera()`, `scene()` (parts, ids, world
  transforms, meshes), `ray(pos)`, `pick(pos)` -> `Scene::PickHit{index, t, point}`,
  `partId(index)`, `snap(pos, radiusPx)` -> `SnapPoint{point, kind, part}` (measure-tool rules),
  `snapCandidates(part)`, `intersectPlane(pos, origin, normal)`, `floorPoint(pos)` (z = 0),
  `toScreen(world)`, `update()`, `widget()`.
* `ToolMouseEvent{pos, button, buttons, modifiers, ray}`; pixels are widget-local logical
  pixels, world = project frame, mm.
* Tools never touch the model; they emit their own requests to the application.

## Controls

| Input | Action |
|---|---|
| Left drag / right drag | Orbit (0.4°/px, pitch ±90°) about `NavigationOptions::pivot`: the surface point under the cursor at the press (default; selection centre, else target, over empty space), the selection centre, or the target |
| Middle drag, or Shift + left/right drag | Pan (the point under the cursor follows the cursor) |
| Wheel | Zoom to the cursor (factor `wheelZoomFactor` 0.85 per notch, `invertWheel`) |
| Left click (moved < 4 px) | `partClicked(id, additive)`; empty id on empty space; additive = Ctrl or Shift |
| Double click on a part | `partDoubleClicked(id)` (no extra `partClicked` for the second release) |
| Hover | Part under the cursor tinted with the palette highlight (`hoveredPartChanged`) |
| Click on the view cube (top right) | Animated turn to that face / edge / corner (26 regions, `view_cube.hpp`), framing the visible parts |

`animateViewPreset`, `animateViewDirection`, `zoomExtents` (app: Home), `zoomToSelection` (app: F) run a
250 ms eased transition (`Camera::interpolate`: shortest yaw, geometric distance); hidden widgets jump.
`setViewPreset`/`fitAll`/`setCamera` stay instant.

## Display options (`view_options.hpp`, `grid.hpp`)

`DisplayMode::HiddenLine` (faces in the background colour + edges). `DisplayOptions`: grid, view cube,
axis triad (+ X/Y/Z labels), ground shadow (parts flattened to z = 0.5 mm, 22 % black, stencil so
overlaps darken once), X-ray (faces 35 % opaque, no depth writes, edges opaque), hover highlight.
Grid: minor spacing 1/10/100/1000/10000 mm, the smallest at least 8 px apart (`adaptiveGridSpacing`),
major = 10 × minor, covering parts + 500 mm (≥ 2 m); over 400 lines per axis the grid is narrowed to a
window around the target (`gridLines`); re-uploaded only when spacing/window/colours change.
Colours: background follows the palette (dark `Base` → dark background, light palettes keep
236/238/242), grid colours mix background and ink; `setBackgroundColor`/`setGridColors` override; `setBackgroundGradient(top, bottom)` draws a vertical gradient.

Presets (`setViewPreset`, each followed by `fitAll()`): Front = observer at −Y looking along +Y
(the cabinet front, y = 0, faces you), Back, Left (observer at −X), Right, Top (front at the bottom
of the picture), Bottom, Isometric (observer at front-right-above, direction (−1, 1, −1)/√3). Z is up.
Perspective uses a 30° vertical field of view; orthographic uses the same half height at the target
plane (`distance · tan 15°`), so switching projection keeps the framing.

## Rendering approach

* One static VBO/IBO for **all** parts (24 vertices / 36 indices per part from
  `geometry::makeBox`, transformed by `Assembly::placement * Part::placement`), one line VBO with the
  12 box edges per part (`geometry::makeBoxEdges`). Each vertex carries its part index.
* Per-part colour (`Material::color`, grey 160/160/160 when the material is missing) and flags
  (visible, selected) live in a small RGBA8 texture read with `texelFetch` in the vertex shader.
  Selection / hiding / isolation only re-upload this texture (4 bytes per part); geometry is
  uploaded only when `setModel()` is called. Hidden parts are moved outside the clip volume in the
  vertex shader.
* Lighting: ambient 0.40 + diffuse 0.60 of one view-space directional light. Selected parts use the
  highlight colour (255, 140, 0) with a weak lighting term (0.85..1.0) so they stay unmistakable;
  their edges are drawn in a darker orange.
* `ShadedWithEdges` (default): faces with `glPolygonOffset(1, 1)` so the edge lines never z-fight;
  `Shaded`: faces only; `Wireframe`: edges only. Back-face culling on (meshes are outward CCW).
* Floor grid at z = 0 (100 mm minor, 1 m major lines, covering the parts + ≥ 0.5 m), axis triad in the
  bottom-left corner (X red, Y green, Z blue).
* Format request: OpenGL 3.3 core, 24-bit depth, 4× MSAA. When the context is older than 3.3, GLES,
  or a shader fails, a warning is logged (`core::log`, category `viewport`) and the view shows only
  the background; picking, camera and signals keep working.

## Contoured parts (ADR-0008)

Parts with a non-rectangular outline or cut-outs are drawn as the extrusion of their finished outline
(`shape_mesh.hpp`, `makeShapedPartGeometry`): contours tessellated with chord tolerance
`clamp(max(L, W) / 3000, 0.01, 0.2)` mm (`shapeChordTolerance`), caps triangulated with holes by bridge merging +
ear clipping (`geometry::triangulateWithHoles`, shared with the OBJ export), flat-shaded
side walls, watertight. Edge lines follow the outline and cut-outs at both faces plus vertical edges only at real
corners (tangent turn > 1°). Picking uses the part's mesh in the part frame, so a click into a sink cut-out or past
a rounded corner misses the part. A contour that cannot be triangulated falls back to the box
(`Scene::diagnostics()`, `viewport.shape.fallback_box`). Rectangular parts are unchanged (golden test).

## Bent panels, profile parts and the room

* **Bent panels** (ADR-0009): a part with `domain::isBent` (and no contour) is drawn as `domain::bentPartMesh` (flat section
  swept along the bend, `shapeChordTolerance`); `ScenePart::bent`, `size` stays the flat blank. Picking uses the bent mesh,
  the section/measure box is `domain::bentLocalBounds`, and Realistic-mode grain follows the developed station.
* **Profile parts** (ADR-0010): `Model::Assembly::profiles` are added after the panels as `ScenePart::profile` and drawn with
  `makeProfileGeometry` in the profile frame mapped to the project frame; they are pickable like other parts.
* **Room** (`setRoom(solids, hideFacingWalls = true)`): floor, wall pieces, openings, ceiling and skirting as flat-shaded
  `RoomDisplaySolid`s (opaque first, then blended ones without depth writes, two-sided lambert, `room_pass.cpp`). Walls whose
  outward side faces the camera are skipped each frame so the furniture stays visible. Display only: room solids are never
  picked, snapped to or measured, and they do not enter the model.
* `setDimensionLines` / `dimensionAt` draw gap dimension lines with clickable labels beside the resize handles (no tool, not measuring).

## Picking

`partAt()` casts a CPU ray (`Camera::rayThroughPixel` at the pixel centre) against the oriented part
boxes with `geometry::intersectRayOrientedBox`; nearest hit wins, lowest part index on ties. It uses
the same camera math as the GL matrices (tested to agree within 0.01 px) and needs no GL context.
Hidden, non-isolated and zero/non-finite-size parts are not pickable.

## Performance (measured, Mesa llvmpipe, OpenGL 4.5, 4 shared CPU cores, under xvfb)

`ViewportGl.IsometricScreenshotAndFrameTime`, 334 basic cabinets = 2 004 parts, 1280×800:

* `setModel` + first frame (CPU mesh build + GPU upload + render + readback): **≈ 47 ms**
* orbiting frame including `grabFramebuffer()` readback of 1280×800: **≈ 26 ms** (≈ 38 fps upper bound
  on a software rasteriser; hardware GPUs are far faster).

## Realistic material display

`DisplayMode::Realistic` (app: View → Display mode → "Realistic materials", key 4; the default stays
`ShadedWithEdges`). Same single draw call: a second VBO with one `SurfaceVertex` per `MeshVertex`
(`scene.hpp`, 40 bytes: surface colour, `u`/`v` in mm, grain direction, `SurfaceKind`, texture index)
feeds attribute locations 3–7. `MeshVertex` and the golden geometry hash are unchanged.

* **Board faces** (A/B): material colour; `u` runs along the grain (`Part::grain`: AlongWidth → local y,
  otherwise local x), `v` across it; grain direction = that axis through `world`, 0 when the material has
  no `hasGrain`.
* **Edges**: banded edges (`Part::edges` by EdgeSide for boxes, `PartShape::outerEdges` per contour segment
  for contoured parts via `ShapedPartGeometry::wallSegment`) take `EdgeBand::color`; raw edges and cut-out
  walls take `rawEdgeColor(material) = 0.75·(0.7·(176,146,108) + 0.3·material)` with a particleboard
  speckle. Edge `u` runs along the edge, `v` = local z.
* **Procedural grain** (fragment shader, no textures): value-noise bands ~9 mm apart across the grain with
  low-frequency wobble, fine pores, slow tone drift, ±~5–10 % brightness; plus a faint anisotropic
  (Kajiya-Kay) sheen along the grain. Each part gets a seed offset so neighbours differ. **Anti-moiré**:
  each term fades out by `fwidth(uv)` before its period reaches ~2 px (bands 1–3 mm/px, pores
  0.12–0.45 mm/px, speckle 0.25–0.9 mm/px).
* **Image textures**: `Material::texture` naming a readable image (absolute, or relative to
  `setTextureDirectory()`, which the app sets to the project file's folder; working directory when empty)
  is loaded with QImage, cached by absolute path, resampled to 1024², and uploaded as a layer of one
  mip-mapped `GL_TEXTURE_2D_ARRAY` (max 16 textures; trilinear `textureGrad`). The image x axis follows the
  grain and covers 1000 mm; y covers 1000·h/w mm. Unreadable files / library keys: one warning per
  reference (`viewport` category) and the procedural grain is used.
* No feature lines in Realistic mode; selection highlight and section caps work as in the other modes.
* Frame time (llvmpipe, 2 004 parts, 1280×800, orbit frame incl. readback, same run on a loaded
  4-core machine): Realistic **≈ 57 ms**, ShadedWithEdges **≈ 58 ms** — no measurable cost
  (`ViewportGl.RealisticModeScreenshotAndFrameTime`; FOS_VIEWPORT_REALISTIC_SCREENSHOT saves the fixture).

## Measurement tool

`setMeasureMode(true)` (app action "Measure", key M). Qt-free math in `fos/viewport/snap.hpp`:

* **Snap candidates** (`partSnapPoints`): box parts give 8 corners, 12 edge midpoints, 6 face centres;
  contoured parts give the outline corners on faces A and B (ends of the vertical feature edges, i.e. where
  the tangent turns by > 1°) and the midpoints of those vertical edges. Points on the removed side of a
  section plane are dropped.
* **`snapAt`**: nearest candidate of any visible part within 12 logical px of the cursor whose occlusion ray
  (from the point, 0.05 mm off, toward the viewer) hits no part; ties by kind (corner, outline vertex, edge
  midpoint, face centre), then part/candidate order. Otherwise the free surface/cap point under the cursor
  (`Scene::pickHit`), else nothing.
* Two left clicks give a `Measurement` (distance, signed ΔX/ΔY/ΔZ = b − a); a third click starts a new one;
  dragging still orbits/pans; clicks emit no `partClicked`. Esc clears the points, a second Esc leaves the
  mode (`measureModeChanged(false)`). Overlay (QPainter after the GL frame): line (dashed rubber band while
  picking the second point), point dots, snap marker shaped by kind, distance label at the midpoint.
  `measurementChanged()` lets the app show the numbers in its status bar. Never touches the model.

## Resize handles

`setResizeTarget(ResizeTarget{itemId, frame, box, handles})` / `std::nullopt`. Qt-free math in
`fos/viewport/manipulator.hpp`; the widget only displays and requests, never changes the model.

* One handle per `ResizeHandleSpec{axis, negative, value, label}` at the centre of its face of `box`
  (target frame) transformed by `frame` (`handleAnchor`), outward direction `handleDirection`. Drawn as a
  QPainter overlay after the GL frame: a shaded disc (radius 7 px) and a 22 px arrow, constant screen size,
  coloured by axis (X red, Y green, Z blue), enlarged when hovered; always on top (not depth-tested).
* Press on a handle (`handleAt`, 10 px radius) starts a drag. Each mouse position gives the parameter `s` of
  the point on the handle axis closest to the mouse ray (`closestAxisParameter`: closest points of two lines;
  undefined when the axis is seen end-on, then the press orbits as usual). New value =
  `dragValue(start, s0, s, step, minimum)` = start + (s − s0) snapped to `resizeStep()` (default 1 mm) or,
  with Shift held, `resizeCoarseStep()` (10 mm), at least max(step, 1 mm). A dashed ghost box (`ghostBox`:
  the opposite face fixed) and the label "W 912 mm" follow the drag.
* Release emits `resizeRequested(itemId, axis, negative, value)` when the value changed. Esc cancels (no
  signal; the rest of the press is swallowed). Handles are hidden and inactive in measure mode; replacing
  the target cancels a drag. A double click on a handle does nothing.

## Section view

`setSectionPlane(SectionPlane{axis, position mm, flip})` / `std::nullopt` (`fos/viewport/section.hpp`).
`flip = false` keeps `coordinate <= position`, `true` keeps `>=`.

* Faces and edges are clipped in the vertex shaders with `gl_ClipDistance[0]` (the grid is not clipped).
* **Caps**: in the shaded modes the renderer toggles stencil bit 0 for every clipped surface fragment
  (no depth test, both facings), then draws one quad on the plane (covering all parts + 10 mm) in the flat
  cap colour (120, 84, 60) where the parity is odd, i.e. where the plane passes through material. One cap
  colour for all parts; parity assumes parts do not overlap and that the near plane does not cut a part.
  When the framebuffer has no stencil bits, no caps are drawn and back-face culling is turned off so cut
  parts are shown open (documented fallback).
* **Picking/snapping**: parts whose world box is entirely on the removed side are never hit; cut box parts
  are hit at the later of box entry and plane crossing (surface or cap); cut contoured parts are hit at the
  cap when the first mesh hit beyond the plane is a back face, else at that hit.

## Tests

* `fos_viewport_tests` (offscreen Qt platform, no GL): camera presets/projection/matrices/fit/zoom/pan,
  scene flattening and visibility, picking on `fixtures::basicCabinet()`, click vs drag signals;
  `snap_tests.cpp`: measurement math, snap candidates, radius/occlusion/cap snapping, section classification;
  picking with a section plane (removed shelf not picked, cut shelf picked at its cap) and a two-click
  measurement with Esc handling.
* `manipulator_tests.cpp`: anchors/directions of a rotated envelope, closest axis parameter (perpendicular and
  oblique rays, hand-computed; parallel ray refused), axis drag from two rays (800 + 112.4 → 912, Shift → 910,
  the −X handle enlarging outwards, minimum clamp), snapping, ghost box, handle hit test.
* `navigation_tests.cpp` (pivot orbit, animation interpolation, ray/plane, adaptive grid, view cube),
  `tool_tests.cpp` (tool extension point, navigation while a tool is active, hover, view cube clicks, zoom to
  selection), `surface_tests.cpp` (Realistic-mode surface attributes), `shape_mesh_tests.cpp` (contoured-part
  meshes and picking), `rect_golden_tests.cpp` (GPU buffers of rectangular parts unchanged).
* `viewport_gl` (CTest label `gl`, run through `xvfb-run -a` when available): renders the fixture and
  checks pixels (part vs background, highlight colour, hidden part). Each test `GTEST_SKIP`s with the
  reason when no windowing platform / OpenGL 3.3 core context is available. Set
  `FOS_VIEWPORT_SCREENSHOT=/path.png` to save the 1280×800 isometric screenshot.
* `bend_tests.cpp` (bent-part meshes, picking, bounds), `profile_tests.cpp` (profile meshes, square / mitred ends, picking),
  `gl_support_tests.cpp` (OpenGL requirement and probe text).

## Limitations

* Rectangular parts are drawn as finished-size boxes, contoured parts as flat-shaded extrusions (arcs look
  faceted within the chord tolerance): no operations (holes, grooves) or hardware. Edge-band colours and material textures only in
  `Realistic` mode.
* No hidden-line removal in `Wireframe` (all edges are shown; use `HiddenLine`). X-ray blending is
  unsorted (order-dependent tint where faces overlap). The ground shadow is a vertical projection, not lit.
* Hardware and operations (holes, grooves) are not drawn, so there are no show/hide toggles for them.
* Line width is 1 device pixel (wide lines are not available in core profile).
* No GPU-side frustum culling or LOD; all parts are always submitted (one draw call each for faces and
  edges).
* Section caps have one flat colour (not per material) and no hatch; the cap of overlapping parts has
  wrong parity. The GL cap path is not covered by an automated pixel test.
* Measurement snapping has no edge-nearest-point or arc-centre snaps, and contoured parts offer no face
  centres. The measurement is not stored in the project.
* `moc` of Qt 6.4 cannot parse libstdc++'s C++20 concepts, so the target sets
  `AUTOMOC_COMPILER_PREDEFINES OFF` (applies only to moc, not to compilation).
