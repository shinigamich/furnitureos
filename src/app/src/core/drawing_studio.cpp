// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/drawing_studio.hpp"
#include "fos/app/parameter_rows.hpp"

#include "fos/drawings/dxf.hpp"
#include "fos/drawings/overview.hpp"
#include "fos/drawings/svg.hpp"
#include "fos/printing/pdf.hpp"
#include "fos/production/csv.hpp"
#include "fos/production/cut_list.hpp"

#include <algorithm>
#include <map>
#include <set>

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
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Offset drawing object"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Trim drawing object"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Extend drawing object"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Fillet drawing lines"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Chamfer drawing lines"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Explode drawing objects"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Add ordinate dimensions"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Add level mark"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Change level marks"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Create part drawings"),
};

/// Renders `view` alone on a scratch sheet with the paper and title block of `like`; fails when
/// the view cannot be drawn.
core::Result<drawings::DraftSheetRender> probeView(const drawings::DraftDocument& doc, const drawings::DraftSheet& like,
                                                   const drawings::SheetView& view, const domain::Model& model) {
    drawings::DraftDocument probe;
    probe.layers = doc.layers;
    drawings::DraftSheet sheet;
    sheet.id = "probe";
    sheet.format = like.format;
    sheet.orientation = like.orientation;
    sheet.custom = like.custom;
    sheet.titleStyle = like.titleStyle;
    sheet.views.push_back(view);
    probe.sheets.push_back(std::move(sheet));
    auto r = renderStudioSheet(probe, 0, model);
    if (!r) return r.error();
    const drawings::RenderedSheetView& rv = r.value().views.front();
    if (!rv.ok) return core::makeError(core::ErrorCode::InvalidArgument, "The view cannot be drawn: " + rv.problem + ".");
    return r;
}

fs::path numbered(const fs::path& path, std::size_t n) {
    fs::path out = path;
    out.replace_filename(path.stem().string() + "-" + std::to_string(n) + path.extension().string());
    return out;
}
} // namespace

drawings::Scale parseScale(const QString& text) {
    const QStringList parts = text.split(QLatin1Char(':'));
    if (parts.size() != 2) return {0, 1};
    const auto n = parsePlainNumber(parts[0]), m = parsePlainNumber(parts[1]);
    return n && m && *n > 0 && *m > 0 ? drawings::Scale{*n, *m} : drawings::Scale{0, 1};
}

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
    o.eskdLabels = DrawingText::eskdLabels();
    o.partLabels = DrawingText::partLabels();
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
    case K::Part: return tr("Part drawing");
    }
    return {};
}

QString DrawingStudioText::runName(int runIndex) { return tr("Run %1").arg(runIndex + 1); }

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
    drawings::DraftRenderOptions options = DrawingStudioText::renderOptions();
    options.partMassKg = [&model](const domain::Part& part) { return partMassKg(model, part); };
    return drawings::renderDraftSheet(doc, index, model, options);
}

std::size_t addSheet(drawings::DraftDocument& doc, const project::Project& project, const std::string& name,
                     const std::string& date, drawings::TitleBlockStyle titleStyle) {
    drawings::DraftSheet s;
    s.id = drawings::nextId(doc, "s");
    s.name = name;
    s.titleStyle = titleStyle;
    s.title.project = project.metadata.name;
    s.title.drawnBy = project.metadata.author;
    s.title.date = date;
    if (doc.layers.empty()) doc.layers.push_back(drawings::defaultLayer());
    doc.sheets.push_back(std::move(s));
    return doc.sheets.size() - 1;
}

core::Result<std::string> placeView(drawings::DraftDocument& doc, std::size_t sheetIndex, const domain::Model& model,
                                    std::vector<std::string> assemblyIds, drawings::SheetViewKind kind,
                                    drawings::Scale scale, geometry::Vec2 paperCentre, int runIndex) {
    if (sheetIndex >= doc.sheets.size())
        return core::makeError(core::ErrorCode::InvalidArgument, "There is no drawing sheet to place the view on.");
    drawings::SheetView v;
    v.id = drawings::nextId(doc, "v");
    v.assemblyIds = std::move(assemblyIds);
    v.kind = kind;
    v.scale = scale;
    v.runIndex = runIndex;
    v.label = DrawingStudioText::viewLabel(kind, scale).toStdString();
    // Generate once at origin (0, 0) on a scratch sheet to learn the drawn box, then centre it.
    auto r = probeView(doc, doc.sheets[sheetIndex], v, model);
    if (!r) return r.error();
    v.origin = paperCentre - r.value().views.front().paperBounds.center();
    doc.sheets[sheetIndex].views.push_back(v);
    return v.id;
}

