<!-- SPDX-License-Identifier: AGPL-3.0-only -->
# 4. Materials, edge bands, hardware and the library editor

Every project carries its own **libraries**: materials (boards, glass), edge bands and hardware. Cabinets refer to
library entries by id. A new project starts with **generic placeholder entries**: no manufacturer, cost 0 (=
unknown), example sizes. Replace them with your real stock before quoting or producing.

## Opening the library editor

**Project ▸ Libraries…** opens the **Project libraries** window with four tabs: **Materials**, **Edge bands**,
**Hardware**, **Profiles** (profile sections, see [chapter 2](02-templates.md#profile-sections-in-the-library)). The list shows every entry; the tooltip "Used by" names the items that use it.

Buttons: **New**, **Duplicate** (creates `<id>-copy`), **Delete**, **Apply**. Every applied change is one undo step
in the main window. Invalid values are refused with the reason.

## Materials

1. **Materials** tab ▸ **New** (or **Duplicate** an existing board).
2. Fill in: **Id**, **Name**, **Manufacturer**, **Code**, **Supplier**, **Kind**, **Thickness**, **Sheet length**,
   **Sheet width**, **Grain** (visible grain along the sheet length), **Colour**, **Available**.
3. Prices: **Cost per sheet** and/or **Cost per m²** (0 = unknown). The quote uses cost per m² when boards are priced
   by area, and cost per sheet when it uses the cutting plans ([chapter 9](09-quotes.md)).
4. **Density** (kg/m³, 0 = unknown): needed for package weights in the packing list. Weights are never estimated.
5. **Apply**.

To use the material: select the cabinet ▸ **Construction** tab ▸ **Materials**, or a part ▸ **Override for this
part**.

## Edge bands

Fields: **Id**, **Name**, **Manufacturer**, **Code**, **Kind**, **Thickness** (added to the panel edge; the cut size
is reduced by it), **Tape width** (must cover the board thickness), **Pre-milling allowance**, **Colour**, **Cost per
metre**.

### Pre-milling allowance

If your edgebander mills the edge before gluing, enter how much board it removes from **one** edge, for example
0.5 mm. The saw blank is then made larger by that amount on every edge with this band:

cut size = finished size − band thickness + allowance, on each banded edge.

Example: a finished panel of 600 × 400 mm with a 2 mm band all round and an allowance of 0.5 mm is cut to
597 × 397 mm (without the allowance: 596 × 396 mm).

* 0 (the default) means no pre-milling. Edges without a band never get the allowance.
* The allowance may be larger than the band: with a 0.4 mm band and 0.5 mm of milling the blank is 0.1 mm larger than
  the finished panel on each banded edge. That is correct.
* A value above 2 mm is accepted, but the project check warns about it. Negative values are refused.
* If the same band is also applied without pre-milling (by hand, or on another machine), **Duplicate** it and set 0 in
  the copy.

> **Before cutting a job:** enter the depth actually set on your machine, then cut, band and measure one test panel.

## Hardware

Fields you can change: **Id**, **Name**, **Manufacturer**, **Code**, **Unit cost**.

* **Kind and drilling geometry come from the built-in catalogue and are not edited here.** To add a fitting,
  **Duplicate** a definition of the same kind and rename it.
* **Dimensions** shows whether the entry is "Verified against the manufacturer's data sheet" or "Not verified
  (generic or unchecked dimensions)". All built-in fittings are **not verified**.

> **Safety:** generic hinges, slides, lift mechanisms, sliding tracks, hangers, rails and legs have drilling
> positions that are *not* taken from any manufacturer. Before drilling, check every position against the real
> fitting's data sheet ([chapter 13](13-limitations-and-safety.md)).

## Moving libraries between projects

* **Library ▸ Export library file…** saves all entries as a `.foslib` file.
* **Library ▸ Import library file…** reads a `.foslib`. When an entry with the same id but other data exists, choose
  **Keep existing**, **Replace existing** (changes every item that uses it) or **Add as copies** (new ids
  `<id>-imported`). The import is one undo step.

Tip: set up one "workshop" project with your real boards, bands and prices, export it once, and import that file
into every new project.

## Notes

Delete is refused while an entry is in use. Library names are data and are not translated.
