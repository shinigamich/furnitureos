// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// One program for one face of one part, from the part to the (UNVERIFIED) text: set-up, toolpaths,
/// independent simulation, generic ISO postprocessor. The single implementation behind `fos cam`
/// and the desktop dialog "CNC programs", so both refuse the same things.
#include "fos/cam/contour.hpp"
#include "fos/cam/generate.hpp"
#include "fos/cam/part_program_status.hpp"
#include "fos/cam/postprocessor.hpp"
#include "fos/cam/simulate.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace fos::cam {

struct PartProgramRequest {
    domain::Face faceUp = domain::Face::A;
    geometry::Vec3 stockOrigin;
    /// Rectangular parts: finished panel or saw blank. Shaped parts ignore it (setup.hpp).
    StockState stockState = StockState::FinishedPanel;
    /// Shaped parts: mm per side, nullopt = kDefaultBlankAllowance. A value > 0 is refused for a
    /// rectangular part.
    std::optional<double> blankAllowance;
    double peckDepth = 0; ///< CamOptions::peckDepth
    /// Shaped parts: false leaves the outline and the cut-outs to another program (the first of two
    /// programs of a part machined on both faces); the blank then stays rectangular.
    bool routeContours = true;
};

struct PartProgram {
    PartProgramStatus status = PartProgramStatus::Refused;
    std::string message;               ///< English, empty when Ready.
    bool shaped = false;               ///< needsContourRouting(part)
    Setup setup;                       ///< Holds the model pointer passed to makePartProgram().
    std::optional<CamResult> generated;
    std::vector<ContourTarget> contours; ///< Contours this program routes.
    std::optional<SimulationReport> simulation;
    std::optional<PostOutput> output;  ///< Only when Ready.
};

/// Setup of a request (blank allowance only for shaped parts; model as given).
Setup partProgramSetup(const domain::Part& part, const domain::Model& model, const PartProgramRequest& request);

/// Runs the whole chain. Never returns text for a program whose simulation has an error.
/// `model` provides the edge bands; it must outlive the result's `setup`.
PartProgram makePartProgram(const domain::Part& part, const domain::Model& model, const MachineProfile& machine,
                            const ToolLibrary& tools, const PartProgramRequest& request);

} // namespace fos::cam
