// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/drawing_request.hpp"

#include "fos/drawings/dxf.hpp"
#include "fos/drawings/overview.hpp"
#include "fos/drawings/svg.hpp"
#include "fos/printing/pdf.hpp"
#include "fos/production/csv.hpp"
#include "fos/production/part_list.hpp"

#include <cmath>

namespace fos::app {

namespace fs = std::filesystem;

namespace {
std::string s(const QString& text) { return text.toStdString(); }

fs::path numbered(const fs::path& path, std::size_t n) {
    fs::path out = path;
    out.replace_filename(path.stem().string() + "-" + std::to_string(n) + path.extension().string());
    return out;
}
} // namespace

drawings::TitleBlockLabels DrawingText::titleLabels() {
    drawings::TitleBlockLabels l;
    l.project = s(tr("Project"));
    l.title = s(tr("Title"));
    l.author = s(tr("Author"));
    l.date = s(tr("Date"));
    l.scale = s(tr("Scale"));
    l.sheet = s(tr("Sheet"));
    return l;
}

std::string DrawingText::overviewTitle() { return s(tr("Project overview")); }

drawings::CalibrationOptions DrawingText::calibration() {
    drawings::CalibrationOptions c;
    c.unit = s(tr("mm"));
    c.noteLines = {s(tr("Print at 100 % (\"actual size\"), without \"fit to page\".")),
                   s(tr("Check with a ruler: the mark above must measure exactly the size stated."))};
    return c;
}

drawings::EskdTitleLabels DrawingText::eskdLabels() {
    drawings::EskdTitleLabels l;
    l.developer = s(tr("Drawn", "ESKD title block: Розроб."));
    l.checker = s(tr("Checked", "ESKD title block: Перев."));
    l.techControl = s(tr("Tech. ctrl", "ESKD title block: Т.контр."));
    l.normControl = s(tr("Std. ctrl", "ESKD title block: Н.контр."));
    l.approver = s(tr("Approved", "ESKD title block: Затв."));
    l.change = s(tr("Rev.", "ESKD title block: Зм."));
    l.changeSheet = s(tr("Sh.", "ESKD title block, change table: Арк."));
    l.document = s(tr("Doc. No.", "ESKD title block: № докум."));
    l.signature = s(tr("Sign.", "ESKD title block: Підп."));
    l.date = s(tr("Date", "ESKD title block: Дата"));
    l.letter = s(tr("Lit.", "ESKD title block: Літ."));
    l.mass = s(tr("Mass", "ESKD title block: Маса"));
    l.scale = s(tr("Scale", "ESKD title block: Масштаб"));
    l.sheet = s(tr("Sheet", "ESKD title block: Аркуш"));
    l.sheets = s(tr("Sheets", "ESKD title block: Аркушів"));
    return l;
}

drawings::PartDrawingLabels DrawingText::partLabels() {
    drawings::PartDrawingLabels l;
    l.material = s(tr("Material"));
    l.finishedSize = s(tr("Finished size"));
    l.cutSize = s(tr("Cut size"));
    l.quantity = s(tr("Qty"));
    l.grain = s(tr("Grain"));
    l.grainAlongLength = s(tr("along length"));
    l.grainAlongWidth = s(tr("along width"));
    l.edgeBand = s(tr("Edge band"));
    l.hole = s(tr("Hole"));
    l.through = s(tr("through"));
    l.deep = s(tr("deep"));
    l.face = s(tr("face"));
    l.unit = s(tr("mm"));
    l.missing = s(tr("not found in the model"));
    l.shapedPart = s(tr("shaped part (routed)"));
    l.outlineSegments = s(tr("outline segments"));
    l.bent = s(tr("Bent"));
    l.bendInner = s(tr("inner"));
    l.bendNeutral = s(tr("neutral"));
    l.bendOuter = s(tr("outer"));
    l.bendInsideFace = s(tr("inside face"));
    l.bendStraights = s(tr("straights"));
    l.bendDevelopedOn = s(tr("developed on"));
    l.bendFlatBlank = s(tr("flat blank shown"));
    return l;
}

std::optional<double> partMassKg(const domain::Model& model, const domain::Part& part) {
    const domain::Assembly* owner = nullptr;
    for (const domain::Assembly& a : model.assemblies)
        if (a.findPart(part.id) != nullptr) {
            owner = &a;
            break;
        }
    const domain::Material* mat = model.findMaterial(part.material);
    if (owner == nullptr || mat == nullptr || !(std::isfinite(mat->density) && mat->density > 0)) return std::nullopt;
    const production::PartList list = production::partList(model, production::Scope{owner->id});
    for (const production::PartRow& row : list.rows)
        if (row.partId == part.id) {
            const double area = row.finishedAreaM2();
            if (!(std::isfinite(area) && area > 0)) return std::nullopt;
            return area * (row.thickness / 1000.0) * mat->density;
        }
    return std::nullopt;
}

bool isPictorial(const DrawingRequest& request) noexcept {
    return request.kind == DrawingRequest::Kind::Isometric || request.kind == DrawingRequest::Kind::Exploded;
}

bool isOverview(const DrawingRequest& request) noexcept { return request.kind == DrawingRequest::Kind::Overview; }

core::Result<drawings::DrawingResult> generateDrawing(const project::Project& project, const project::Resolved& resolved,
                                                      const DrawingRequest& request) {
    drawings::SheetOptions sheet;
    sheet.format = request.format;
    sheet.orientation = request.orientation;
    sheet.labels = DrawingText::titleLabels();
    sheet.calibration = DrawingText::calibration();
    sheet.title.project = project.metadata.name;
    sheet.title.author = project.metadata.author;
    sheet.title.date = request.date;
    sheet.titleStyle = request.titleStyle;
    sheet.eskdLabels = DrawingText::eskdLabels();
    sheet.scale = request.scale ? drawings::ScaleRequest::explicitScale(request.scale->numerator, request.scale->denominator)
                                : drawings::ScaleRequest::fit();
    if (isOverview(request)) {
        drawings::OverviewOptions options;
        options.sheet = sheet;
        options.sheet.title.title = DrawingText::overviewTitle();
        options.isoDirection = request.direction;
        return drawings::generateOverviewDrawing(resolved.model, options);
    }
    if (isPictorial(request)) {
        const domain::AssemblyId assemblyId(request.id);
        if (!resolved.model.findAssembly(assemblyId))
            return core::makeError(core::ErrorCode::NotFound,
                                   "Item '" + request.id + "' has no generated assembly to draw.");
        drawings::PictorialDrawingOptions options;
        options.sheet = sheet; // empty title -> the assembly name
        options.view.kind = request.kind == DrawingRequest::Kind::Exploded ? drawings::PictorialKind::Exploded
                                                                           : drawings::PictorialKind::Isometric;
        options.view.direction = request.direction;
        options.view.explodeFactor = request.explodeFactor;
        options.render.balloons = request.balloons;
        auto pictorial = drawings::generatePictorialDrawing(resolved.model, assemblyId, options);
        if (!pictorial)
            return pictorial.error();
        drawings::DrawingResult result;
        result.sheets.push_back(std::move(pictorial.value().sheet));
        result.diagnostics = std::move(pictorial.value().diagnostics);
        return result;
    }
    if (request.kind == DrawingRequest::Kind::Assembly) {
        drawings::AssemblyDrawingOptions options;
        options.sheet = sheet; // empty title -> the assembly name
        return project::assemblyDrawing(project, resolved, request.id, options);
    }
    drawings::PartDrawingOptions options;
    options.sheet = sheet; // empty title -> the part name
    options.view.labels = DrawingText::partLabels();
    if (request.titleStyle == drawings::TitleBlockStyle::Eskd)
        for (const domain::Assembly& a : resolved.model.assemblies)
            if (const domain::Part* part = a.findPart(domain::PartId(request.id))) {
                if (const auto kg = partMassKg(resolved.model, *part)) options.sheet.eskd.mass = core::formatLength(*kg, 2);
                break;
            }
    return project::partDrawing(project, resolved, request.id, options);
}

core::Result<WrittenFiles> exportDrawingSvg(const drawings::DrawingResult& drawing, const fs::path& path) {
    if (drawing.sheets.empty())
        return core::makeError(core::ErrorCode::InvalidArgument, "The drawing has no sheet to export.");
    drawings::SvgOptions options;
    options.background = "#ffffff";
    WrittenFiles written;
    for (std::size_t i = 0; i < drawing.sheets.size(); ++i) {
        const fs::path file = drawing.sheets.size() == 1 ? path : numbered(path, i + 1);
        if (auto r = production::writeTextFile(file, drawings::toSvg(drawing.sheets[i], options)); !r) return r.error();
        written.push_back(file);
    }
    return written;
}

core::Result<WrittenFiles> exportDrawingDxf(const drawings::DrawingResult& drawing, const fs::path& path) {
    const std::size_t total = drawing.views.size() + drawing.pictorials.size();
    if (total == 0)
        return core::makeError(core::ErrorCode::InvalidArgument, "The drawing has no view to export.");
    WrittenFiles written;
    const auto fileFor = [&](std::size_t i) { return total == 1 ? path : numbered(path, i + 1); };
    for (std::size_t i = 0; i < drawing.views.size(); ++i) {
        const auto& v = drawing.views[i];
        double annotationScale = 1.0;
        if (v.sheetIndex < drawing.sheets.size()) {
            const double f = drawing.sheets[v.sheetIndex].scale.factor();
            if (f > 0) annotationScale = 1.0 / f;
        }
        const fs::path file = fileFor(i);
        const std::string text = drawings::viewToDxf(v.view, v.annotations, {}, annotationScale);
        if (auto r = production::writeTextFile(file, text); !r) return r.error();
        written.push_back(file);
    }
    for (std::size_t k = 0; k < drawing.pictorials.size(); ++k) {
        const auto& p = drawing.pictorials[k];
        drawings::DxfOptions options;
        options.linetypeScale = p.annotationScale;
        const fs::path file = fileFor(drawing.views.size() + k);
        if (auto r = production::writeTextFile(file, drawings::toDxf(p.modelSpace, options)); !r) return r.error();
        written.push_back(file);
    }
    return written;
}

core::Result<void> exportDrawingPdf(const drawings::DrawingResult& drawing, const fs::path& path,
                                    const std::string& title) {
    printing::PdfOptions options;
    options.title = title;
    return printing::exportPdf(drawing.sheets, path, options);
}

} // namespace fos::app
