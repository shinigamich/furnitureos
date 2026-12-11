// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/core/result.hpp"
#include "fos/domain/part.hpp"

#include <optional>
#include <vector>

/// Private: triangles of one part in its PART frame, tagged with the surface they belong to.
namespace fos::render::detail {

struct PartTriangle {
    geometry::Vec3 a, b, c;
    geometry::Vec3 normal;            ///< Outward unit normal (part frame).
    bool cap = false;                 ///< Face A or B.
    const std::optional<domain::EdgeBandId>* band = nullptr; ///< Edge band slot of a narrow edge (nullptr: none, e.g. a cut-out).
    /// Bent parts (ADR-0009): local texture frame (part frame). Faces A/B: along the bent length
    /// and the width; sides: along the length and the thickness; ends: width and thickness.
    /// `uvOrigin` makes the coordinate along the length the developed station near this
    /// triangle. Unset (false) for flat parts: the part frame axes are used.
    bool localFrame = false;
    geometry::Vec3 lengthAxis{}, widthAxis{}, uvOrigin{};
};

/// Box parts: 12 triangles from geometry::makeBox with the bands of L1/L2/W1/W2.
std::vector<PartTriangle> boxTriangles(const domain::Part& part);

/// Contoured parts: outline + cut-outs tessellated at `chordTolerance` and extruded. Errors when
/// the outline cannot be triangulated.
core::Result<std::vector<PartTriangle>> shapedTriangles(const domain::Part& part, double chordTolerance);

/// Bent parts (ADR-0009): the swept body of domain::bentPartMesh(part, chordTolerance). Caps are
/// the triangles whose flat normal is +-Z (with a local texture frame), the narrow faces carry
/// the band of L1 / L2 (sides) and W1 / W2 (ends). Normals are the triangles' own (faceted).
std::vector<PartTriangle> bentTriangles(const domain::Part& part, double chordTolerance);

} // namespace fos::render::detail
