# ADR-0009: Bent panels

Status: Accepted (2026-12-10)
Extends: ADR-0004 (finished vs cut dimensions), ADR-0005 (coordinate systems), ADR-0008 (contoured parts)

## Context

Panel furniture CAD knows three panel kinds: rectangular, shaped (contour) and BENT: a panel whose
length follows a curve, for radius doors and fronts, rounded cabinet ends, curved plinths and fascias.
Such a panel is cut flat from bendable board (flexible MDF / plywood) or from ordinary board that is
kerfed on its inner face, machined flat, and then bent over a former in the workshop. FurnitureOS had
rectangular and contoured parts (ADR-0008) but no way to describe a bend: the 3D view, drawings and
interference checks showed a flat panel, and production documents did not tell the workshop that the
blank is to be bent.

## Decision

1. **Flat data stays authoritative.** A part keeps its FLAT (developed) `length x width x thickness`.
   Cut size (ADR-0004), edge bands, materials, machining coordinates (ADR-0005 faces of the flat part),
   cutting, nesting and CAM are unchanged and refer to the flat blank, which is how the blank is made.
2. **Representation.** `Part::bend` is an optional `PartBend` (`fos/domain/bend.hpp`): the panel's
   length direction follows, in the part frame's X-Z plane, a straight lead-in of `straightBefore`
   along +X from x = 0, ONE circular arc of `angle` degrees (0 < angle <= 180) and a straight
   lead-out that takes the rest of the length. `radius` is measured on the stated surface
   (`radiusOn`: inner, neutral or outer); `direction` says which face (A or B) becomes the inner,
   concave side. `developedOn` (inner, neutral or outer; default neutral) names the layer whose
   length equals `Part::length`, so the developed arc length is
   `angle_rad * R(developedOn)` with `R(inner) = R_i`, `R(neutral) = R_i + T/2`, `R(outer) = R_i + T`.
   The lead-out is derived: `L - straightBefore - arc` (must be >= 0). Only the single-arc path is
   supported; a general line/arc path is a later extension of the same struct.
3. **Bent geometry is a rigid map of cross-sections.** The flat section at developed station `s`
   maps rigidly onto the bent panel (`bendSectionFrame()`), so every flat point (s, y, z) — and with it
   every hole or groove of the flat part — has one exact bent position (`bendPoint()`).
   `Part::localBounds()` returns the exact bounds of the bent body (straights and arcs), so snapping,
   bounding boxes, plan footprints and coarse collision boxes use the real space the panel occupies.
4. **Consumers.** Display meshes are tessellated along the arc with smooth normals; drawings draw the
   tessellated bent body in assembly views and the flat developed blank (with a bend note) in the
   part drawing; interference uses one oriented box per tessellated piece; production documents mark
   bent parts and list the bend; CAM and nesting machine the flat blank and warn that bending is a
   manual step; validation adds a GENERIC minimum-radius heuristic (inner radius below 8 x thickness),
   clearly labelled as a heuristic, not material data.
5. **Persistence.** `"bend"` is written (model codec and `.fosp` panel items) only when present;
   files without it load unchanged and byte-identical round trips are unaffected.
6. **Scope.** Bent panels are free panel items (and model parts read from files). A bent part cannot
   also carry a contour (`shape`) in this version; cabinet part slots are not bent.

## Alternatives considered

* **Store the bent body as a free-form solid.** Loses the flat blank that every manufacturing step
  needs; rejected.
* **Make the developed length derived from radius/angle/straights.** Would break the invariant that
  `Part::length` is the blank length that cut lists and the parametric `length` parameter control.
  The lead-out is derived instead, and the app recomputes the length when the user edits straights.
* **General line/arc path now.** More expressive (S-curves, two radii), but every consumer and the UI
  would grow considerably; the single arc with straights covers radius doors, rounded ends and
  curved fronts and is the basis for a later path.

## Consequences

* `Part::localBounds()` is no longer always `[0,L]x[0,W]x[0,T]`; code that needs the flat blank uses
  `length/width/thickness` directly (it already does).
* Hidden-line removal of bent panels in drawings is approximate (tessellated), stated as a diagnostic
  (`drawings.hlr.bent_approximate`, `drawings.pictorial.bent_approximate`): a bent panel is hidden by
  other panels but hides nothing in orthographic views, is not cut by section planes, and occludes as
  its bent bounding box in the isometric view.
* Machining operations are kept and drawn in flat coordinates (part drawing, CAM); the 3D view and
  assembly drawings do not show holes or grooves on the bent body.
* The photo-render module meshes bent panels with flat-shaded triangles (chord tolerance as for
  contoured parts); the interactive viewport uses smooth normals.

## Revisit when

S-shaped or multi-radius bends, bent contoured panels, or bent cabinet parts are needed.
