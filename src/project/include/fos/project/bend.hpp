// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// BENT free panels (ADR-0009): reading and editing the bend of a panel item in the terms a
/// maker uses (radius, angle, straights before and after the bend). The bend itself lives in
/// furniture::PanelDefinition::bend; the panel's `length` parameter is the developed (flat
/// blank) length, so the straight after the bend is derived from it.
#include "fos/project/commands.hpp"

#include <optional>
#include <string>

namespace fos::project {

/// Bend of a panel item with its derived values (all mm).
struct PanelBendInfo {
    domain::PartBend bend;
    double thickness = 0;      ///< Material thickness of the panel.
    double length = 0;         ///< Developed (flat blank) length = generated Part::length.
    double straightAfter = 0;  ///< domain::bendStraightAfter (may be < 0 only for invalid data).
    double arcLength = 0;      ///< domain::bendArcLength (developed layer).
    bool lengthIsExpression = false; ///< The `length` parameter is an expression (not a constant).
};

/// The bend of panel item `itemId`; nullopt for a flat panel. NotFound / InvalidArgument when the
/// item is missing or is a cabinet; NotFound when the panel's material is not in the library.
core::Result<std::optional<PanelBendInfo>> panelBend(const Project& project, const std::string& itemId);

namespace commands {

/// Sets (or with nullopt removes) the bend of panel item `itemId`, as ONE undoable step.
/// With `straightAfter` the panel's constant `length` parameter is first set to the developed
/// length domain::bendDevelopedLength(bend, thickness, straightAfter), so the lead-out keeps
/// the given value (InvalidArgument when `length` is an expression, or when straightAfter is not
/// finite or < 0). Without it the length is kept and the lead-out follows from it. Removing the
/// bend keeps the length (the same flat blank, now flat). The panel is generated with the new
/// values first: any error (domain::checkBend, a contour on the panel, ...) fails the command and
/// changes nothing. Label "Bend panel {0}" / "Remove bend of panel {0}".
Command setPanelBend(std::string itemId, std::optional<domain::PartBend> bend,
                     std::optional<double> straightAfter = std::nullopt);

} // namespace commands
} // namespace fos::project
