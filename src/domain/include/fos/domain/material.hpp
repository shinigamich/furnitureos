// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/domain/ids.hpp"

#include <cstdint>
#include <map>
#include <string>

namespace fos::domain {

/// sRGB colour used for display only.
struct Color {
    std::uint8_t r = 200, g = 200, b = 200;
    bool operator==(const Color&) const = default;
};

/// Glass = bought-in glass panes (cut to size by the supplier, not on the saw).
enum class MaterialKind { Particleboard, Mdf, Hdf, Plywood, SolidWood, Other, Glass };

/// Sheet (board) material. Lengths in mm, costs in the project currency.
struct Material {
    MaterialId id;
    std::string name;
    std::string manufacturer;
    std::string code;           ///< Manufacturer / supplier decor code.
    std::string supplier;
    MaterialKind kind = MaterialKind::Particleboard;
    double thickness = 18.0;
    double sheetLength = 2800.0; ///< Stock sheet size along the grain (if any).
    double sheetWidth = 2070.0;
    bool hasGrain = false;       ///< True for decors/veneers with a visible direction (runs along sheetLength).
    Color color;
    std::string texture;         ///< Optional texture reference (relative path or library key).
    double costPerSheet = 0.0;   ///< 0 = unknown.
    /// Price per square metre of board (project currency); 0 = unknown. Optional alternative to
    /// costPerSheet used by production::quote when materials are priced by area.
    double costPerSquareMeter = 0.0;
    /// Board density in kg/m3; 0 = unknown. Optional; used by production::packingList to
    /// compute package weights (never guessed when unknown).
    double density = 0.0;
    bool available = true;
    std::map<std::string, std::string> custom; ///< User-defined properties (always preserved).
};

enum class EdgeBandKind { Abs, Pvc, Melamine, Veneer, SolidWood, Other };

struct EdgeBand {
    EdgeBandId id;
    std::string name;
    std::string manufacturer;
    std::string code;
    EdgeBandKind kind = EdgeBandKind::Abs;
    double thickness = 2.0;  ///< Added to the panel edge.
    double width = 22.0;     ///< Tape width (must cover the board thickness).
    Color color;
    double costPerMeter = 0.0;
    /// Pre-milling allowance (ADR-0004), mm per banded edge, >= 0: board the edgebander mills off
    /// before gluing this band. The saw blank is larger by it on every edge carrying the band.
    double preMillAllowance = 0.0;
    std::map<std::string, std::string> custom;

    /// How far the saw edge lies INSIDE the finished edge: thickness - preMillAllowance. Negative
    /// when more board is milled off than the band adds: the blank is then larger than the
    /// finished part on that edge.
    double blankInset() const noexcept { return thickness - preMillAllowance; }
};

const char* toString(MaterialKind k) noexcept;
const char* toString(EdgeBandKind k) noexcept;

} // namespace fos::domain
