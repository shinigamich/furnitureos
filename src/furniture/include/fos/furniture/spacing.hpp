// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Board positions of a spacing rule (definition.hpp SpacingRule; README "Shelves and dividers
/// by rule"). Pure function used by the interior generator and by the free-panel tools of the
/// desktop application. Lengths in mm.
#include "fos/core/result.hpp"
#include "fos/furniture/definition.hpp"

#include <string>
#include <vector>

namespace fos::furniture {

/// Offsets of the boards a rule places across a span of `span` mm with boards `thickness` mm
/// thick: entry i (ascending) is the distance from the start of the span to the NEAR face of
/// board i. Every clear gap (before the first board, between boards, after the last) is > 0.
///   Count:     clear = (span - n * T) / (n + 1); offset_i = i * clear + (i - 1) * T (i = 1..n).
///   Step:      n = the largest n with n * step < span; offset_k = k * step - T.
///   MinGap:    n = the largest n with (span - n * T) / (n + 1) >= minGap; then as Count.
///   Positions: the given offsets.
/// More than `maxBoards` boards is refused. Errors (InvalidArgument for bad rule values,
/// ConstraintViolation when the boards do not fit), the message starting with `what` and naming
/// the numbers: non-finite or non-positive span / thickness, negative count, Step not greater
/// than the thickness, MinGap not positive, positions not finite / not ascending / leaving a
/// clear gap <= 0 / not inside the span, Count boards that leave no clear gap.
core::Result<std::vector<double>> spacingOffsets(const SpacingRule& rule, double span, double thickness,
                                                 int maxBoards, const std::string& what);

/// Short English description of a rule for messages: "3 evenly", "every 320 mm",
/// "as many as fit with >= 250 mm clear", "at 300, 650 mm".
std::string describe(const SpacingRule& rule);

} // namespace fos::furniture
