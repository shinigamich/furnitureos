// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/cam/part_program.hpp"

#include "fos/cam/generic_iso.hpp"
#include "fos/core/units.hpp"

namespace fos::cam {

Setup partProgramSetup(const domain::Part& part, const domain::Model& model, const PartProgramRequest& request) {
    Setup setup;
    setup.faceUp = request.faceUp;
    setup.stockOrigin = request.stockOrigin;
    if (needsContourRouting(part)) setup.blankAllowance = request.blankAllowance.value_or(kDefaultBlankAllowance);
    setup.stockState = request.stockState;
    setup.model = &model;
    return setup;
}

PartProgram makePartProgram(const domain::Part& part, const domain::Model& model, const MachineProfile& machine,
                            const ToolLibrary& tools, const PartProgramRequest& request) {
    PartProgram r;
    r.shaped = needsContourRouting(part);
    r.setup = partProgramSetup(part, model, request);
    if (!r.shaped && request.blankAllowance.value_or(0) > 0) {
        r.message = "A blank allowance applies to shaped (routed) parts only; '" + part.name +
                    "' is rectangular and is sawn to size.";
        return r;
    }
    CamOptions options;
    options.model = &model;
    options.peckDepth = request.peckDepth;
    options.routeContours = request.routeContours;
    SimulationOptions simOptions;
    simOptions.model = &model;
    simOptions.expectContours = request.routeContours;

    auto generated = generateProgram(part, r.setup, machine, tools, options);
    if (!generated) {
        r.message = generated.error().message;
        return r;
    }
    r.generated = std::move(generated).value();
    if (r.shaped && request.routeContours)
        if (auto frame = makeSetupFrame(part, r.setup))
            if (auto targets = contourTargets(part, frame.value(), &model)) r.contours = std::move(targets).value();
    if (r.generated->plan.machinableNow.empty() && r.contours.empty()) {
        r.status = PartProgramStatus::NothingToMachine;
        r.message = std::string("There is nothing to machine on face ") + domain::toString(request.faceUp) + " of '" +
                    part.name + "'.";
        return r;
    }

    // Postprocessor::generate() runs the independent simulation itself and refuses on any error.
    const GenericIsoPostprocessor post;
    const PostInput input{r.generated->program, part, r.setup, machine, tools};
    auto emitted = post.generate(input, simOptions);
    if (emitted) {
        r.simulation = emitted.value().simulation;
        r.output = std::move(emitted).value();
        r.status = PartProgramStatus::Ready;
        return r;
    }
    r.simulation = simulate(r.generated->program, part, r.setup, machine, tools, simOptions); // the full list
    r.status = r.simulation->hasErrors() ? PartProgramStatus::SimulationErrors : PartProgramStatus::PostRefused;
    r.message = emitted.error().message;
    return r;
}

} // namespace fos::cam
