// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/cam/part_program.hpp" // before any Qt header (Postprocessor::emit)

#include "fos/app/cnc_export.hpp"

#include "fos/app/engine_text.hpp"
#include "fos/app/session.hpp"
#include "fos/cam/contour.hpp"
#include "fos/cam/demo.hpp"
#include "fos/core/units.hpp"
#include "fos/formats/atomic_file.hpp"
#include "fos/formats/tool_table.hpp"
#include "fos/core/ascii.hpp"

#include <QCoreApplication>
#include <QSet>

#include <algorithm>

namespace fos::app {

namespace {
class CncTr {
    Q_DECLARE_TR_FUNCTIONS(CncPrograms)
};

QString qs(const std::string& s) { return QString::fromStdString(s); }
QString mm(double v) { return qs(core::formatLength(v)); }

bool onFaceAB(const domain::Operation& op) {
    const domain::Face f = domain::faceOf(op);
    return f == domain::Face::A || f == domain::Face::B;
}

bool sameParts(const domain::Part& a, const domain::Part& b) {
    if (a.name != b.name || a.material != b.material || !core::approxEqual(a.length, b.length) ||
        !core::approxEqual(a.width, b.width) || !core::approxEqual(a.thickness, b.thickness) || a.edges != b.edges ||
        a.shape != b.shape || a.bend.has_value() != b.bend.has_value() || a.operations.size() != b.operations.size())
        return false;
    if (a.bend && !(*a.bend == *b.bend)) return false;
    for (std::size_t i = 0; i < a.operations.size(); ++i)
        if (a.operations[i].shape != b.operations[i].shape) return false;
    return true;
}

} // namespace

QString cncFileStem(const QString& partName, double length, double width, double thickness) {
    QString name;
    for (const QChar c : QString::fromStdString(core::toAscii(partName.trimmed().toStdString()))) {
        const bool ok = c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('_') ||
                        c == QLatin1Char('.') || c == QLatin1Char(' ');
        name += ok ? c : QLatin1Char('_');
    }
    name = name.left(60).trimmed();
    while (name.startsWith(QLatin1Char('.'))) name.remove(0, 1); // no hidden files
    if (name.isEmpty()) name = QStringLiteral("part");
    return QStringLiteral("%1_%2x%3x%4").arg(name, mm(length), mm(width), mm(thickness));
}

CncJobList cncJobs(const domain::Model& model, int modelErrors) {
    CncJobList list;
    list.model = std::make_shared<const domain::Model>(model);
    list.modelErrors = modelErrors;
    struct Group {
        std::size_t assembly, part;
        QStringList ids;
    };
    std::vector<Group> groups;
    const auto& assemblies = list.model->assemblies;
    for (std::size_t a = 0; a < assemblies.size(); ++a)
        for (std::size_t p = 0; p < assemblies[a].parts.size(); ++p) {
            const domain::Part& part = assemblies[a].parts[p];
            if (domain::isBoughtIn(part)) continue;
            if (!cam::needsContourRouting(part) &&
                std::none_of(part.operations.begin(), part.operations.end(), onFaceAB))
                continue;
            auto it = std::find_if(groups.begin(), groups.end(), [&](const Group& g) {
                return sameParts(assemblies[g.assembly].parts[g.part], part);
            });
            if (it == groups.end()) it = groups.insert(groups.end(), Group{a, p, {}});
            it->ids << qs(part.id.str());
        }
    QSet<QString> used;
    for (const Group& g : groups) {
        const domain::Part& part = assemblies[g.assembly].parts[g.part];
        auto has = [&](domain::Face face) {
            return std::any_of(part.operations.begin(), part.operations.end(),
                               [face](const domain::Operation& op) { return domain::faceOf(op) == face; });
        };
        const bool shaped = cam::needsContourRouting(part);
        const bool b = has(domain::Face::B), a = has(domain::Face::A) || !b;
        for (const domain::Face face : {domain::Face::A, domain::Face::B}) {
            if (!(face == domain::Face::A ? a : b)) continue;
            CncJob job;
            job.assembly = g.assembly;
            job.part = g.part;
            job.face = face;
            job.name = part.name.empty() ? qs(part.id.str()) : qs(part.name);
            job.size = QStringLiteral("%1 x %2 x %3").arg(mm(part.length), mm(part.width), mm(part.thickness));
            job.partIds = g.ids;
            job.shaped = shaped;
            job.routesContours = shaped && (face == domain::Face::B || !b);
            const QString stem = cncFileStem(job.name, part.length, part.width, part.thickness) + QStringLiteral("_") +
                                 QString::fromLatin1(domain::toString(face));
            job.fileStem = stem;
            for (int n = 2; used.contains(job.fileStem.toCaseFolded()); ++n)
                job.fileStem = QStringLiteral("%1-%2").arg(stem).arg(n);
            used.insert(job.fileStem.toCaseFolded());
            list.jobs.push_back(std::move(job));
        }
    }
    return list;
}

CncJobList cncJobs(const Session& session) {
    const project::Resolved* resolved = session.resolved();
    if (!resolved) return cncJobs(domain::Model{}, 1);
    return cncJobs(resolved->model, static_cast<int>(std::count_if(resolved->diagnostics.begin(), resolved->diagnostics.end(), [](const auto& d) {
                       return d.severity == core::Severity::Error;
                   })));
}

cam::ToolLibrary cncDemoTools() { return cam::demoToolLibrary(); }

core::Result<cam::ToolLibrary> loadCncTools(const std::filesystem::path& file) {
    auto loaded = formats::loadToolTable(file);
    if (!loaded) return loaded.error();
    std::string errors;
    for (const auto& d : loaded.value().diagnostics)
        if (d.severity == core::Severity::Error) errors += "\n" + d.entityId + ": " + d.message;
    if (!errors.empty())
        return core::makeError(core::ErrorCode::InvalidArgument, "The tool table is not valid:" + errors);
    return formats::toToolLibrary(loaded.value().table);
}

CncResult makeCncResult(const CncJobList& list, const CncJob& job, const CncSettings& settings) {
    const domain::Part& part = list.partOf(job);
    cam::PartProgramRequest request;
    request.faceUp = job.face;
    request.stockOrigin = cam::demoStockOrigin();
    request.stockState = settings.stockState;
    if (job.shaped) request.blankAllowance = settings.blankAllowance;
    request.routeContours = job.routesContours;
    cam::PartProgram program =
        cam::makePartProgram(part, *list.model, cam::demoMachineProfile(), settings.tools, request);

    CncResult r;
    r.status = program.status;
    r.message = engineText(program.message);
    r.contoursDone = static_cast<int>(program.contours.size());
    if (program.generated) {
        const auto& plan = program.generated->plan;
        r.operationsDone = static_cast<int>(plan.machinableNow.size());
        r.otherFace = static_cast<int>(plan.needsOtherSetup.size());
        for (const auto& op : plan.unsupported) {
            const domain::Operation& operation = part.operations[op.index];
            const QString edge =
                onFaceAB(operation) ? QString() : QString::fromLatin1(domain::toString(domain::faceOf(operation)));
            r.skipped.push_back({qs(op.id.str()), edge,
                                 edge.isEmpty() ? qs(op.reason)
                                                : CncTr::tr("on edge %1: needs a horizontal spindle").arg(edge)});
        }
        for (const auto& d : program.generated->diagnostics)
            if (d.code != "cam.setup.needs_other_setup" && d.code != "cam.setup.unsupported" &&
                d.code != "cam.profile.unverified")
                r.warnings << engineText(d.message);
    }
    if (program.simulation) {
        r.seconds = program.simulation->estimatedSeconds;
        r.toolChanges = program.simulation->toolChanges;
        for (const auto& d : program.simulation->diagnostics)
            if (d.severity != core::Severity::Error) r.warnings << engineText(d.message);
    }
    if (program.output) {
        // The file name says when the panel must be clamped BEFORE banding: the same part has a
        // different program afterwards.
        const bool blank = settings.stockState == cam::StockState::SawBlank && !job.shaped;
        r.fileName = job.fileStem + (blank ? QStringLiteral("_blank") : QString()) + qs(program.output->fileExtension);
        r.text = std::move(program.output->text);
    }
    return r;
}

namespace {
std::filesystem::path pathOf(const std::filesystem::path& folder, const QString& name) {
    return folder / std::filesystem::path(name.toStdU16String());
}
} // namespace

QStringList existingCncFiles(const std::vector<const CncResult*>& programs, const std::filesystem::path& folder) {
    QStringList out;
    std::error_code ec;
    for (const CncResult* p : programs)
        if (p && p->ready() && std::filesystem::exists(pathOf(folder, p->fileName), ec)) out << p->fileName;
    return out;
}

core::Result<QStringList> saveCncPrograms(const std::vector<const CncResult*>& programs,
                                          const std::filesystem::path& folder, bool operatorWillCheck) {
    using core::ErrorCode;
    if (!operatorWillCheck)
        return core::makeError(ErrorCode::ConstraintViolation,
                               CncTr::tr("Nothing was written: confirm first that a qualified operator will check the "
                                         "programs.").toStdString());
    if (programs.empty())
        return core::makeError(ErrorCode::InvalidArgument, CncTr::tr("There is no program to write.").toStdString());
    for (const CncResult* p : programs)
        if (!p || !p->ready() || p->fileName.isEmpty())
            return core::makeError(ErrorCode::ConstraintViolation,
                                   CncTr::tr("Nothing was written: one of the programs was refused.").toStdString());
    std::error_code ec;
    if (!std::filesystem::is_directory(folder, ec))
        return core::makeError(ErrorCode::IoError, CncTr::tr("The folder does not exist.").toStdString());
    formats::SaveOptions options;
    options.backupCount = 0;
    QStringList written;
    for (const CncResult* p : programs) {
        if (auto r = formats::atomicWriteFile(pathOf(folder, p->fileName), p->text, options); !r)
            return core::makeError(r.error().code,
                                   (CncTr::tr("%1 could not be written: %2").arg(p->fileName, engineText(r.error().message)) +
                                    QLatin1Char('\n') +
                                    CncTr::tr("Files written before it: %1")
                                        .arg(written.isEmpty() ? CncTr::tr("none") : written.join(QStringLiteral(", "))))
                                       .toStdString());
        written << p->fileName;
    }
    return written;
}

// ------------------------------------------------------------------- texts

QString CncText::faceTitle(domain::Face face) { return QString::fromLatin1(domain::toString(face)); }

QString CncText::done(const CncResult& r) {
    if (!r.ready()) return QStringLiteral("0");
    QString text = r.operationsDone > 0 || r.contoursDone == 0 ? QString::number(r.operationsDone) : QString();
    if (r.contoursDone > 0)
        text += (text.isEmpty() ? QString() : QStringLiteral(" + ")) +
                (r.contoursDone > 1 ? CncTr::tr("outline, %1 cut-outs").arg(r.contoursDone - 1) : CncTr::tr("outline"));
    return text;
}

QString CncText::skipped(const CncResult& r) {
    if (r.skipped.empty()) return QStringLiteral("0");
    QStringList edges;
    const CncSkipped* other = nullptr;
    for (const auto& s : r.skipped) {
        if (s.edge.isEmpty() && !other) other = &s;
        if (!s.edge.isEmpty() && !edges.contains(s.edge)) edges << s.edge;
    }
    edges.sort();
    if (!other)
        return CncTr::tr("%1 on edge %2: horizontal spindle needed").arg(r.skipped.size()).arg(edges.join(QStringLiteral(", ")));
    return QStringLiteral("%1: %2").arg(r.skipped.size()).arg(other->reason);
}

QString CncText::simulation(const CncResult& r) {
    switch (r.status) {
    case cam::PartProgramStatus::Ready: {
        const QString time = CncTr::tr("about %1 min").arg(std::max(0.1, r.seconds / 60.0), 0, 'f', 1);
        return r.warnings.isEmpty()
                   ? CncTr::tr("No errors, %1").arg(time)
                   : CncTr::tr("No errors, warnings: %1, %2").arg(r.warnings.size()).arg(time);
    }
    case cam::PartProgramStatus::Refused: return CncTr::tr("Refused: %1").arg(r.message);
    case cam::PartProgramStatus::NothingToMachine: return CncTr::tr("Nothing this program could machine");
    case cam::PartProgramStatus::SimulationErrors: return CncTr::tr("ERRORS, no file: %1").arg(r.message);
    case cam::PartProgramStatus::PostRefused: return CncTr::tr("Refused: %1").arg(r.message);
    }
    return {};
}

QString CncText::details(const CncJob& job, const CncResult& r) {
    QStringList lines;
    lines << CncTr::tr("%1, face %2 up, %3 pcs: %4")
                 .arg(job.name, faceTitle(job.face)).arg(job.quantity()).arg(job.partIds.join(QStringLiteral(", ")));
    if (!r.ready()) lines << CncTr::tr("No file: %1").arg(r.message);
    if (job.shaped && !job.routesContours)
        lines << CncTr::tr("Run this program first. The outline is routed by the program of face B, after the blank is "
                           "turned over.");
    if (r.otherFace > 0) lines << CncTr::tr("Operations in the program of the other face: %1").arg(r.otherFace);
    for (const auto& s : r.skipped) lines << CncTr::tr("Not possible: %1 – %2").arg(s.operation, s.reason);
    for (const QString& w : r.warnings) lines << CncTr::tr("Warning: %1").arg(w);
    return lines.join(QLatin1Char('\n'));
}

} // namespace fos::app
