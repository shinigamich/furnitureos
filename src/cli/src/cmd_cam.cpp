// SPDX-License-Identifier: AGPL-3.0-only
// fos cam (UNVERIFIED output, fictional demo machine)
#include "cmd_tools.hpp"
#include "common.hpp"

#include "fos/cam/demo.hpp"
#include "fos/cam/part_program.hpp"
#include "fos/core/units.hpp"
#include "fos/machining/validation.hpp"

namespace fos::cli::detail {
namespace {

const char* kCamHelp =
    "Usage: fos cam <file.fosp> <part-id> --face A|B --out prog.nc [--peck DEPTH]\n"
    "               [--blank-allowance MM] [--tools FILE.fostools] [--stock finished|blank]\n\n"
    "Generates a 3-axis program for the operations on one face of one part, using the\n"
    "FICTIONAL 'FurnitureOS demo profile — not a real machine' and a fictional demo tool\n"
    "library (drills 2.5 3 4 5 7 8 10 12 15 20 35 mm, end mills 3 4 6 8 mm). The part's length runs\n"
    "along machine +X; its minimum corner is at machine (20, 20, 0); face B up = turned over\n"
    "about the length axis. The program is simulated independently and the generic ISO\n"
    "postprocessor REFUSES output when the simulation reports an error (exit code 1).\n"
    "Rectangular face pockets with a corner radius are cleared with a flat end mill; edge\n"
    "operations (horizontal drilling, rebates) and sharp-cornered pockets are listed as UNSUPPORTED, and\n"
    "operations on the other face as needing the other setup - never silently dropped.\n"
    "THE OUTPUT IS UNVERIFIED: no profile, tool or dialect has been proven on any machine.\n"
    "Never run it without review and proof by a qualified operator on the actual control.\n"
    "SHAPED parts (arcs, cut-outs): the raw outline and every cut-out are routed (radius\n"
    "compensation in the program, exact G2/G3 arcs), cut-outs first. The clamped blank is the\n"
    "part's bounding box grown by --blank-allowance on every side (default 10 mm for shaped\n"
    "parts); its minimum corner is at machine (20, 20, 0). --blank-allowance > 0 is refused for\n"
    "rectangular parts (they are sawn to size; exit code 2).\n"
    "--stock finished (default): a rectangular part is clamped as the finished panel, edge bands\n"
    "on. --stock blank: it is clamped as the saw blank, before pre-milling and edge banding (cut\n"
    "size of the cut list); the program shifts every operation so that it lands at its place\n"
    "measured from the finished edges once the panel is banded. Operations that reach into the\n"
    "strip only the band will fill are listed as UNSUPPORTED. Shaped parts are always routed from\n"
    "their blank, --stock does not change them.\n"
    "--tools FILE replaces the demo tool library with a .fostools tool table (see `fos tools`);\n"
    "every tool then needs rpm, feed and plunge rate. An invalid table: exit code 1.\n"
    "Exit code 1 also when the project has model errors (stderr lists the items that are missing).\n";

const domain::Part* findPart(const domain::Model& model, const std::string& id) {
    for (const auto& a : model.assemblies)
        if (const auto* p = a.findPart(domain::PartId(id))) return p;
    return nullptr;
}

void printPlanned(std::ostream& out, const char* title, const std::vector<cam::PlannedOperation>& ops) {
    out << title << ": " << ops.size() << "\n";
    for (const auto& op : ops) out << "  " << op.id.str() << (op.reason.empty() ? "" : ": " + op.reason) << "\n";
}

} // namespace

int cmdCam(const std::vector<std::string>& args, Io& io) {
    auto parsed = parseArgs(args, {{"face"}, {"out"}, {"peck"}, {"blank-allowance"}, {"tools"}, {"stock"}});
    if (!parsed) return usageError(io, "cam", parsed.error().message);
    const ParsedArgs& a = parsed.value();
    if (a.help) {
        io.out << kCamHelp;
        return kExitOk;
    }
    if (a.positional.size() != 2) return usageError(io, "cam", "expected <file.fosp> <part-id>.");
    const std::string faceText = a.value("face").value_or("");
    if (faceText != "A" && faceText != "B") return usageError(io, "cam", "--face must be A or B.");
    if (!a.has("out")) return usageError(io, "cam", "--out prog.nc is required.");
    cam::PartProgramRequest request;
    if (auto stock = a.value("stock")) {
        if (*stock != "finished" && *stock != "blank")
            return usageError(io, "cam", "--stock must be finished or blank.");
        if (*stock == "blank") request.stockState = cam::StockState::SawBlank;
    }
    if (auto peck = a.value("peck")) {
        const auto v = parseNumber(*peck);
        if (!v || *v < 0) return usageError(io, "cam", "--peck must be a depth >= 0 in mm.");
        request.peckDepth = *v;
    }
    if (auto text = a.value("blank-allowance")) {
        const auto v = parseNumber(*text);
        if (!v || !(*v >= 0) || *v > 1000) return usageError(io, "cam", "--blank-allowance must be from 0 to 1000 mm.");
        request.blankAllowance = *v;
    }
    std::optional<cam::ToolLibrary> fileTools;
    if (auto toolsPath = a.value("tools")) {
        int exitCode = kExitOk;
        fileTools = loadToolLibraryOrReport(io, "cam", *toolsPath, exitCode);
        if (!fileTools) return exitCode;
    }
    auto loaded = loadProjectOrReport(io, "cam", a.positional[0]);
    if (!loaded) return kExitUsageOrIo;
    const std::string& partId = a.positional[1];
    const std::string incomplete = resolveErrorNotice("cam", *loaded);
    const domain::Part* part = findPart(loaded->resolved.model, partId);
    if (!part) {
        io.err << incomplete;
        return usageError(io, "cam", "no generated part '" + partId + "' in the project.");
    }

    auto& out = io.out;
    const cam::MachineProfile machine = cam::demoMachineProfile();
    const cam::ToolLibrary tools = fileTools ? std::move(*fileTools) : cam::demoToolLibrary();
    const bool shaped = cam::needsContourRouting(*part);
    if (!shaped && request.blankAllowance.value_or(0) > 0) {
        io.err << incomplete;
        return usageError(io, "cam",
                          "--blank-allowance applies to shaped (routed) parts only; '" + partId +
                              "' is rectangular and is sawn to size, so its stock is the part itself.");
    }
    request.faceUp = faceText == "A" ? domain::Face::A : domain::Face::B;
    request.stockOrigin = cam::demoStockOrigin();
    const cam::PartProgram program = cam::makePartProgram(*part, loaded->resolved.model, machine, tools, request);
    out << "Part " << partId << " \"" << part->name << "\" " << core::formatLength(part->length) << " x "
        << core::formatLength(part->width) << " x " << core::formatLength(part->thickness) << " mm, "
        << part->operations.size() << " operations, face " << faceText << " up\n"
        << "Machine: " << machine.name << " (fictional, verified: no)\n"
        << "Tools: " << (fileTools ? *a.value("tools") + " (user tool table, not checked against real tools)"
                                   : std::string("fictional demo tool library")) << "\n";
    if (shaped) {
        const double al = program.setup.blankAllowance;
        out << "Shaped part: outline" << (part->shape && !part->shape->cutouts.empty()
                                              ? " and " + std::to_string(part->shape->cutouts.size()) + " cut-out(s)"
                                              : std::string())
            << " routed; blank allowance " << core::formatLength(al) << " mm -> blank "
            << core::formatLength(part->length + 2 * al) << " x " << core::formatLength(part->width + 2 * al) << " x "
            << core::formatLength(part->thickness) << " mm\n";
    }
    if (request.stockState == cam::StockState::SawBlank) {
        if (shaped) {
            out << "Stock: --stock blank does not change a shaped part; it is always routed from its blank.\n";
        } else if (const auto frame = cam::makeSetupFrame(*part, program.setup)) {
            const auto& box = frame.value().stock;
            out << "Stock: saw blank " << core::formatLength(box.max.x - box.min.x) << " x "
                << core::formatLength(box.max.y - box.min.y) << " x " << core::formatLength(part->thickness)
                << " mm, BEFORE pre-milling and edge banding; do not run this program on a banded panel\n";
        }
    }

    const auto opDiagnostics = machining::validateOperations(*part);
    out << "Machining validation: " << (opDiagnostics.empty() ? "no findings" : std::to_string(opDiagnostics.size()) + " finding(s)") << "\n";
    printDiagnostics(out, opDiagnostics);

    if (!program.generated) {
        io.err << "fos cam: refused: " << program.message << "\nNo program was written.\n";
        io.err << incomplete;
        return kExitValidationErrors;
    }
    const auto& g = *program.generated;
    printPlanned(out, "Machinable in this setup", g.plan.machinableNow);
    printPlanned(out, "Needs the other face up", g.plan.needsOtherSetup);
    printPlanned(out, "UNSUPPORTED (not in this program)", g.plan.unsupported);
    // The per-operation setup warnings are the lists above; print the remaining ones.
    core::Diagnostics other;
    for (const auto& d : g.diagnostics)
        if (d.code != "cam.setup.needs_other_setup" && d.code != "cam.setup.unsupported") other.push_back(d);
    if (!other.empty()) {
        out << "CAM diagnostics:\n";
        printDiagnostics(out, other);
    }
    if (!program.contours.empty()) {
        out << "Contour routing: " << program.contours.size() << "\n";
        for (const auto& t : program.contours)
            out << "  " << t.id.str() << (t.outer ? " (outline, tool outside)" : " (cut-out, tool inside)") << "\n";
    }
    if (program.status == cam::PartProgramStatus::NothingToMachine) {
        io.err << "fos cam: nothing to machine on face " << faceText << " of " << partId
               << "; no program was written.\n";
        io.err << incomplete;
        return kExitValidationErrors;
    }

    const auto& sim = *program.simulation;
    out << "Simulation: " << errorCount(sim.diagnostics) << " errors, " << warningCount(sim.diagnostics)
        << " warnings; " << sim.toolChanges << " tool change(s), rapid " << core::formatLength(sim.rapidLength)
        << " mm, cutting " << core::formatLength(sim.cutLength) << " mm, estimated "
        << core::formatLength(sim.estimatedSeconds, 0) << " s (estimate, no acceleration)\n";
    printDiagnostics(out, sim.diagnostics);
    if (sim.hasErrors()) {
        io.err << "fos cam: refused: the simulation reports " << errorCount(sim.diagnostics)
               << " error(s) (listed above).\nNo program was written.\n";
        io.err << incomplete;
        return kExitValidationErrors;
    }

    if (!program.output) {
        io.err << "fos cam: refused by the postprocessor: " << program.message << "\nNo program was written.\n";
        io.err << incomplete;
        return kExitValidationErrors;
    }
    const auto& e = *program.output;
    if (!writeOutputFile(io, "cam", pathFromUtf8(*a.value("out")), e.text)) return kExitUsageOrIo;
    out << "Wrote " << *a.value("out") << " (" << e.postprocessorName << ")\n"
        << "verifiedForMachine: " << (e.verifiedForMachine ? "true" : "false")
        << " - UNVERIFIED output for a fictional demo machine; review before any use.\n";
    if (!e.reviewWarnings.empty()) {
        out << "Review before use:\n";
        for (const auto& w : e.reviewWarnings) out << "  - " << w << "\n";
    }
    io.err << incomplete;
    return incomplete.empty() ? kExitOk : kExitValidationErrors;
}

} // namespace fos::cli::detail
