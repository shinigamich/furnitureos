// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Drawing Studio view-model: the user's own drawing sheets (drawings/drafting.hpp) stored in
/// the project, the undoable command that changes them, rendering with translated title-block
/// captions, view placement, sheet clipboard and file export.
///
/// STORAGE: the DraftDocument is stored as JSON under the payload key kDraftingKey of the
/// project file (project::Project::extra, which the project codec preserves verbatim). The key
/// is written only when the document is not empty, so files without drawing sheets stay byte
/// for byte the same. Every change is ONE project command (setDraftDocumentCommand), so the
/// project undo / redo stack covers all drafting edits.
#include "fos/app/drawing_request.hpp"
#include "fos/drawings/drafting_snap.hpp"
#include "fos/formats/json.hpp"
#include "fos/project/commands.hpp"

#include <QCoreApplication>
#include <QString>

#include <filesystem>
#include <string>
#include <vector>

namespace fos::app {

/// Payload key of the drawing sheets in the project file.
inline constexpr const char* kDraftingKey = "drawingSheets";

/// JSON form (documented in src/app/README.md, "Drawing Studio"). Optional fields are written
/// only when they differ from the defaults.
formats::Json draftToJson(const drawings::DraftDocument& doc);
/// CorruptData naming the JSON path for a malformed document, InvalidArgument from
/// drawings::checkDocument(). Never throws.
/// A typed view scale: "1:10", "2 : 1", also with decimals ("1:2,5"). Anything else gives {0, 1},
/// which the document check refuses with a message.
drawings::Scale parseScale(const QString& text);

core::Result<drawings::DraftDocument> draftFromJson(const formats::Json& json);
/// The project's drawing sheets: an empty document with the default layer when the key is
/// absent; the error of draftFromJson() when it is malformed.
core::Result<drawings::DraftDocument> draftDocument(const project::Project& project);
/// Replaces the stored document (removes the key when `doc.empty()`). Refused
/// (InvalidArgument) when drawings::checkDocument(doc) fails. Affected::settings.
project::Command setDraftDocumentCommand(drawings::DraftDocument doc, project::CommandLabel label);

class DrawingStudioText {
    Q_DECLARE_TR_FUNCTIONS(DrawingStudioText)
public:
    /// Render options with translated title-block captions and notes heading.
    static drawings::DraftRenderOptions renderOptions();
    /// Default caption of a placed view, e.g. "Front 1:10", "Isometric 1:20".
    static QString viewLabel(drawings::SheetViewKind kind, const drawings::Scale& scale);
    static QString kindName(drawings::SheetViewKind kind);
    static QString snapName(drawings::SnapKind kind);
    /// "Run 2" (caption suffix of the view of straight run index 1).
    static QString runName(int runIndex);
};

/// Renders sheet `index` with DrawingStudioText::renderOptions() and the part masses of
/// partMassKg() (ESKD mass column of single-part sheets).
core::Result<drawings::DraftSheetRender> renderStudioSheet(const drawings::DraftDocument& doc, std::size_t index,
                                                           const domain::Model& model);

/// A new sheet appended to `doc` (id "s<n>", name `name`, A3 landscape), title-block project
/// name, author and date pre-filled from the project metadata and `date`. Returns its index.
std::size_t addSheet(drawings::DraftDocument& doc, const project::Project& project, const std::string& name,
                     const std::string& date,
                     drawings::TitleBlockStyle titleStyle = drawings::TitleBlockStyle::Simple);

/// A view of `assemblyIds` (empty = whole model) placed on sheet `sheetIndex` so that its
/// drawn box is centred at `paperCentre`. The id is "v<n>", the label viewLabel(). Fails with
/// the view's problem when it cannot be generated (nothing is added then).
core::Result<std::string> placeView(drawings::DraftDocument& doc, std::size_t sheetIndex, const domain::Model& model,
                                    std::vector<std::string> assemblyIds, drawings::SheetViewKind kind,
                                    drawings::Scale scale, geometry::Vec2 paperCentre, int runIndex = 0);

/// Number of straight runs (drawings::detectRuns) that the items `assemblyIds` (empty = whole
/// model) form; 0 when nothing can be drawn.
std::size_t runCount(const domain::Model& model, const std::vector<std::string>& assemblyIds);

/// placeView() for every view a click places: a project view (ProjectElevation / ProjectPlan)
/// of items that form several straight runs gives ONE VIEW PER RUN (runIndex 0, 1, ...), each
/// captioned with its run ("Project plan 1:20 — Run 2"), stacked top to bottom 12 mm apart
/// with the stack centred at `paperCentre` (no two overlap); every other kind gives one view.
/// Returns the new view ids; nothing is added when one of them cannot be drawn.
core::Result<std::vector<std::string>> placeViews(drawings::DraftDocument& doc, std::size_t sheetIndex,
                                                  const domain::Model& model, std::vector<std::string> assemblyIds,
                                                  drawings::SheetViewKind kind, drawings::Scale scale,
                                                  geometry::Vec2 paperCentre);

/// Which parts "Create part drawings" draws (bCAD filters).
enum class PartDrawingFilter {
    All,      ///< Every part.
    Machined, ///< Parts with at least one operation (hole, groove, pocket).
    Shaped    ///< Contoured parts whose outline is not a plain rectangle (domain::isRectangularOutline).
};

struct PartDrawingSheetsOptions {
    std::vector<std::string> itemIds; ///< Items whose parts are drawn; empty = the whole model.
    PartDrawingFilter filter = PartDrawingFilter::All;
    drawings::PaperFormat format = drawings::PaperFormat::A4;
    drawings::PaperOrientation orientation = drawings::PaperOrientation::Portrait;
    drawings::TitleBlockStyle titleStyle = drawings::TitleBlockStyle::Simple;
    std::string date; ///< Title-block date of the new sheets.
};

/// One distinct part of addPartDrawingSheets().
struct PartDrawingGroup {
    std::string partId;          ///< The part drawn (first member in cut-list order).
    std::string name;            ///< Distinct member names joined with " / ".
    int quantity = 0;            ///< Members among the chosen items.
    std::vector<int> numbers;    ///< Part-list numbers of the members.
};

/// The distinct parts to draw: production::cutList() groups (identical material, thickness,
/// finished and cut size, edge bands per side, grain, machining and outline; name and item do
/// not matter), restricted to the parts of `options.itemIds` and to `options.filter`, in
/// cut-list order. Bought-in parts (glass) are not drawn.
std::vector<PartDrawingGroup> partDrawingGroups(const domain::Model& model, const PartDrawingSheetsOptions& options);

struct PartDrawingSheetsResult {
    std::vector<std::size_t> sheets; ///< Indices of the new sheets.
    std::vector<PartDrawingGroup> groups;
    std::vector<std::string> viewIds; ///< One Part view per group, in group order.
};

/// "Create part drawings": appends sheets (format and title block of `options`, named
/// "<part name>" when a sheet holds one part, otherwise `sheetName` + " <n>") holding one Part
/// view per group of partDrawingGroups() at the largest of 1:1, 1:2, 1:5, 1:10, 1:20 at which
/// the view with its notes fits the drawing area, packed in rows left to right, top to bottom
/// (10 mm apart) with a new sheet when one is full. View caption `viewLabel` with "%1" = the
/// part-list numbers and "%2" = the scale. InvalidArgument when no part passes the filter;
/// the error of a part that cannot be drawn even at 1:20 (nothing is added then).
core::Result<PartDrawingSheetsResult> addPartDrawingSheets(drawings::DraftDocument& doc,
                                                           const project::Project& project,
                                                           const domain::Model& model,
                                                           const PartDrawingSheetsOptions& options,
                                                           const std::string& sheetName, const QString& viewLabel);

/// The entities `ids` of a sheet as clipboard text (JSON, anchors removed: points at their
/// resolved positions in `render`). Empty string when none of the ids exists.
std::string copyEntities(const drawings::DraftSheet& sheet, const drawings::DraftSheetRender& render,
                         const std::vector<std::string>& ids);
/// Appends the clipboard entities to sheet `sheetIndex`, moved by `offset` paper mm, with new
/// ids; layers missing in `doc` fall back to the default layer. Returns the new ids;
/// CorruptData when the text is not drawing clipboard data.
core::Result<std::vector<std::string>> pasteEntities(drawings::DraftDocument& doc, std::size_t sheetIndex,
                                                     const std::string& clipboard, geometry::Vec2 offset);

/// All sheets rendered (diagnostics of each appended to `diagnostics` when not null).
core::Result<std::vector<drawings::Sheet>> renderAllSheets(const drawings::DraftDocument& doc,
                                                           const domain::Model& model,
                                                           core::Diagnostics* diagnostics = nullptr);
/// One SVG per sheet ("<stem>-<n><ext>" when several), exact scale (1 user unit = 1 mm).
core::Result<WrittenFiles> exportStudioSvg(const std::vector<drawings::Sheet>& sheets, const std::filesystem::path& path);
/// One DXF per sheet in paper space at 1:1 (model lengths = paper lengths / view scale).
core::Result<WrittenFiles> exportStudioDxf(const std::vector<drawings::Sheet>& sheets, const std::filesystem::path& path);
/// All sheets as one multi-page vector PDF at exact scale (printing::exportPdf).
core::Result<void> exportStudioPdf(const std::vector<drawings::Sheet>& sheets, const std::filesystem::path& path,
                                   const std::string& title);

} // namespace fos::app