std::size_t runCount(const domain::Model& model, const std::vector<std::string>& assemblyIds) {
    drawings::OverviewOptions oo;
    oo.assemblyIds = assemblyIds;
    return drawings::detectRuns(model, oo).size();
}

core::Result<std::vector<std::string>> placeViews(drawings::DraftDocument& doc, std::size_t sheetIndex,
                                                  const domain::Model& model, std::vector<std::string> assemblyIds,
                                                  drawings::SheetViewKind kind, drawings::Scale scale,
                                                  geometry::Vec2 paperCentre) {
    const std::size_t runs = drawings::isProjectView(kind) ? runCount(model, assemblyIds) : 0;
    if (runs <= 1) {
        auto id = placeView(doc, sheetIndex, model, std::move(assemblyIds), kind, scale, paperCentre);
        if (!id) return id.error();
        return std::vector<std::string>{id.value()};
    }
    drawings::DraftDocument d = doc;
    std::vector<std::string> ids;
    std::vector<drawings::Rect2> boxes; // paper box of each view placed with its centre at (0, 0)
    for (std::size_t i = 0; i < runs; ++i) {
        const int run = static_cast<int>(i);
        auto id = placeView(d, sheetIndex, model, assemblyIds, kind, scale, {0, 0}, run);
        if (!id) return id.error();
        drawings::SheetView* v = drawings::findView(d.sheets[sheetIndex], id.value());
        v->label = (DrawingStudioText::viewLabel(kind, scale) + QStringLiteral(" \u2014 ") +
                    DrawingStudioText::runName(run))
                       .toStdString();
        auto r = probeView(d, d.sheets[sheetIndex], *v, model); // the longer caption widens the box
        if (!r) return r.error();
        boxes.push_back(r.value().views.front().paperBounds);
        ids.push_back(id.value());
    }
    constexpr double kGap = 12.0;
    double total = kGap * static_cast<double>(runs - 1);
    for (const drawings::Rect2& b : boxes) total += b.height();
    double top = paperCentre.y + total / 2;
    for (std::size_t i = 0; i < runs; ++i) {
        drawings::SheetView* v = drawings::findView(d.sheets[sheetIndex], ids[i]);
        const drawings::Rect2& b = boxes[i];
        v->origin = v->origin + geometry::Vec2{paperCentre.x - b.center().x, top - b.max.y};
        top -= b.height() + kGap;
    }
    doc = std::move(d);
    return ids;
}

std::vector<PartDrawingGroup> partDrawingGroups(const domain::Model& model, const PartDrawingSheetsOptions& options) {
    std::map<std::string, const domain::Assembly*> ownerOf;
    std::map<std::string, const domain::Part*> partOf;
    for (const domain::Assembly& a : model.assemblies)
        for (const domain::Part& p : a.parts) {
            ownerOf.emplace(p.id.str(), &a);
            partOf.emplace(p.id.str(), &p);
        }
    const std::set<std::string> items(options.itemIds.begin(), options.itemIds.end());
    std::vector<PartDrawingGroup> out;
    for (const production::CutListRow& row : production::cutList(model).rows) {
        PartDrawingGroup g;
        std::vector<std::string> names;
        for (std::size_t k = 0; k < row.partIds.size(); ++k) {
            const std::string id = row.partIds[k].str();
            const auto owner = ownerOf.find(id);
            if (owner == ownerOf.end()) continue;
            if (!items.empty() && !items.contains(owner->second->id.str())) continue;
            const domain::Part& part = *partOf.at(id);
            if (g.partId.empty()) g.partId = id;
            ++g.quantity;
            if (k < row.partNumbers.size()) g.numbers.push_back(row.partNumbers[k]);
            if (std::find(names.begin(), names.end(), part.name) == names.end()) names.push_back(part.name);
        }
        if (g.quantity == 0) continue;
        const domain::Part& first = *partOf.at(g.partId);
        if (options.filter == PartDrawingFilter::Machined && first.operations.empty()) continue;
        if (options.filter == PartDrawingFilter::Shaped && domain::isRectangularOutline(first)) continue;
        for (const std::string& n : names) g.name += (g.name.empty() ? "" : " / ") + n;
        std::sort(g.numbers.begin(), g.numbers.end());
        out.push_back(std::move(g));
    }
    return out;
}

