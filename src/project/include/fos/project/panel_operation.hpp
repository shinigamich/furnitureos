// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// USER MACHINING OPERATIONS of a free panel item (project::PanelItem::operations): plain value
/// types the user edits in the panel machining editor. They are stored on the panel item, kept
/// separate from generated operations, and expanded by resolve() into ordinary
/// domain::Operation values (source "user") of the generated part, so production, CAM, drawings
/// and validation use them like any other operation (panel_ops.hpp).
///
/// Frame and units: every position is in the FACE COORDINATES (u, v) of fos/domain/operation.hpp
/// on the finished part (panel frame: X = length, Y = width, Z = thickness), in mm. The extent
/// of a face is (length, width) on A / B, (length, thickness) on L1 / L2 and (width, thickness)
/// on W1 / W2 (machining::faceExtents).
#include "fos/domain/operation.hpp"

#include <string>
#include <variant>

namespace fos::project {

/// A direction in face coordinates.
enum class FaceAxis { U, V };

/// Line boring (e.g. the 32 mm system): `count` holes, the first centred at (u, v), the next
/// ones `pitch` mm further along +axis each.
struct HoleRow {
    domain::Face face = domain::Face::A;
    double u = 37.0, v = 37.0; ///< Centre of the first hole, mm.
    FaceAxis axis = FaceAxis::U;
    double pitch = 32.0;       ///< mm, > 0.
    int count = 2;             ///< 1 ..= kMaxHoleRowCount.
    double diameter = 5.0;     ///< mm, > 0.
    double depth = 13.0;       ///< mm, > 0 unless `through`.
    bool through = false;
    bool operator==(const HoleRow&) const = default;
};

/// Straight groove parallel to a face axis. The centre line runs along `axis` at `offset` mm
/// from the face's minimum edge across the axis (or from the opposite edge when `fromFarEdge`).
/// `fullLength` grooves run over the whole face extent along the axis and follow later changes
/// of the panel size; otherwise they run from `start` to `end` (mm along the axis).
struct PanelGroove {
    domain::Face face = domain::Face::B;
    FaceAxis axis = FaceAxis::U;
    double offset = 20.0;      ///< Centre line distance from the reference edge, mm.
    bool fromFarEdge = false;  ///< Measure `offset` from the maximum edge (v = extent - offset).
    bool fullLength = true;
    double start = 0.0, end = 0.0; ///< Along the axis, mm (only when !fullLength; start != end).
    double width = 4.0;        ///< mm, > 0.
    double depth = 8.0;        ///< mm, > 0.
    bool operator==(const PanelGroove&) const = default;
};

/// Axis-aligned rectangular pocket (or rectangular cut-out when `through`) with its minimum
/// corner at (u, v). `cornerRadius` rounds its four inner corners (domain::Pocket::cornerRadius).
struct RectPocket {
    domain::Face face = domain::Face::A;
    double u = 50.0, v = 50.0;      ///< Minimum corner, mm.
    double sizeU = 100.0, sizeV = 50.0; ///< mm, > 0.
    double depth = 5.0;             ///< mm, > 0 unless `through`.
    bool through = false;
    double cornerRadius = 0.0;      ///< mm, >= 0 and <= half the smaller size.
    bool operator==(const RectPocket&) const = default;
};

/// domain::Hole = one hole (face, centre, diameter, depth, through) taken over unchanged.
/// domain::Groove = a FREE groove: any straight centre line (u1, v1) - (u2, v2), taken over
/// unchanged (e.g. a generated groove kept exactly by "Convert to panels", explode.hpp).
/// domain::Pocket = a FREE pocket: any counter-clockwise polygon (>= 3 points) taken over
/// unchanged (e.g. a grip pocket whose contour does not start at its minimum corner).
using PanelOperationShape =
    std::variant<domain::Hole, HoleRow, PanelGroove, RectPocket, domain::Groove, domain::Pocket>;

/// One user operation. `id` is unique within the panel (e.g. "u1"); `note` is free text copied
/// to the generated domain::Operation::note.
struct PanelOperation {
    std::string id;
    PanelOperationShape shape;
    std::string note;
    bool operator==(const PanelOperation&) const = default;
};

/// Upper bounds checked on edit and on load (bound the work a file can request).
inline constexpr int kMaxHoleRowCount = 1000;
inline constexpr std::size_t kMaxPanelOperations = 2000;

} // namespace fos::project
