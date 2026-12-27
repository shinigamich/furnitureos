// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// File > CNC programs: the machinable parts of the open project (identical parts grouped, one
/// program per face), their programs and the export to a folder. Widget-free. The chain itself is
/// cam::makePartProgram(), the one `fos cam` uses, with the same FICTIONAL demo machine: every
/// program is UNVERIFIED and a program whose simulation has an error never becomes a file.
#include "fos/cam/part_program_status.hpp"
#include "fos/cam/setup.hpp"
#include "fos/cam/tool.hpp"
#include "fos/core/result.hpp"
#include "fos/domain/model.hpp"

#include <QString>
#include <QStringList>

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace fos::app {

class Session;

/// One program: one face of one group of identical parts.
struct CncJob {
    std::size_t assembly = 0, part = 0; ///< Representative part in CncJobList::model.
    domain::Face face = domain::Face::A;
    QString name;             ///< Part name (its id when unnamed).
    QString size;             ///< "720 x 560 x 18", finished size, mm.
    QStringList partIds;      ///< Every part of the group; their count is the quantity.
    bool shaped = false;      ///< Outline (and cut-outs) routed.
    /// Shaped part machined on both faces: only the program of face B routes the outline, so that
    /// the part is still its rectangular blank when it is turned over.
    bool routesContours = false;
    QString fileStem;         ///< Unique in the list (ignoring case), without stock suffix and extension.
    int quantity() const { return static_cast<int>(partIds.size()); }
};

/// Snapshot of the project for the dialog. Immutable once made: programs may be computed from it
/// on another thread while the project is edited.
struct CncJobList {
    std::shared_ptr<const domain::Model> model;
    std::vector<CncJob> jobs; ///< Model order; face A before face B.
    int modelErrors = 0;      ///< Errors of the resolved project: parts may be missing.
    const domain::Part& partOf(const CncJob& job) const { return model->assemblies[job.assembly].parts[job.part]; }
};

/// Parts with a hole, groove or pocket on face A or B, or with a routed outline. Bought-in parts
/// (glass) are left out. Parts are identical when name, material, finished size, edge bands, shape,
/// bend and every operation agree (ids and operation sources are ignored).
CncJobList cncJobs(const domain::Model& model, int modelErrors = 0);
/// cncJobs() of the Session's resolved model; an empty list when it could not be resolved.
CncJobList cncJobs(const Session& session);

struct CncSettings {
    cam::StockState stockState = cam::StockState::FinishedPanel; ///< Rectangular parts.
    double blankAllowance = cam::kDefaultBlankAllowance;         ///< Shaped parts, mm per side.
    cam::ToolLibrary tools;                                      ///< See cncDemoTools(), loadCncTools().
};

/// The fictional demo tool library of `fos cam`.
cam::ToolLibrary cncDemoTools();
/// A `.fostools` table as CAM tools. The error lists the findings of an invalid table.
core::Result<cam::ToolLibrary> loadCncTools(const std::filesystem::path& file);

struct CncSkipped {
    QString operation; ///< Operation id.
    QString edge;      ///< "L1", ... for an operation on an edge face, else empty.
    QString reason;
};

struct CncResult {
    cam::PartProgramStatus status = cam::PartProgramStatus::Refused;
    QString message;                 ///< Why there is no program (engine text, English); empty when ready.
    int operationsDone = 0;          ///< Holes, grooves and pockets in this program.
    int contoursDone = 0;            ///< Routed outline and cut-outs.
    int otherFace = 0;               ///< Operations left to the program of the other face.
    std::vector<CncSkipped> skipped; ///< Not possible in any program of this list.
    QStringList warnings;            ///< Engine text, English (without the profile notice).
    double seconds = 0;              ///< Estimate, no acceleration.
    int toolChanges = 0;
    QString fileName;                ///< Empty unless ready.
    std::string text;                ///< Empty unless ready.
    bool ready() const { return status == cam::PartProgramStatus::Ready && !text.empty(); }
};

/// Computes one program. Thread safe: reads only its arguments.
CncResult makeCncResult(const CncJobList& list, const CncJob& job, const CncSettings& settings);

/// "<name>_<L>x<W>x<T>": the name in ASCII (core::toAscii, controls read nothing else reliably),
/// everything a file system refuses becomes '_', the name is cut to 60 characters.
QString cncFileStem(const QString& partName, double length, double width, double thickness);

/// Files of `programs` that already exist in `folder`.
QStringList existingCncFiles(const std::vector<const CncResult*>& programs, const std::filesystem::path& folder);

/// Writes one file per program (formats::atomicWriteFile, replacing existing files) and returns
/// their names. Refused without writing anything: `operatorWillCheck` false, no program, a program
/// that is not ready, a missing folder. When a file cannot be written the error names it and the
/// files written before it.
core::Result<QStringList> saveCncPrograms(const std::vector<const CncResult*>& programs,
                                          const std::filesystem::path& folder, bool operatorWillCheck);

/// Texts of the dialog.
struct CncText {
    static QString faceTitle(domain::Face face);
    /// "12 done", "12 + outline", "outline", ...
    static QString done(const CncResult& result);
    /// "0", "6 on edge W1, W2: horizontal spindle needed", or the count with the first reason.
    static QString skipped(const CncResult& result);
    static QString simulation(const CncResult& result);
    /// Full text of one program: what is not possible and why, warnings, part ids.
    static QString details(const CncJob& job, const CncResult& result);
};

} // namespace fos::app
