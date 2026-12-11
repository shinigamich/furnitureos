# ADR-0010: Profile parts (extruded sections)

Status: Accepted (2026-12-10)
Extends: ADR-0002 (geometry kernel), ADR-0005 (coordinate systems), ADR-0008 (contour representation)

## Context

Every part of the model is a flat panel cut from sheet material. Furniture also uses LINEAR parts
that are bought as bars and cut to length: cornices and crown mouldings, plinth (skirting)
profiles, aluminium frame profiles, handle profiles, wardrobe rails, square or round tube posts and
legs, glazing beads, edge trims. Furniture CAD programs used by small workshops (bCAD's
"Профиль" with its "Сортамент" section bank and "Раскрой профилей") treat them as a 2D cross
section swept along a length, with a bill in running metres and a 1D cutting plan from stock
bars. FurnitureOS already had a 1D cutting optimiser (`fos::linear`) but nothing in the model that
could describe such a part.

## Decision

1. **Section library.** A `domain::ProfileSection` is a named cross section: an outer contour and
   optional holes (tubes) in the line/arc bulge representation of ADR-0008, plus material and
   finish texts, a price per metre and a stock (bar) length for buying and cutting (0 = unknown;
   never guessed). Sections live in the project libraries (`furniture::Libraries::profileSections`),
   in `.foslib` files and in the model (`domain::Model::profileSections`). Built-in sections
   (rectangle bar, square tube, round tube, L angle, quarter round, simple cove cornice) are
   GENERIC shapes made by parametric builders (`domain::*Section`), marked
   `custom["origin"] = "generic"`, unpriced; they are copied into a project only when used.
   User sections come from the same builders with own parameters or from a DXF outline (the
   existing DXF loop reader and `formats::importPanelShape`: largest loop = outer, loops inside =
   holes).
2. **Section frame.** The section is drawn in its own (u, v) plane, mm. Its base point is the
   origin (0, 0); built-ins and DXF imports put the minimum corner of the section's bounding box
   there. The outer contour is counter-clockwise, holes lie strictly inside it and are disjoint.
3. **Profile part.** `domain::ProfilePart` is a straight extrusion of a section copy along its own
   X axis: PROFILE FRAME X = along the length, Y = section u, Z = section v (right-handed, as the
   part frame of ADR-0005). It occupies `[0, length] x bounds(section)`; `placement` maps it into
   the assembly frame (any proper rotation). Profile parts are a SEPARATE list
   (`domain::Assembly::profiles`), not `domain::Part`s: every panel consumer (cut lists, sheet
   cutting, nesting, edge banding, CAM, labels) keeps ignoring them, and each profile consumer is
   written explicitly. The model copies the section geometry into the part (derived data, like a
   part's shape) so that geometry consumers need no library lookup; price, stock and names are
   looked up by `section` id.
4. **End cuts.** Each end is square or a mitre: a cut plane tilted by a signed angle
   (|angle| <= 80 degrees) about the section's v axis (`MitrePlane::Width`, the cut runs across u)
   or about its u axis (`MitrePlane::Height`, across v). `length` is the LONG-POINT length (the
   longest edge, what is marked on the bar before cutting). A positive angle puts the long point on
   the minimum side of the section (u = umin or v = vmin), a negative angle on the maximum side.
   For an end at x = 0 the cut surface is x = tan|a| * d(s), for the end at x = length it is
   x = length - tan|a| * d(s), where d(s) is the distance of the section point from the
   long-point side. Example: a 40 mm wide frame piece, 500 mm long, mitred +45 degrees at both
   ends has a 420 mm short edge. The extrusion must stay positive everywhere (short-point length
   > 0), which `validateProfilePart` checks.
5. **Project.** A free profile is a third kind of project item (`project::ProfileItem`: section,
   length, end cuts, placement; item type `"profile"`), so the existing free-modelling tools
   (move, rotate, copy, array, delete, groups, clipboard) work on it through the item placement.
   It resolves to an assembly with one profile part. Cabinets do not generate profiles yet.
6. **Consumers.**
   * Viewport: triangle mesh of the extrusion (section tessellated at 0.2 mm, end faces planar
     polygons with holes, mitres exact at the tessellated vertices); picking and bounds from it.
   * Drawings: profiles appear in assembly views as their projected outline: the section outline
     in an end view, rectangular bands (long-point outline with the mitre lines) in side views;
     other directions are drawn as the projected bounding box with an Info diagnostic
     (`drawings.profile.approximate`).
   * Production: a profile bill (per profile: section, material, length, end cuts, quantity;
     totals per section in metres, cost per metre when priced), CSV, job pack section; a linear
     cutting job per section (pieces = long-point lengths, stock = the section's stock length,
     kerf / trims from the profile cutting settings) optimised and validated by `fos::linear`;
     quotes price sections per metre and flag unpriced ones (never invented).
   * Validation: profile interference with panels and other profiles by bounding boxes
     (`validation.profile.interference`, Warning, documented as a bounding-box test).
7. **Persistence.** New keys are written only when present: `libraries.profileSections`,
   `profileSections` / `assemblies[].profiles` in models, `profileSections` in `.foslib`, items of
   type `"profile"`. Files without profiles are byte-for-byte unchanged and `formatVersion` stays
   1 (an older reader refuses a file with profiles with a clear message instead of misreading it).

## Alternatives considered

* **A profile as a `domain::Part` with an optional extrusion field.** One list for all parts, but
  every panel consumer (cut lists, sheet cutting, nesting, edge banding, labels, CAM) would have to
  exclude profiles explicitly; a forgotten consumer silently treats a cornice as a sheet panel.
  Rejected in favour of a separate list.
* **Profiles as linear hardware (`HardwareInstance::length`).** Already used for wardrobe rails and
  tracks; no cross section, no geometry, no mitres, no drawings. Kept for fittings bought by the
  piece; profiles are geometry.
* **Swept sections along curves.** Needed for bent mouldings; not in this version (straight
  extrusion only).

## Consequences

* Section geometry reuses the contour kernel; areas and bounds are exact.
* Panel consumers are untouched; profile consumers are explicit and tested.
* The linear cutting plan uses the long-point length per piece; mitre pairs that could share one
  saw cut are not nested against each other (conservative).

## Revisit when

* Cabinets should generate profiles (cornices, plinth profiles, frame fronts from aluminium).
* Swept (curved) profiles, profile notches / drilling, or exact hidden-line drawings of profiles
  are needed.