core::Result<PartDrawingSheetsResult> addPartDrawingSheets(drawings::DraftDocument& doc,
                                                           const project::Project& project,
                                                           const domain::Model& model,
                                                           const PartDrawingSheetsOptions& options,
                                                           const std::string& sheetName, const QString& viewLabel) {
    PartDrawingSheetsResult result;
    result.groups = partDrawingGroups(model, options);
    if (result.groups.empty())
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "No part of the chosen items matches the filter; no part drawing was made.");
    drawings::DraftDocument d = doc;
    if (d.layers.empty()) d.layers.push_back(drawings::defaultLayer());
    drawings::DraftSheet like;
    like.format = options.format;
    like.orientation = options.orientation;
    like.titleStyle = options.titleStyle;

    // Each view at the largest standard scale at which it fits the drawing area, probed at origin (0, 0).
    constexpr double kGap = 10.0;
    struct Placed {
        drawings::SheetView view;
        drawings::Rect2 box;
    };
    std::vector<Placed> views;
    drawings::Rect2 area;
    for (const PartDrawingGroup& g : result.groups) {
        drawings::SheetView v;
        v.kind = drawings::SheetViewKind::Part;
        v.partId = g.partId;
        v.quantity = g.quantity;
        v.autoDimensions = true;
        std::optional<core::Error> lastError;
        std::optional<Placed> fit;
        for (const double denominator : {1.0, 2.0, 5.0, 10.0, 20.0}) {
            v.scale = {1, denominator};
            QStringList numbers;
            for (int n : g.numbers) numbers << QString::number(n);
            v.label = viewLabel.arg(numbers.join(QStringLiteral(", ")), QString::fromStdString(v.scale.text())).toStdString();
            v.id = "probe.view";
            auto r = probeView(d, like, v, model);
            if (!r) {
                lastError = r.error();
                break;
            }
            area = r.value().sheet.drawingArea;
            const drawings::Rect2 box = r.value().views.front().paperBounds;
            if (box.width() + 2 * kGap <= area.width() && box.height() + 2 * kGap <= area.height()) {
                fit = Placed{v, box};
                break;
            }
        }
        if (lastError) return *lastError;
        if (!fit)
            return core::makeError(core::ErrorCode::ConstraintViolation,
                                   "The drawing of part '" + g.name + "' does not fit a " +
                                       std::string(drawings::toString(options.format)) + " sheet even at 1:20.");
        views.push_back(std::move(*fit));
    }

    // Rows left to right, top to bottom; a new sheet when the next row does not fit.
    std::vector<std::vector<std::size_t>> sheets(1);
    std::vector<geometry::Vec2> origins(views.size());
    double x = area.min.x + kGap, rowTop = area.max.y - kGap, rowHeight = 0;
    for (std::size_t i = 0; i < views.size(); ++i) {
        const drawings::Rect2& b = views[i].box;
        if (rowHeight > 0 && x + b.width() > area.max.x - kGap) { // next row
            x = area.min.x + kGap;
            rowTop -= rowHeight + kGap;
            rowHeight = 0;
        }
        if (rowTop - b.height() < area.min.y + kGap && !sheets.back().empty()) { // next sheet
            sheets.emplace_back();
            x = area.min.x + kGap;
            rowTop = area.max.y - kGap;
            rowHeight = 0;
        }
        origins[i] = geometry::Vec2{x - b.min.x, rowTop - b.max.y};
        sheets.back().push_back(i);
        x += b.width() + kGap;
        rowHeight = std::max(rowHeight, b.height());
    }
    for (std::size_t s = 0; s < sheets.size(); ++s) {
        const std::string name = sheets[s].size() == 1 ? result.groups[sheets[s].front()].name
                                                       : sheetName + " " + std::to_string(s + 1);
        const std::size_t index = addSheet(d, project, name, options.date, options.titleStyle);
        d.sheets[index].format = options.format;
        d.sheets[index].orientation = options.orientation;
        for (const std::size_t i : sheets[s]) {
            drawings::SheetView v = views[i].view;
            v.id = drawings::nextId(d, "v");
            v.origin = origins[i];
            d.sheets[index].views.push_back(v);
            result.viewIds.push_back(v.id);
        }
        result.sheets.push_back(index);
    }
    doc = std::move(d);
    return result;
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
