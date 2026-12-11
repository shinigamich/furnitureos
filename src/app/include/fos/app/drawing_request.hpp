// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Drawings workspace view-model: which drawing with which sheet options, and file export.
/// Drawing geometry comes from project::assemblyDrawing / partDrawing and, for the pictorial
/// (isometric / exploded isometric) views, drawings::generatePictorialDrawing.
#include "fos/core/result.hpp"
#include "fos/drawings/pictorial.hpp"
#include "fos/project/outputs.hpp"

#include <QCoreApplication>
#include <QString>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace fos::app {

struct DrawingRequest {
    /// Isometric / Exploded: one pictorial sheet of the item's assembly (drawings/pictorial.hpp);
    /// hidden lines omitted, no dimensions, no stored annotation edits.
    /// Overview: the project overview (drawings/overview.hpp): elevation and plan of every straight
    /// run with dimension chains plus a dimensioned isometric of all items, arranged on one or more
    /// sheets; `id` is unused, `direction` selects the isometric direction, `balloons` is ignored.
    /// SVG, PDF and DXF export (DXF: one file per elevation / plan and one for the isometric).
    enum class Kind { Assembly, Part, Isometric, Exploded, Overview };
    Kind kind = Kind::Assembly;
    std::string id; ///< Item id (Assembly, Isometric, Exploded) or part id (Part).
    drawings::PaperFormat format = drawings::PaperFormat::A3;
    drawings::PaperOrientation orientation = drawings::PaperOrientation::Landscape;
    /// nullopt = largest standard scale that fits (fit to page); otherwise exactly this scale.
    std::optional<drawings::Scale> scale;
    std::string date; ///< Title-block date (ISO yyyy-mm-dd), supplied by the caller.
    // --- pictorial views only (Isometric / Exploded) ---
    drawings::IsoDirection direction = drawings::IsoDirection::FrontLeft;
    /// Exploded only: drawings::PictorialViewOptions::explodeFactor (the engine requires [1, 10]).
    double explodeFactor = 1.5;
    /// Part-list balloons (numbers as in the part list, firstPartListNumber()).
    bool balloons = true;
    /// Frame and title block of every sheet. Eskd fills the ESKD columns automatically: name
    /// (item / part name), designation (project name), developer (author, date), scale, sheet n
    /// of N; for a part drawing also material and mass (partMassKg(), empty when unknown).
    drawings::TitleBlockStyle titleStyle = drawings::TitleBlockStyle::Simple;
};

/// True for Kind::Isometric and Kind::Exploded.
bool isPictorial(const DrawingRequest& request) noexcept;
/// True for Kind::Overview.
bool isOverview(const DrawingRequest& request) noexcept;

class DrawingText {
    Q_DECLARE_TR_FUNCTIONS(DrawingText)
public:
    /// Title-block captions in the UI language.
    static drawings::TitleBlockLabels titleLabels();
    /// Title of the project overview sheets.
    static std::string overviewTitle();
    /// Calibration-mark unit and note lines in the UI language.
    static drawings::CalibrationOptions calibration();
    /// ESKD title-block captions in the UI language (Розроб., Перев., Т.контр., ...).
    static drawings::EskdTitleLabels eskdLabels();
    /// Words of the part drawing notes in the UI language.
    static drawings::PartDrawingLabels partLabels();
};

/// Mass of one part in kg for the ESKD mass column: finished area x thickness x material
/// density, the formula of the packing list (production::PartRow::finishedAreaM2(); exact
/// outline area for contoured parts). nullopt when the part is not in the model, its material
/// is missing or has no density (0 = unknown), or the area cannot be computed; never estimated.
std::optional<double> partMassKg(const domain::Model& model, const domain::Part& part);

/// Generates the requested drawing with translated title block and calibration note; title
/// data: project name and author from the metadata, title = item / part name. A pictorial
/// request gives one sheet with no `views` (DXF export is not available for it) and the
/// pictorial diagnostics (e.g. drawings.pictorial.overlap, balloon_hidden); NotFound when the
/// item has no generated assembly.
core::Result<drawings::DrawingResult> generateDrawing(const project::Project& project,
                                                      const project::Resolved& resolved,
                                                      const DrawingRequest& request);

/// Files written by an export.
using WrittenFiles = std::vector<std::filesystem::path>;

/// One SVG per sheet (drawings::toSvg, white page): `path` for a single sheet, otherwise
/// "<stem>-<n><ext>" (n = 1, 2, ...).
core::Result<WrittenFiles> exportDrawingSvg(const drawings::DrawingResult& drawing, const std::filesystem::path& path);
/// One DXF per generated view (drawings::viewToDxf: model space 1:1, mm; annotation sizes
/// multiplied by the inverse of the sheet scale so they keep their paper size relative to
/// the geometry), then one per isometric view of an overview (its model-space primitives):
/// `path` for a single file, otherwise "<stem>-<index><ext>" (1, 2, ...).
core::Result<WrittenFiles> exportDrawingDxf(const drawings::DrawingResult& drawing, const std::filesystem::path& path);
/// All sheets as a multi-page vector PDF at exact scale (printing::exportPdf).
core::Result<void> exportDrawingPdf(const drawings::DrawingResult& drawing, const std::filesystem::path& path,
                                    const std::string& title);

} // namespace fos::app
