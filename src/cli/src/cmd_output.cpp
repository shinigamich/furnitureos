// SPDX-License-Identifier: AGPL-3.0-only
// fos report / labels / export-obj
#include "common.hpp"

#include "fos/formats/obj_export.hpp"
#include "fos/production/csv.hpp"
#include "fos/production/html.hpp"
#include "fos/production/labels.hpp"
#include "fos/production/tables.hpp"
#include "fos/project/outputs.hpp"

namespace fos::cli::detail {
namespace {

const char* kReportHelp =
    "Usage: fos report <file.fosp> --type parts|cutlist|boughtin|materials|edgebanding|hardware|machining|summary|\n"
    "                  profiles|profilesections\n"
    "                  [--csv out.csv] [--separator ';']\n"
    "       fos report <file.fosp> --html out.html <item-id>\n\n"
    "Production reports of the resolved model. Without --csv the report is printed as a text\n"
    "table followed by its diagnostics. --csv writes RFC 4180 CSV (UTF-8, CRLF) with the given\n"
    "one-character separator (default ','). --html writes the printable production sheet of one\n"
    "item (part list, cut list, edge banding, hardware, warnings).\n"
    "Exit code 1 when the report has errors or the project has model errors (e.g. an item that\n"
    "cannot be generated: it is missing from the report; stderr says which items).\n"
    "Cut sizes are saw sizes (finished size minus edge banding, plus any pre-milling allowance).\n"
    "Material sheet counts in the\n"
    "materials report are AREA LOWER BOUNDS; real sheet counts come from 'fos cut'.\n"
    "Bought-in items (glass panes of glass-panel fronts, ordered cut to size) are not in the cut\n"
    "list, materials, edge banding or machining reports; '--type boughtin' lists them.\n"
    "Profile parts (cornices, rails, tubes) are listed by '--type profiles' (one row per part and\n"
    "length, long-point lengths and end cuts) and '--type profilesections' (total metres, cost and\n"
    "a bar-count lower bound per section); 'fos profile-cut' plans the bars.\n";

const char* kLabelsHelp =
    "Usage: fos labels <file.fosp> --svg-dir DIR [--barcode none|code128]\n"
    "                  [--barcode-content part-id|project-part-id]\n\n"
    "Writes one label per part instance on A4 pages (70 x 37 mm labels, 3 x 8 per page) as\n"
    "DIR/labels-1.svg, DIR/labels-2.svg, ... (1 SVG user unit = 1 mm). DIR is created if needed.\n"
    "--barcode code128 prints a Code 128 barcode (instead of the part-id text line) encoding the\n"
    "part id, or \"<project>|<part id>\" with --barcode-content project-part-id. A barcode that\n"
    "would need modules narrower than 0.25 mm on the label is omitted with a warning.\n"
    "Exit code 1 when the project has model errors (items that cannot be generated are missing\n"
    "from the output; stderr says which items).\n";

const char* kObjHelp =
    "Usage: fos export-obj <file.fosp> <out.obj>\n\n"
    "Writes the resolved model as Wavefront OBJ (every part a box at its finished size, project\n"
    "frame, mm, Z up) and the companion <out>.mtl with one material per board material.\n"
    "Not exported: machining, edge bands, hardware, textures.\n"
    "Exit code 1 when the project has model errors (items that cannot be generated are missing\n"
    "from the output; stderr says which items).\n";

struct ReportTable {
    production::Table table;
    core::Diagnostics diagnostics;
};

std::optional<ReportTable> reportTable(const std::string& type, const project::ProductionReports& r) {
    if (type == "parts") return ReportTable{production::partListTable(r.parts), r.parts.diagnostics};
    if (type == "cutlist") return ReportTable{production::cutListTable(r.cutList), r.cutList.diagnostics};
    if (type == "boughtin") return ReportTable{production::boughtInTable(r.boughtIn), r.boughtIn.diagnostics};
    if (type == "materials") return ReportTable{production::materialTable(r.materials), r.materials.diagnostics};
    if (type == "edgebanding")
        return ReportTable{production::edgeBandingTable(r.edgeBanding), r.edgeBanding.diagnostics};
    if (type == "hardware") return ReportTable{production::hardwareTable(r.hardware), r.hardware.diagnostics};
    if (type == "machining") return ReportTable{production::machiningTable(r.machining), r.machining.diagnostics};
    if (type == "summary") return ReportTable{production::summaryTable(r.summary), {}};
    if (type == "profiles") return ReportTable{production::profilePiecesTable(r.profiles), r.profiles.diagnostics};
    if (type == "profilesections") return ReportTable{production::profileSectionsTable(r.profiles), r.profiles.diagnostics};
    return std::nullopt;
}

bool ensureDirectory(Io& io, std::string_view command, const std::filesystem::path& dir) {
    std::error_code ec;
    if (std::filesystem::is_directory(dir, ec)) return true;
    std::filesystem::create_directories(dir, ec);
    if (ec || !std::filesystem::is_directory(dir)) {
        io.err << "fos " << command << ": cannot create directory '" << pathToUtf8(dir) << "': " << ec.message() << "\n";
        return false;
    }
    return true;
}

} // namespace

bool ensureOutputDirectory(Io& io, std::string_view command, const std::filesystem::path& dir) {
    return ensureDirectory(io, command, dir);
}

int cmdReport(const std::vector<std::string>& args, Io& io) {
    auto parsed = parseArgs(args, {{"type"}, {"csv"}, {"separator"}, {"html"}});
    if (!parsed) return usageError(io, "report", parsed.error().message);
    const ParsedArgs& a = parsed.value();
    if (a.help) {
        io.out << kReportHelp;
        return kExitOk;
    }
    if (a.positional.empty()) return usageError(io, "report", "expected a project file.");
    const bool html = a.has("html");
    if (html && (a.has("type") || a.has("csv") || a.has("separator")))
        return usageError(io, "report", "--html cannot be combined with --type, --csv or --separator.");
    if (html && a.positional.size() != 2) return usageError(io, "report", "--html needs exactly one item id.");
    if (!html && a.positional.size() != 1) return usageError(io, "report", "unexpected argument '" + a.positional.back() + "'.");
    if (!html && !a.has("type")) return usageError(io, "report", "--type is required (or --html <item>).");
    char separator = ',';
    if (auto s = a.value("separator")) {
        if (!a.has("csv")) return usageError(io, "report", "--separator needs --csv.");
        if (s->size() != 1 || (*s)[0] == '"' || (*s)[0] == '\r' || (*s)[0] == '\n')
            return usageError(io, "report", "--separator must be one character other than a quote or line break.");
        separator = (*s)[0];
    }
    const std::string type = a.value("type").value_or("");
    if (!html && type != "parts" && type != "cutlist" && type != "boughtin" && type != "materials" && type != "edgebanding" &&
        type != "hardware" && type != "machining" && type != "summary" && type != "profiles" && type != "profilesections")
        return usageError(io, "report", "unknown report type '" + type +
                                            "' (parts, cutlist, boughtin, materials, edgebanding, hardware, machining, "
                                            "summary, profiles, profilesections).");

    auto loaded = loadProjectOrReport(io, "report", a.positional[0]);
    if (!loaded) return kExitUsageOrIo;
    const auto& project = loaded->project;
    const auto& resolved = loaded->resolved;
    const std::string incomplete = resolveErrorNotice("report", *loaded);

    if (html) {
        const std::string& itemId = a.positional[1];
        if (!project.findItem(itemId)) return usageError(io, "report", "no item '" + itemId + "' in the project.");
        production::HtmlSheetOptions options;
        options.projectName = project.metadata.name;
        options.edgeBanding = project.settings.edgeBanding;
        options.cutList.groupAcrossAssemblies = project.settings.cutListGroupAcrossAssemblies;
        auto sheet = production::productionSheetHtml(resolved.model, domain::AssemblyId(itemId), options);
        if (!sheet) {
            io.err << "fos report: " << sheet.error().message << "\n" << incomplete;
            return kExitValidationErrors; // the item exists but was not generated (see fos info)
        }
        if (!writeOutputFile(io, "report", pathFromUtf8(*a.value("html")), sheet.value())) return kExitUsageOrIo;
        io.out << "Wrote production sheet of " << itemId << " to " << *a.value("html") << "\n";
        io.err << incomplete;
        return incomplete.empty() ? kExitOk : kExitValidationErrors;
    }

    const auto reports = project::productionReports(resolved, project::productionOptions(project));
    const auto table = reportTable(type, reports);
    if (auto csvPath = a.value("csv")) {
        production::CsvOptions csv;
        csv.separator = separator;
        if (!writeOutputFile(io, "report", pathFromUtf8(*csvPath), production::toCsv(table->table, csv))) return kExitUsageOrIo;
        io.out << "Wrote " << type << " report (" << table->table.rows.size() << " rows) to " << *csvPath << "\n";
    } else {
        io.out << textTable(table->table);
        if (type == "summary")
            io.out << "Total: " << reports.summary.partCount << " parts, " << reports.summary.hardwareQuantity
                   << " hardware items, " << reports.summary.operationCount << " operations, finished area "
                   << core::formatLength(reports.summary.finishedAreaM2, 4) << " m2, cut area "
                   << core::formatLength(reports.summary.cutAreaM2, 4) << " m2, edge banding "
                   << core::formatLength(reports.summary.edgeBandingAppliedM, 3) << " m\n";
        if (type == "materials")
            io.out << "Note: sheet counts are area lower bounds; run 'fos cut' for a cutting plan.\n";
    }
    if (!table->diagnostics.empty()) {
        io.out << "Diagnostics:\n";
        printDiagnostics(io.out, table->diagnostics);
    }
    io.err << incomplete;
    return core::hasErrors(table->diagnostics) || !incomplete.empty() ? kExitValidationErrors : kExitOk;
}

std::optional<std::string> applyLabelBarcodeOptions(const ParsedArgs& a, production::LabelSheetOptions& sheet) {
    if (const auto b = a.value("barcode")) {
        if (*b == "code128") sheet.barcode = production::LabelBarcode::Code128;
        else if (*b == "none") sheet.barcode = production::LabelBarcode::None;
        else return "unknown --barcode '" + *b + "' (none, code128).";
    }
    if (const auto c = a.value("barcode-content")) {
        if (*c == "part-id") sheet.barcodeContent = production::LabelBarcodeContent::PartId;
        else if (*c == "project-part-id") sheet.barcodeContent = production::LabelBarcodeContent::ProjectAndPartId;
        else return "unknown --barcode-content '" + *c + "' (part-id, project-part-id).";
        if (sheet.barcode == production::LabelBarcode::None) return "--barcode-content requires --barcode code128.";
    }
    return std::nullopt;
}

int cmdLabels(const std::vector<std::string>& args, Io& io) {
    auto parsed = parseArgs(args, {{"svg-dir"}, {"barcode"}, {"barcode-content"}});
    if (!parsed) return usageError(io, "labels", parsed.error().message);
    const ParsedArgs& a = parsed.value();
    if (a.help) {
        io.out << kLabelsHelp;
        return kExitOk;
    }
    if (a.positional.size() != 1) return usageError(io, "labels", "expected exactly one project file.");
    if (!a.has("svg-dir")) return usageError(io, "labels", "--svg-dir is required.");
    production::LabelSheetOptions sheet;
    if (const auto bad = applyLabelBarcodeOptions(a, sheet)) return usageError(io, "labels", *bad);
    auto loaded = loadProjectOrReport(io, "labels", a.positional[0]);
    if (!loaded) return kExitUsageOrIo;
    production::LabelOptions options;
    options.projectName = loaded->project.metadata.name;
    options.cutList.groupAcrossAssemblies = loaded->project.settings.cutListGroupAcrossAssemblies;
    auto set = production::labels(loaded->resolved.model, options);
    auto sheets = production::renderLabelSheets(set.labels, sheet);
    if (!sheets) {
        io.err << "fos labels: " << sheets.error().message << "\n";
        return kExitUsageOrIo;
    }
    const auto& pages = sheets.value().pages;
    set.diagnostics.insert(set.diagnostics.end(), sheets.value().diagnostics.begin(), sheets.value().diagnostics.end());
    const std::filesystem::path dir = pathFromUtf8(*a.value("svg-dir"));
    if (!ensureDirectory(io, "labels", dir)) return kExitUsageOrIo;
    for (std::size_t i = 0; i < pages.size(); ++i) {
        const auto file = dir / ("labels-" + std::to_string(i + 1) + ".svg");
        if (!writeOutputFile(io, "labels", file, pages[i])) return kExitUsageOrIo;
    }
    io.out << "Wrote " << set.labels.size() << " labels on " << pages.size() << " page(s) to " << pathToUtf8(dir)
           << "\n";
    if (!set.diagnostics.empty()) {
        io.out << "Diagnostics:\n";
        printDiagnostics(io.out, set.diagnostics);
    }
    const std::string incomplete = resolveErrorNotice("labels", *loaded);
    io.err << incomplete;
    return core::hasErrors(set.diagnostics) || !incomplete.empty() ? kExitValidationErrors : kExitOk;
}

int cmdExportObj(const std::vector<std::string>& args, Io& io) {
    auto parsed = parseArgs(args, {});
    if (!parsed) return usageError(io, "export-obj", parsed.error().message);
    const ParsedArgs& a = parsed.value();
    if (a.help) {
        io.out << kObjHelp;
        return kExitOk;
    }
    if (a.positional.size() != 2) return usageError(io, "export-obj", "expected <file.fosp> <out.obj>.");
    auto loaded = loadProjectOrReport(io, "export-obj", a.positional[0]);
    if (!loaded) return kExitUsageOrIo;
    const std::filesystem::path out = pathFromUtf8(a.positional[1]);
    std::error_code ec;
    if (!out.parent_path().empty() && !std::filesystem::is_directory(out.parent_path(), ec))
        return usageError(io, "export-obj", "directory '" + pathToUtf8(out.parent_path()) + "' does not exist.");
    auto r = formats::writeObjFiles(out, loaded->resolved.model);
    if (!r) {
        io.err << "fos export-obj: " << r.error().message << "\n";
        return r.error().code == core::ErrorCode::IoError ? kExitUsageOrIo : kExitValidationErrors;
    }
    std::size_t parts = 0;
    for (const auto& asmb : loaded->resolved.model.assemblies) parts += asmb.parts.size();
    io.out << "Wrote " << parts << " parts to " << pathToUtf8(out) << " (+ MTL beside it)\n";
    if (!r.value().diagnostics.empty()) printDiagnostics(io.out, r.value().diagnostics);
    const std::string incomplete = resolveErrorNotice("export-obj", *loaded);
    io.err << incomplete;
    return incomplete.empty() ? kExitOk : kExitValidationErrors;
}

} // namespace fos::cli::detail
