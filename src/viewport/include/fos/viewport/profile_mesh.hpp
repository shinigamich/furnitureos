// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/core/result.hpp"
#include "fos/domain/profile.hpp"
#include "fos/viewport/shape_mesh.hpp"

/// Display meshes of PROFILE parts (ADR-0010): the section outline (with its holes) extruded
/// along the profile X axis between the two end-cut surfaces. Presentation geometry only, in
/// the PROFILE frame (mm): x along the length, y = section u, z = section v.
namespace fos::viewport {

/// Chord tolerance of profile meshes: clamp(max(width, height) / 3000, 0.01, 0.2) mm of the
/// section bounding box (sections are small, so the arcs are smooth at any zoom).
double profileChordTolerance(const domain::ProfilePart& part) noexcept;

/// The section extruded with makeShapedPartGeometry and stretched along X so that every vertex
/// of the start cap lies on the start cut surface (x = domain::profileStartX) and every vertex of
/// the end cap on the end cut surface (x = domain::profileEndX): square ends are planes x = 0
/// and x = length, mitred ends the inclined planes. Each wall quad stays planar (it contains
/// the X direction), so the mesh is closed and outward-oriented; normals are recomputed per
/// face. `wallSegment` and `capVertexCount` are those of makeShapedPartGeometry. Feature edges:
/// the outline at both cut surfaces plus the lengthwise edges at sharp section corners.
/// Errors: an invalid part (domain::validateProfilePart) or a triangulation failure.
core::Result<ShapedPartGeometry> makeProfileGeometry(const domain::ProfilePart& part, double chordTolerance);

} // namespace fos::viewport
