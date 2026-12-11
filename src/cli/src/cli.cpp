// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/cli/cli.hpp"

#include "common.hpp"

#include <array>
#include <exception>
#include <ostream>

namespace fos::cli {
namespace {

using Handler = int (*)(const std::vector<std::string>&, detail::Io&);

struct CommandEntry {
    const char* name;
    const char* summary;
    Handler handler;
};

// Size deduced (std::to_array) so that adding a command needs no count edit.
constexpr auto kCommands = std::to_array<CommandEntry>({
    {"new", "Create a project file, optionally with one cabinet from a template.", detail::cmdNew},
    {"info", "Show items, parameters, part counts and diagnostics of a project.", detail::cmdInfo},
    {"set", "Set a parameter of an item to a value or an expression and save.", detail::cmdSet},
    {"validate", "Run the model validation checks (exit 1 on errors).", detail::cmdValidate},
    {"report", "Production reports as text/CSV, or an HTML production sheet.", detail::cmdReport},
    {"quote", "Customer quote: materials, edge banding, hardware, labour, markup, tax (text/CSV/JSON).", detail::cmdQuote},
    {"cut", "Optimise cutting plans (heuristic) and write one SVG per sheet.", detail::cmdCut},
    {"linear", "1D cutting plan (heuristic) for bars/profiles from a pieces CSV.", detail::cmdLinear},
    {"edgeband-rolls", "Edge-band strips per band and the rolls needed (heuristic 1D plan).", detail::cmdEdgebandRolls},
    {"profile-cut", "Bars per profile section for the profile parts of a project (heuristic 1D plan).", detail::cmdProfileCut},
    {"edgeband-jobs", "Edge-banding job list per band for the machine operator (text/CSV/JSON, SVG sheets).", detail::cmdEdgebandJobs},
    {"drawing", "Assembly or part drawing as SVG (exact scale) or DXF (1:1).", detail::cmdDrawing},
    {"labels", "Part labels as SVG pages.", detail::cmdLabels},
    {"packing", "Packing list for delivery: packages by weight/size, hardware bags, package labels.", detail::cmdPacking},
    {"merge", "Import furniture items (and the library entries they use) from another project.", detail::cmdMerge},
    {"diff", "Compare two projects: metadata, libraries, items, settings; --model for parts (exit 1 if different).", detail::cmdDiff},
    {"assembly", "Assembly sheets: generic step order from part roles, hardware per step (text/SVG).", detail::cmdAssembly},
    {"jobpack", "One self-contained printable HTML job pack: cover, parts, cut list, bought-in, banding, hardware, packing, assembly, cutting plans.", detail::cmdJobpack},
    {"cam", "UNVERIFIED G-code for one face of one part (fictional demo machine).", detail::cmdCam},
    {"export-obj", "Wavefront OBJ (+ MTL) of the resolved model.", detail::cmdExportObj},
    {"export-dxf", "Part outlines, cut-outs, holes and grooves as DXF R12 for CNC/cutting software.", detail::cmdExportDxf},
    {"component", "Save, list and insert reusable components (.foscomp).", detail::cmdComponent},
    {"worktop", "Add a kitchen worktop over a run of cabinets (overhangs, joints, sink/hob cut-outs).", detail::cmdWorktop},
    {"plinth", "Add a kitchen plinth (toe-kick) under a run of cabinets on feet (setback, joints, returns).", detail::cmdPlinth},
    {"batch", "Production batches: several projects (orders) cut and labelled together (.fosbatch).", detail::cmdBatch},
    {"import-dxf", "Add a free panel whose outline (and cut-outs) come from an ASCII DXF file.", detail::cmdImportDxf},
    {"import-svg", "Add a free panel whose outline (and cut-outs) come from an SVG file.", detail::cmdImportSvg},
    {"tools", "Validate, list and export CAM tool tables (.fostools) for `fos cam --tools`.", detail::cmdTools},
    {"remnants", "Workshop remnant (offcut) stock (.fosremnants): list, add, remove, import offcuts, cut a project using it.", detail::cmdRemnants},
});

} // namespace

std::string overviewHelp() {
    std::string s = "Usage: fos <command> [arguments] [options]\n\n"
                    "FurnitureOS command-line tool (offline). Lengths are millimetres.\n\nCommands:\n";
    for (const auto& c : kCommands) {
        std::string name = c.name;
        name.resize(16, ' ');
        s += "  " + name + c.summary + "\n";
    }
    s += "\nRun 'fos <command> --help' for the arguments of a command.\n"
         "Exit codes: 0 success, 1 errors found (validation, refused CAM, ...), 2 usage or I/O error.\n";
    return s;
}

int run(const std::vector<std::string>& args, std::ostream& out, std::ostream& err) {
    detail::Io io{out, err};
    if (args.empty()) {
        err << overviewHelp();
        return kExitUsageOrIo;
    }
    const std::string& command = args.front();
    if (command == "--help" || command == "-h" || command == "help") {
        out << overviewHelp();
        return kExitOk;
    }
    if (command == "--version") {
        out << "fos (FurnitureOS) " << FOS_CLI_VERSION << "\n";
        return kExitOk;
    }
    for (const auto& c : kCommands) {
        if (command != c.name) continue;
        const std::vector<std::string> rest(args.begin() + 1, args.end());
        try {
            return c.handler(rest, io);
        } catch (const std::exception& e) {
            // Only programming errors throw; report instead of terminating.
            err << "fos " << command << ": internal error: " << e.what() << "\n";
            return kExitUsageOrIo;
        }
    }
    err << "fos: unknown command '" << command << "'.\n\n" << overviewHelp();
    return kExitUsageOrIo;
}

} // namespace fos::cli
