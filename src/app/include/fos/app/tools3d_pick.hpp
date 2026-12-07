// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Picking helpers of the interactive 3D tools: the Draw panel plane through the point under the
/// cursor (Tab cycles its normal, Space flips the side the thickness grows to) and a screen-space
/// pick tolerance for the narrow edge faces of panels (an 18 mm edge is a few pixels wide).
/// Widget-free.
///
/// Frame and units: PROJECT frame, mm; screen positions in logical pixels of the 3D view.
#include "fos/app/tools3d_edit.hpp"
#include "fos/geometry/vec.hpp"

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fos::app {

// --- Draw panel plane ------------------------------------------------------------------------

/// Next normal of the Draw panel plane when Tab is pressed: Z (floor) -> Y (front) -> X (side) -> Z.
Axis nextDrawAxis(Axis axis);

/// Drawing plane with normal `axis` through `point`.
/// * `face` given and its normal is `axis`: the face plane, thickness growing away from the part
///   (drawPlaneOnFace) - a panel drawn against the face.
/// * otherwise (the grid, or a plane across a face chosen with Tab): offset = point[axis], the
///   thickness grows towards +axis.
/// `flip` reverses the growth side in both cases.
DrawPlane drawPlaneThrough(geometry::Vec3 point, Axis axis, const PickedFace* face, bool flip);

/// Start of a panel drawn from the right-click menu ("Draw panel here") at the clicked point:
/// on part `partId` (non-empty) the face where `ray` enters the part's box, with its plane
/// (drawPlaneOnFace) and the entry point; on empty space (`partId` empty) the floor Z = 0 where
/// the ray meets it, thickness up. The in-plane coordinates are rounded to `grid` mm (<= 0: not
/// rounded). nullopt when the part is unknown or not axis-aligned, the ray misses it, or (empty
/// space) the ray does not meet the floor.
std::optional<std::pair<DrawPlane, geometry::Vec3>> drawStartFromRay(const project::Resolved& resolved,
                                                                     const geometry::Ray3& ray,
                                                                     const std::string& partId, double grid);

// --- Edge-face pick tolerance ----------------------------------------------------------------

/// The six faces of the part of `face` (same part / item / box), order -X, +X, -Y, +Y, -Z, +Z.
std::vector<PickedFace> partFaces(const PickedFace& face);

/// True for a narrow face of a panel: the smaller side of the face rectangle is the part's
/// smallest box extent (its thickness) and is smaller than the larger side.
bool isEdgeFace(const PickedFace& face);

/// Projects a project-frame point to logical pixels (nullopt: not visible, e.g. behind the eye).
using ScreenProjector = std::function<std::optional<geometry::Vec2>(geometry::Vec3)>;

/// Distance in pixels from `cursor` to the projected face rectangle (0 inside it); nullopt when a
/// corner does not project.
std::optional<double> screenDistanceToFace(const PickedFace& face, geometry::Vec2 cursor,
                                           const ScreenProjector& project);

/// A face under the cursor and the point on it (project frame).
struct FacePick {
    PickedFace face;
    geometry::Vec3 point;
};

/// Face under the cursor with a screen-space tolerance for edge faces.
/// `direct`: the face hit by the cursor ray and `directT` its ray parameter (ignored without a
/// direct hit). `nearby`: one face (any) of every part hit by rays near the cursor (within the
/// tolerance), the direct part included. Candidates are the EDGE faces (isEdgeFace) of these
/// parts that face the viewer (outward normal against `ray.direction`), whose projection is within
/// `tolerancePx` of `cursor` and whose plane the ray meets no farther than the direct hit (+1 mm),
/// so an edge hidden behind the part under the cursor is never taken. The nearest candidate in
/// pixels wins (ties: `nearby` order); its point is the ray's intersection with the face plane
/// clamped into the face rectangle. A direct hit that is itself an edge face is kept. Without a
/// candidate: `direct` (nullopt when there is none).
std::optional<FacePick> pickWithEdgeTolerance(const std::optional<FacePick>& direct, double directT,
                                              const std::vector<PickedFace>& nearby, const geometry::Ray3& ray,
                                              geometry::Vec2 cursor, const ScreenProjector& project,
                                              double tolerancePx);

} // namespace fos::app
