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
};

/// Renders sheet `index` with DrawingStudioText::renderOptions().
core::Result<drawings::DraftSheetRender> renderStudioSheet(const drawings::DraftDocument& doc, std::size_t index,
                                                           const domain::Model& model);

/// A new sheet appended to `doc` (id "s<n>", name `name`, A3 landscape), title-block project
/// name, author and date pre-filled from the project metadata and `date`. Returns its index.
std::size_t addSheet(drawings::DraftDocument& doc, const project::Project& project, const std::string& name,
                     const std::string& date);

/// A view of `assemblyIds` (empty = whole model) placed on sheet `sheetIndex` so that its
/// drawn box is centred at `paperCentre`. The id is "v<n>", the label viewLabel(). Fails with
/// the view's problem when it cannot be generated (nothing is added then).
core::Result<std::string> placeView(drawings::DraftDocument& doc, std::size_t sheetIndex, const domain::Model& model,
                                    std::vector<std::string> assemblyIds, drawings::SheetViewKind kind,
                                    drawings::Scale scale, geometry::Vec2 paperCentre);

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
