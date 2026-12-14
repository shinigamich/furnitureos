<!-- SPDX-License-Identifier: AGPL-3.0-only -->
# fos::machining — drilling and machining operations on parts

Geometry of the six machinable faces of a panel, validation of a part's operations, drilling pattern
generators, operation ordering, drilling reports and the exact material region of contoured parts. The
operation data types themselves (`Hole`, `Groove`, `Pocket`, face conventions) live in
`fos/domain/operation.hpp`; this module does not define new conventions. Units: millimetres. Operations are
in the coordinates of the flat part (also for bent panels, ADR-0009).

Depends on `fos::core`, `fos::geometry` and `fos::domain`.

| Header | Contents |
|---|---|
| `fos/machining/face.hpp` | `faceFrame`, `faceFrameInAssembly`, `faceExtents`, `faceToPart` / `partToFace`, `faceToAssembly` / `assemblyToFace`, `holeAxis`, `holeAxisInAssembly`, `effectiveDepth`, `isEdgeFace`, `oppositeFace`, `FaceFrame`, `FaceExtents`, `FaceCoord`, `HoleAxis`, `Range` |
| `fos/machining/validation.hpp` | `validateOperations()` with `ValidationOptions` (stable codes `machining.*`, listed in the header), `holesCollide()`, `contourProblem()`, `signedArea()` |
| `fos/machining/material_region.hpp` | `MaterialRegion`, `shapedMaterialRegion()`, `locateInMaterial`, `distanceToBoundary`, `contoursTouch`, `regionsIntersect`, `classifyFootprint`, `describe(FootprintResult)` |
| `fos/machining/patterns.hpp` | pattern generators `lineOfHoles`, `system32Row`, `rectangularGrid`, `mirroredPairs`, with `HoleSpec`, `System32Row` |
| `fos/machining/ordering.hpp` | `orderOperations()` -> `OperationOrder` / `OperationGroup` (by face, tool kind, tool size), `ToolKind` |
| `fos/machining/report.hpp` | `drillingRows()` (part or model), `drillSummary()` |
| `fos/machining/flip.hpp` | `flippedFaceCoordinates()`, `mirrorOperationsForFace()`, `FlipAxis` (operator view of the second side) |

## Behaviour

* **Faces.** A and B share (u, v) = (local x, local y); B is not mirrored. Edge faces L1, L2, W1, W2 use
  (along the edge, thickness). Depth is measured from the face surface into the material.
* **Validation.** Per part: duplicate ids, invalid sizes, out-of-bounds, too deep, edge distance (warning
  below `minEdgeMaterial`, default 3 mm), edge holes outside or off-centre in the thickness, hole/hole
  collisions, groove and pocket sizes, pocket contour validity and orientation. Collisions between holes
  with the same non-`user` source are ignored by default (for example the housing and bolt hole of a cam
  connector). For a part with a contour outline (ADR-0008) the operations must also lie in the exact
  material (outline minus through cut-outs); footprints may touch the boundary (shrunk by 1e-4 mm).
* **Patterns.** Generators only generate and do not check panel bounds; run `validateOperations` afterwards.
  Ids are `<idPrefix>.<n>` in generation order, so the same input gives the same ids. Invalid input yields an
  empty vector.
* **Ordering.** Operations are grouped by face and tool and sequenced with a nearest-neighbour heuristic
  starting at the face origin; the result is not an optimal tour. `rapidTravel` is the non-cutting travel
  in the face plane without a return move.
* **Flip.** Presentation only: the returned coordinates must never be stored back into a part.

## Limitations

* Collision checking covers hole/hole pairs only (exact for axis-parallel cylinders); grooves and pockets are
  not included.
* Edge-face hole edge distance is checked along u only.
* `domain::Pocket::cornerRadius` is only checked for being non-negative; pocket geometry is validated on the sharp contour.
* Operation ordering is a heuristic and does not model machine kinematics or tool changes beyond grouping.
* Holes are cylinders along the face normal; no angled drilling.
