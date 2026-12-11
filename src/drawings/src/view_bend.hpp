// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/drawings/hlr.hpp"

#include <vector>

/// Private: bent parts (ADR-0009) in assembly views, used by view.cpp.
namespace fos::drawings::detail {

/// Chord tolerance of the bent outline in assembly views, mm.
inline constexpr double kBentViewChordTolerance = 0.1;

/// Feature lines of a bent part in its PART frame for a viewer in direction `toViewer` (part
/// frame, any length): the long edges and end rectangles of domain::bentPartMesh(part, tol) and
/// the silhouette generators of faces A and B (lines across the width where a face turns away
/// from the viewer; station interpolated linearly between tessellation stations).
std::vector<geometry::Edge3> bentPartLines(const domain::Part& part, Vec3 toViewer, double chordTolerance);

/// Projected lines of a bent part (domain::isBent) in view coordinates: the tessellated long
/// edges and end rectangles of domain::bentPartMesh(part, kBentViewChordTolerance), plus the
/// silhouette generators of faces A and B (the lines across the width where a face turns away
/// from the viewer; station interpolated linearly between tessellation stations). Each line is a
/// hideable HlrEdge at the NEARER depth of its two ends (APPROXIMATION: a line is hidden only
/// where all of it would be). Lines that project to a point are dropped. `fp` receives the
/// projected extent and the depth range; its aspect is Oblique.
void appendBentPartLines(const domain::Part& part, const ViewBasis& basis, std::vector<HlrEdge>& edges,
                         PartFootprint& fp);

} // namespace fos::drawings::detail
