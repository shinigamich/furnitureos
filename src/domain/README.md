<!-- SPDX-License-Identifier: AGPL-3.0-only -->
# fos::domain — parts, materials, hardware, assemblies, the generated model

The data model every downstream module reads: flat panels with edge bands and machining operations,
bent panels (ADR-0009), profile parts (ADR-0010), hardware definitions and instances, assemblies and the
resolved `Model`. The model is DERIVED data: it is generated from the parametric definitions
(`fos::furniture`) and is not edited directly by downstream modules. Units: millimetres and degrees.

Depends on `fos::core` and `fos::geometry`.

| Header | Contents |
|---|---|
| `fos/domain/ids.hpp` | typed ids: `MaterialId`, `EdgeBandId`, `PartId`, `AssemblyId`, `HardwareId`, `HardwareInstanceId`, `OperationId` |
| `fos/domain/material.hpp` | `Material` (thickness, sheet size, grain, price per sheet / m2, density), `MaterialKind` (incl. `Glass`), `EdgeBand`, `EdgeBandKind`, `Color` |
| `fos/domain/operation.hpp` | `Face` (A, B, L1, L2, W1, W2 with their (u, v) coordinates), `Hole`, `Groove`, `Pocket` (with `cornerRadius`), `Operation` (`source` names the generator) |
| `fos/domain/part.hpp` | `Part` (finished size, edges, grain, placement, operations, optional `shape` and `bend`), `PartShape` (contour outline with cut-outs, ADR-0008), `PartRole`, `EdgeSide`, `GrainDirection`, `isGlassPane()`, `isBoughtIn()` |
| `fos/domain/bend.hpp` | `PartBend` and the bent geometry (ADR-0009, below) |
| `fos/domain/profile.hpp` | `ProfileSection`, `ProfileOutline`, `ProfilePart`, `ProfileEndCut`, validation, section builders, `builtinProfileSections()` (ADR-0010, below) |
| `fos/domain/hardware.hpp` | `HardwareDefinition` (`params` in mm, `dimensionsVerified`), `HardwareInstance` (`length` for linear fittings), `HardwareKind` |
| `fos/domain/model.hpp` | `Assembly` (parts, hardware, profiles), `Model` (libraries and assemblies), `cutSize()`, `cutContour()`, `finishedContour()`, `edgeBandThickness()`, `edgeBlankInset()`, `contourBlankInset()`, `canRotateOnSheet()`, `sheetAlignment()`, `hasShape()`, `isRectangularOutline()` |
| `fos/domain/fixtures.hpp` | `fixtures::basicCabinet()`: hand-specified reference model for tests and examples |

## Rules defined here

* **Finished vs cut size (ADR-0004).** `Part::length` / `width` are FINISHED sizes including edge bands.
  `cutSize()` / `cutContour()` are the only definition of the saw size; nothing else may re-derive it.
  Each banded edge moves in by `EdgeBand::blankInset()` = thickness - `preMillAllowance` (negative = the
  blank is larger than the finished part); raw edges get no allowance.
* **Part frame.** Box [0, L] x [0, W] x [0, T]; edges L1 (y = 0), L2 (y = W), W1 (x = 0), W2 (x = L).
  Assembly frame: X right, Y front to back (front at y = 0), Z up (ADR-0005).
* **Grain.** `canRotateOnSheet()` and `sheetAlignment()` are shared by cutting and production. A grained
  part whose material is missing is not rotatable.
* **Bought-in.** `isBoughtIn()` (currently exactly glass panes, `Part::custom["furniture.glass"] = "true"`)
  is the single rule for parts that are ordered to size and are not cut, nested, banded or machined.
* **Contoured parts (ADR-0008).** A part with a `shape` has an empty `Part::edges`; bands are per outer
  segment (`outerEdges`). Cut-outs are never banded.

## Bent panels (`bend.hpp`, ADR-0009)

`Part::bend` bends a panel along its length in the part frame's X-Z plane: a straight lead-in
(`straightBefore`), one circular arc (`radius` measured on `radiusOn`, `angle` in (0, 180] degrees,
`direction` TowardA / TowardB) and a straight lead-out that takes the rest of the length. The part keeps
its FLAT developed `length` x `width` x `thickness`: cut size, edge bands, machining coordinates, cutting,
nesting and CAM refer to the flat blank. The bent geometry is for consumers that need the real body.

| Function | Purpose |
|---|---|
| `checkBend()`, `isBent()` | validation (errors name the value); a part with an invalid bend is treated as flat |
| `bendInnerRadius`, `bendSurfaceRadius`, `bendArcLength`, `bendSurfaceArcLength`, `bendStraightAfter`, `bendDevelopedLength` | radii and developed lengths per layer (inner, neutral, outer) |
| `bendSectionFrame`, `bendPoint`, `bendVector` | flat-to-bent mapping at developed station s |
| `bentLocalBounds`, `Part::localBounds()` | exact box of the bent body |
| `bendArcSegments`, `bendStations`, `bentPartMesh` | tessellation (outer face within a chord tolerance, at most 512 chords) and the swept display body (`geometry::makeSweptBox`) |
| `describeBend` | short English text for reports |

## Profile parts (`profile.hpp`, ADR-0010)

A `ProfileSection` is a library entry (name, supplier, article, material, finish, `ProfileOutline`,
`stockLength`, `pricePerMetre`; 0 means unknown and is never guessed). A `ProfilePart` is a straight
extrusion of a copy of that outline along X of the profile frame (Y = section u, Z = section v), with a
`ProfileEndCut` per end (square or a mitre of at most `kMaxMitreAngle` = 80 degrees in the Width or Height
plane). `length` is measured between the long points. Profile parts are kept in `Assembly::profiles`,
separate from `Assembly::parts`, so panel consumers never see them; `Model::profileSections` holds the
library.

* Outlines are counter-clockwise line/arc contours (ADR-0008 bulges) with optional holes (tubes);
  `validateProfileOutline`, `validateProfileSection`, `validateProfilePart` check them.
* Builders: `rectangleBarOutline`, `rectangularTubeOutline`, `roundTubeOutline`, `angleOutline`,
  `quarterRoundOutline`, `coveCorniceOutline`.
* `sectionArea`, `sectionBounds`, `endCutSetback`, `profileStartX`, `profileEndX`, `profileShortLength`.
* `builtinProfileSections()`: six GENERIC sections (`prof.generic.bar40x20`, `tube_sq20x2`,
  `tube_round25x2`, `angle30x30x3`, `quarter_round20`, `cornice60`), price 0 (unknown), generic stock
  lengths (6000 mm metal, 2700 mm wood). They are not real products.

## Limitations

* A part cannot have both a `shape` and a `bend` in this version.
* Bends are one arc with straight lead-in and lead-out; maximum angle 180 degrees.
* Profile parts are straight extrusions: no curved profiles, no profile joints or machining operations.
* Mitres do not change `ProfilePart::localBounds()` (the long-point box).
* Hardware definitions carry parameters only; the drilling rules are in `fos::hardware`. Whether a
  definition is verified against a data sheet is the flag `dimensionsVerified`.
