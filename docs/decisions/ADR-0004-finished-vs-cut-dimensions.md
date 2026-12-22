# ADR-0004: Finished versus cut dimensions

* Status: Accepted
* Date: 2026-11-11 (pre-milling allowance added 2026-12-22)

## Context

A panel is cut from sheet material at the saw and then edge-banded. Band thickness adds to the finished size. Designers think in finished (assembled) sizes; the saw needs cut sizes. The two must never be mixed in one field.

## Decision

`domain::Part::length` and `Part::width` are **finished** sizes, including the thickness of applied edge band. The saw (cut) size is derived **only** by `domain::cutSize(part, model)` (see `src/domain/include/fos/domain/model.hpp` and `part.hpp`):

```
cut.length = length - inset(W1) - inset(W2)
cut.width  = width  - inset(L1) - inset(L2)
inset(edge) = band thickness - pre-milling allowance (0 for a raw edge)
```

Edge naming (from `part.hpp`): `L1` is y = 0 and `L2` is y = W; both run along the length, so banding on them narrows the cut **width**. `W1` is x = 0 and `W2` is x = L; both run along the width, so banding on them shortens the cut **length**. A raw edge contributes 0. An edge referencing an edge band missing from the model also contributes 0, and validation reports the missing reference. Thickness is the band thickness from the `EdgeBand` library entry.

Consequences of the convention that other modules must respect:
* Drawings, assembly geometry and collision checks use finished sizes.
* Cut lists, cutting optimisation and CAM nesting use `cutSize()`.
* Edge-face operation coordinates refer to the finished part (`operation.hpp`), so machining positions on banded edges are consistent with the assembled product. Operations on the A/B faces use coordinates in the finished frame; a CAM exporter working on the cut panel must translate by `edgeBlankInset()` on L1/W1 (this translation belongs to `cam`, not to the model). The current programs of rectangular parts take the finished panel as stock and do not translate; routed outlines use `cutContour()`.
* Grain is relative to the part frame; swapping length and width on the sheet is allowed only if `GrainDirection::None`.

## Alternatives considered

* **Store cut size, derive finished size.** Used by some software and common in shops that work from cut lists. Rejected as the primary field because changing band material would silently change the assembled size or require manual recalculation; designers specify finished sizes.
* **Store both and keep in sync.** Rejected: two sources of truth.
* **Per-edge allowance only on the edgebander.** Industry practice (not verified for specific vendors): edgebanders with pre-milling remove a small amount (typically a fraction of a millimetre) from the edge before gluing, and trim flush afterwards. A cut size therefore may need to be `finished - band + preMill` on that edge so that the pre-milled panel reaches finished size. Implemented as an allowance per edge band, see below.

## Pre-milling allowance

Status: implemented. An edgebander with a pre-milling unit removes some board from the edge before it glues the band, so the saw blank must be larger by that amount on every banded edge.

* `domain::EdgeBand::preMillAllowance` (mm, default 0) is a library property of the band, not of the part. The band record is the place where a shop already describes how an edge is treated; bands run without pre-milling keep 0.
* One rule: `EdgeBand::blankInset() = thickness - preMillAllowance`. `cutSize()` and `cutContour()` are built on it and every consumer (cut list, labels, cutting, nesting, contour routing, DXF outline, drawings, quote, validation) takes its sizes from these two. Example: 600 x 400 finished, 2 mm band all round, allowance 0.5: 600 - 2 x 1.5 = 597 by 400 - 2 x 1.5 = 397.
* Raw edges, and edges whose band is missing from the model, get no allowance.
* **The term is not clamped.** An allowance larger than the band thickness is real (0.5 mm milled off for a 0.4 mm band): the blank is then 0.1 mm larger than the finished part on that edge, which is the size that comes out right after milling and gluing. Clamping would make the part too small. Contour routing refuses a blank too small for such an outline.
* Contoured parts: each outline segment is offset by the inset of its own band; arcs keep their centre.
* Negative and non-finite allowances are refused by the file reader, the edit command and the library editor; validation reports them for models built in code and warns above 2 mm (`validation.edge.pre_mill_unusual`).
* Production documents state the allowance when a used band has one; otherwise they are unchanged.
* **File format.** The key `preMillAllowance` is optional and written only when it is not 0, without a new `formatVersion`, like the other optional library fields (`costPerM2`, `density`; policy in `fos/project/file.hpp`). Old files load as 0. An application version from before the allowance keeps the key as unknown data but computes its cut sizes without it: every workstation that prints cut lists for such a project must be up to date.

## Consequences

* Single, testable rule; edge-band changes propagate to cut sizes automatically.
* Shops expecting cut sizes only must read the cut list, not part dimensions; documentation must state this.
* Thickness accuracy of real band (glue line, trimming) is not modelled.

## Revisit when

* Trimming or glue-line allowances are required, or one band is run both with and without pre-milling (today: two band entries).
* Users of imported projects bring cut-size-based data (an importer would convert cut to finished using the rule above).
