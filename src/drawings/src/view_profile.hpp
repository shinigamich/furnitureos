// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/domain/profile.hpp"
#include "fos/drawings/hlr.hpp"

#include <vector>

/// Private: profile parts (ADR-0010) in assembly views, used by view.cpp.
namespace fos::drawings::detail {

/// Chord tolerance of section arcs in assembly views, mm.
inline constexpr double kProfileViewChordTolerance = 0.1;

/// Feature lines of a profile in its PROFILE frame for a viewer in direction `toViewer`
/// (profile frame, any length): the section outline and holes on both cut surfaces (arcs as
/// chords within `chordTolerance`), a lengthwise line at every sharp section corner (tangent
/// turn > 1 degree) and at the silhouette points of section arcs (where the arc's radius is
/// perpendicular to the viewer direction), each running from the start to the end cut surface.
std::vector<geometry::Edge3> profileLines(const domain::ProfilePart& part, Vec3 toViewer, double chordTolerance);

/// Projected lines of a profile in view coordinates (`toAssembly` = profile frame -> assembly
/// frame). Each line is a hideable HlrEdge at the NEARER depth of its two ends (APPROXIMATION:
/// a line is hidden only where all of it would be); the profile hides nothing. Lines that
/// project to a point are dropped. `fp` receives the projected extent and the depth range; its
/// aspect is Oblique.
void appendProfileLines(const domain::ProfilePart& part, const geometry::Transform& toAssembly, const ViewBasis& basis,
                        std::vector<HlrEdge>& edges, PartFootprint& fp);

} // namespace fos::drawings::detail
