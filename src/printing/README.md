<!-- SPDX-License-Identifier: AGPL-3.0-only -->
# fos::printing — PDF and printer output at exact scale

Paints `drawings::Sheet` objects with `QPainter` to a raster preview, a vector PDF or a printer. The
geometry is identical to `drawings::toSvg()`: 1 sheet unit = 1 mm, sheet origin bottom-left with Y up, line
weights and dash patterns in mm. Print planning (scale, tiling, warnings) is a pure function without Qt;
nothing is ever scaled silently. Needs a `QGuiApplication` (fonts) for painting, PDF and printing.

Depends on `fos::core`, `fos::drawings`, Qt6 Gui and Qt6 PrintSupport.

| Header | Contents |
|---|---|
| `fos/printing/print_plan.hpp` | `planPrint()`, `PrintMode` (`ExactScale`, `FitToPage`), `PrintPlanOptions`, `PrinterPageInfo` (+ `rotated()`), `PrintPlan`, `PrintPage`, `PlanMark`, `PlanText`, `RectMm`, `formatScaleStamp()` |
| `fos/printing/paint.hpp` | `paintSheet()`, `PaintOptions` (font, colour, background, `unitsPerMm`, antialiasing), `renderPreview()` (raster, at most `kMaxPreviewSidePx` = 16384 px per side) |
| `fos/printing/pdf.hpp` | `exportPdf()`, `PdfOptions` (title, creator, `resolutionDpi` 72 to 9600, default 1200) |
| `fos/printing/print.hpp` | `printSheets()`, `PrintOptions`, `printerPageInfo()`, `paintPlanPage()`, `renderPlanPagePreview()` |

## Behaviour

* **PDF.** One page per sheet, page size equal to the sheet size, zero margins, painted 1:1; lines are
  vector paths and text is real text with embedded fonts. Qt writes the `/MediaBox` in whole points, so
  the page box can differ from the sheet by up to 0.5 pt (0.18 mm); the content scale is unaffected.
* **Plan.** Paper coordinates are mm with the origin at the top-left of the oriented paper, Y down.
  * `ExactScale`: factor 1; the sheet is centred and shifted by the smallest amount that brings all drawn
    content into the printable area (`printing.shifted`). Content larger than the area is a
    `ConstraintViolation`, or with `allowTiling` split into overlapping tiles (`tileOverlap`, `tileMargin`,
    crop and registration marks, labels `{row}/{col}`).
  * `FitToPage`: uniform scale to the printable area (minus `stampStrip`), limited to 1 unless
    `allowEnlarge`; a visible "Scaled to ... %" stamp whenever the factor differs from 1.
  * `allowRotatePaper` lets the planner turn the paper by 90 degrees when that is better.
* **Printer.** `printSheets()` plans all sheets before printing; if one plan fails nothing is sent. With
  `matchPaperToSheet` it asks the printer for the sheet's paper size and keeps the configured paper when
  refused. `executedPlans` returns the plans with their warnings.
* **Warning codes** in `PrintPlan::warnings`: `printing.printable_smaller`, `printing.shifted`,
  `printing.tiled`, `printing.tiling.no_marks`, `printing.tiling.no_labels`, `printing.calibration.split`,
  `printing.scaled`, `printing.paper_rotated`, `printing.calibration.present`,
  `printing.calibration.absent`, `printing.driver_scaling`. The last one and one of the two calibration
  codes are always present.

## Limitations

* The application cannot detect scaling applied by the printer driver. The sheet's 100 mm calibration mark
  (`printing.calibration.*`) is the check: measure it with a ruler after printing.
* Glyph shapes and advance widths depend on the installed font; positions, sizes and anchors do not.
* Text extents used for content bounds are the estimate of the `drawings` module.
* Tiles show the whole sheet, not only its content, starting at the sheet's top-left corner.
* Tests need their own `main()` with a `QGuiApplication` (target `fos_printing_tests`).
