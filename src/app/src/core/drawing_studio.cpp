// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/drawing_studio.hpp"

#include "fos/drawings/dxf.hpp"
#include "fos/drawings/svg.hpp"
#include "fos/printing/pdf.hpp"
#include "fos/production/csv.hpp"

namespace fos::app {
namespace fs = std::filesystem;

namespace {
// Command labels of the Drawing Studio (translated by commandText(), context CommandText).
[[maybe_unused]] constexpr const char* kLabels[] = {
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Edit drawing sheets"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Add drawing sheet"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Delete drawing sheet"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Move drawing sheet"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change drawing sheet"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Place drawing view"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Move drawing view"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change drawing view"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Delete drawing view"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Add drawing object"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Move drawing objects"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Delete drawing objects"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change drawing objects"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Paste drawing objects"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change drawing layers"),
};

fs::path numbered(const fs::path& path, std::size_t n) {
    fs::path out = path;
    out.replace_filename(path.stem().string() + "-" + std::to_string(n) + path.extension().string());
    return out;
}
} // namespace

core::Result<drawings::DraftDocument> draftDocument(const project::Project& project) {
    const auto it = project.extra.find(kDraftingKey);
    if (it == project.extra.end()) {
        drawings::DraftDocument doc;
        doc.layers.push_back(drawings::defaultLayer());
        return doc;
    }
    return draftFromJson(*it);
}

project::Command setDraftDocumentCommand(drawings::DraftDocument doc, project::CommandLabel label) {
    project::Command c;
    c.label = std::move(label);
    c.apply = [doc = std::move(doc)](project::Project& p) -> core::Result<project::Affected> {
        if (auto r = drawings::checkDocument(doc); !r) return r.error();
        if (doc.empty()) p.extra.erase(kDraftingKey);
        else p.extra[kDraftingKey] = draftToJson(doc);
        project::Affected a;
        a.settings = true;
        return a;
    };
    return c;
}

drawings::DraftRenderOptions DrawingStudioText::renderOptions() {
    drawings::DraftRenderOptions o;
    o.labels = DrawingText::titleLabels();
    o.notesLabel = tr("Notes").toStdString();
    return o;
}

QString DrawingStudioText::kindName(drawings::SheetViewKind kind) {
    using K = drawings::SheetViewKind;
    switch (kind) {
    case K::Front: return tr("Front");
    case K::Back: return tr("Back");
    case K::Left: return tr("Left");
    case K::Right: return tr("Right");
    case K::Top: return tr("Top");
    case K::Bottom: return tr("Bottom");
    case K::Isometric: return tr("Isometric");
    case K::Exploded: return tr("Exploded");
    case K::ProjectElevation: return tr("Project elevation");
    case K::ProjectPlan: return tr("Project plan");
    }
    return {};
}

QString DrawingStudioText::viewLabel(drawings::SheetViewKind kind, const drawings::Scale& scale) {
    return tr("%1 %2").arg(kindName(kind), QString::fromStdString(scale.text()));
}

QString DrawingStudioText::snapName(drawings::SnapKind kind) {
    using K = drawings::SnapKind;
    switch (kind) {
    case K::Endpoint: return tr("Endpoint");
    case K::Midpoint: return tr("Midpoint");
    case K::Center: return tr("Centre");
    case K::Quadrant: return tr("Quadrant");
    case K::Intersection: return tr("Intersection");
    case K::Perpendicular: return tr("Perpendicular");
    }
    return {};
}

core::Result<drawings::DraftSheetRender> renderStudioSheet(const drawings::DraftDocument& doc, std::size_t index,
                                                           const domain::Model& model) {
    return drawings::renderDraftSheet(doc, index, model, DrawingStudioText::renderOptions());
}

std::size_t addSheet(drawings::DraftDocument& doc, const project::Project& project, const std::string& name,
                     const std::string& date) {
    drawings::DraftSheet s;
    s.id = drawings::nextId(doc, "s");
    s.name = name;
    s.title.project = project.metadata.name;
    s.title.drawnBy = project.metadata.author;
    s.title.date = date;
    if (doc.layers.empty()) doc.layers.push_back(drawings::defaultLayer());
    doc.sheets.push_back(std::move(s));
    return doc.sheets.size() - 1;
}

core::Result<std::string> placeView(drawings::DraftDocument& doc, std::size_t sheetIndex, const domain::Model& model,
                                    std::vector<std::string> assemblyIds, drawings::SheetViewKind kind,
                                    drawings::Scale scale, geometry::Vec2 paperCentre) {
    if (sheetIndex >= doc.sheets.size())
        return core::makeError(core::ErrorCode::InvalidArgument, "There is no drawing sheet to place the view on.");
    drawings::SheetView v;
    v.id = drawings::nextId(doc, "v");
    v.assemblyIds = std::move(assemblyIds);
    v.kind = kind;
    v.scale = scale;
    v.label = DrawingStudioText::viewLabel(kind, scale).toStdString();
    // Generate once at origin (0, 0) on a scratch sheet to learn the drawn box, then centre it.
    drawings::DraftDocument probe;
    probe.layers = doc.layers;
    drawings::DraftSheet sheet;
    sheet.id = "probe";
    sheet.format = doc.sheets[sheetIndex].format;
    sheet.orientation = doc.sheets[sheetIndex].orientation;
    sheet.custom = doc.sheets[sheetIndex].custom;
    sheet.views.push_back(v);
    probe.sheets.push_back(sheet);
    auto r = renderStudioSheet(probe, 0, model);
    if (!r) return r.error();
    const drawings::RenderedSheetView& rv = r.value().views.front();
    if (!rv.ok) return core::makeError(core::ErrorCode::InvalidArgument, "The view cannot be drawn: " + rv.problem + ".");
    v.origin = paperCentre - rv.paperBounds.center();
    doc.sheets[sheetIndex].views.push_back(v);
    return v.id;
}

std::string copyEntities(const drawings::DraftSheet& sheet, const drawings::DraftSheetRender& render,
                         const std::vector<std::string>& ids) {
    drawings::DraftDocument clip;
    drawings::DraftSheet s;
    s.id = "clipboard";
    for (const drawings::DraftEntity& e : sheet.entities) {
        if (std::find(ids.begin(), ids.end(), e.id) == ids.end()) continue;
        drawings::DraftEntity copy = e;
        drawings::translateEntity(copy, {0, 0}, render); // detach anchors at their resolved position
        s.entities.push_back(std::move(copy));
    }
    if (s.entities.empty()) return {};
    clip.sheets.push_back(std::move(s));
    formats::Json j = draftToJson(clip);
    j["clipboard"] = "furnitureos.drawing-objects";
    return j.dump();
}

core::Result<std::vector<std::string>> pasteEntities(drawings::DraftDocument& doc, std::size_t sheetIndex,
                                                     const std::string& clipboard, geometry::Vec2 offset) {
    if (sheetIndex >= doc.sheets.size())
        return core::makeError(core::ErrorCode::InvalidArgument, "There is no drawing sheet to paste into.");
    formats::Json j = formats::Json::parse(clipboard, nullptr, false);
    if (j.is_discarded() || !j.is_object() || j.value("clipboard", std::string()) != "furnitureos.drawing-objects")
        return core::makeError(core::ErrorCode::CorruptData, "The clipboard does not contain drawing objects.");
    j.erase("clipboard");
    auto clip = draftFromJson(j);
    if (!clip) return clip.error();
    if (clip.value().sheets.empty())
        return core::makeError(core::ErrorCode::CorruptData, "The clipboard does not contain drawing objects.");
    std::vector<std::string> ids;
    for (drawings::DraftEntity e : clip.value().sheets.front().entities) {
        e.id = drawings::nextId(doc, "e");
        if (drawings::findLayer(doc, e.style.layer) == nullptr) e.style.layer = drawings::kDefaultLayerId;
        for (drawings::DraftPoint* p : drawings::pointsOf(e)) {
            p->paper = p->paper + offset;
            p->anchor.reset();
        }
        ids.push_back(e.id);
        doc.sheets[sheetIndex].entities.push_back(std::move(e));
    }
    return ids;
}

core::Result<std::vector<drawings::Sheet>> renderAllSheets(const drawings::DraftDocument& doc,
                                                           const domain::Model& model, core::Diagnostics* diagnostics) {
    if (doc.sheets.empty())
        return core::makeError(core::ErrorCode::InvalidArgument, "The project has no drawing sheets to export.");
    std::vector<drawings::Sheet> out;
    for (std::size_t i = 0; i < doc.sheets.size(); ++i) {
        auto r = renderStudioSheet(doc, i, model);
        if (!r) return r.error();
        if (diagnostics != nullptr)
            diagnostics->insert(diagnostics->end(), r.value().diagnostics.begin(), r.value().diagnostics.end());
        out.push_back(std::move(r.value().sheet));
    }
    return out;
}

core::Result<WrittenFiles> exportStudioSvg(const std::vector<drawings::Sheet>& sheets, const fs::path& path) {
    drawings::SvgOptions options;
    options.background = "#ffffff";
    WrittenFiles written;
    for (std::size_t i = 0; i < sheets.size(); ++i) {
        const fs::path file = sheets.size() == 1 ? path : numbered(path, i + 1);
        if (auto r = production::writeTextFile(file, drawings::toSvg(sheets[i], options)); !r) return r.error();
        written.push_back(file);
    }
    return written;
}

core::Result<WrittenFiles> exportStudioDxf(const std::vector<drawings::Sheet>& sheets, const fs::path& path) {
    WrittenFiles written;
    for (std::size_t i = 0; i < sheets.size(); ++i) {
        const fs::path file = sheets.size() == 1 ? path : numbered(path, i + 1);
        if (auto r = production::writeTextFile(file, drawings::toDxf(sheets[i].primitives)); !r) return r.error();
        written.push_back(file);
    }
    return written;
}

core::Result<void> exportStudioPdf(const std::vector<drawings::Sheet>& sheets, const fs::path& path,
                                   const std::string& title) {
    printing::PdfOptions options;
    options.title = title;
    return printing::exportPdf(sheets, path, options);
}

} // namespace fos::app
