// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// View-model of the "Bend" section of a free panel (ADR-0009, project/bend.hpp): the values a
/// maker enters for a bent panel (radius and the surface it is measured on, angle, which face is
/// inside, straights before and after the bend, the layer whose length is the flat blank) and
/// their conversion to a commands::setPanelBend call. Values are plain numbers (mm, degrees;
/// "12,5" and a trailing "mm" / "°" are accepted); the domain judges the geometry
/// (domain::checkBend), the app only parses.
#include "fos/project/bend.hpp"

#include <QString>

#include <optional>
#include <string>

namespace fos::app {

class Session;

/// Everything the Bend section holds.
struct BendInput {
    bool bent = false;
    QString radius;                         ///< mm.
    QString angle = QStringLiteral("90");   ///< Degrees.
    QString straightBefore = QStringLiteral("0");
    /// Lead-out, mm. Empty = keep the panel's length (the lead-out follows from it).
    QString straightAfter = QStringLiteral("0");
    domain::BendDirection direction = domain::BendDirection::TowardA;
    domain::BendSurface radiusOn = domain::BendSurface::Inner;
    domain::BendSurface developedOn = domain::BendSurface::Neutral;
    bool operator==(const BendInput&) const = default;
};

/// Rows for a stored bend (nullopt = flat panel: not bent, default values, empty radius).
/// Numbers are written with core::formatLength (the stored lead-out rounded the same way).
BendInput bendInput(const std::optional<project::PanelBendInfo>& info);

/// What setPanelBend needs.
struct BendRequest {
    std::optional<domain::PartBend> bend; ///< nullopt = remove the bend.
    std::optional<double> straightAfter;  ///< nullopt = keep the length.
    bool operator==(const BendRequest&) const = default;
};

/// Parses the rows. Not bent -> no bend. Errors (InvalidArgument, translated, naming the field
/// and the text): radius, angle or straight before empty or not a plain number; a lead-out that
/// is not a plain number. Everything geometric (radius too small, angle above 180 degrees,
/// straights that do not fit) is left to domain::checkBend via the command.
core::Result<BendRequest> bendRequest(const BendInput& input);

/// Parses and runs commands::setPanelBend for panel item `itemId` (one undo step).
core::Result<void> applyBend(Session& session, const std::string& itemId, const BendInput& input);

/// Read-only line under the fields, e.g. "Flat blank 635.4 mm; arc 485.4 mm on the neutral layer;
/// lead-out 50 mm" (translated). Empty for a flat panel.
QString bendSummary(const std::optional<project::PanelBendInfo>& info);

/// Translated names of the enum values for the combo boxes.
QString bendSurfaceText(domain::BendSurface surface);
QString bendDirectionText(domain::BendDirection direction);

} // namespace fos::app
