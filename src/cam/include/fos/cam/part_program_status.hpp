// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// The part of part_program.hpp that user interfaces need in their headers. Kept apart because
/// postprocessor.hpp (Postprocessor::emit) cannot be included after Qt headers, whose `emit` is a macro.

namespace fos::cam {

/// mm per side of the blank of a shaped part when the caller gives no allowance.
inline constexpr double kDefaultBlankAllowance = 10.0;

enum class PartProgramStatus {
    Ready,            ///< `output` holds the text.
    Refused,          ///< No toolpath: `message` says why (generateProgram, or a wrong request).
    NothingToMachine, ///< No operation of this face can be machined and nothing is routed.
    SimulationErrors, ///< The simulation reports errors: no text.
    PostRefused,      ///< The postprocessor refuses: no text.
};

} // namespace fos::cam
