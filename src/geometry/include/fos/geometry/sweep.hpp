// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/geometry/mesh.hpp"
#include "fos/geometry/transform.hpp"

#include <vector>

/// A rectangular cross-section swept along a sequence of rigid section frames: the display and
/// export body of a bent panel (ADR-0009). DERIVED presentation geometry, mm.
namespace fos::geometry {

/// Result of makeSweptBox(). Vertex order (4 vertices per quad, two triangles per quad):
///   1. face z = height ("top"): one quad per span, vertex normals = section frame +Z (smooth);
///   2. face z = 0 ("bottom"): one quad per span, vertex normals = section frame -Z (smooth);
///   3. side y = 0: one quad per span, normal = frame -Y (flat);
///   4. side y = width: one quad per span, normal = frame +Y (flat);
///   5. start cap (station 0): one quad, normal -X of the first frame;
///   6. end cap (last station): one quad, normal +X of the last frame.
/// A span is the piece between two consecutive stations.
struct SweptBox {
    TriangleMesh mesh;              ///< Closed, outward (CCW seen from outside); watertight.
    std::vector<Vec3> flatPositions; ///< Per mesh vertex: the unswept point (station, y, z).
    std::vector<Vec3> flatNormals;   ///< Per mesh vertex: the unswept face normal (+-X, +-Y, +-Z).
    /// Feature edges: the four long edges as polylines (one segment per span) and the two end
    /// rectangles. No lines across the faces at the stations (smooth bend).
    std::vector<Edge3> edges;
};

/// Sweeps the rectangle [0,width] x [0,height] (section coordinates y, z) through `frames`:
/// the section point (y, z) at station i is frames[i].applyPoint({0, y, z}). `stations` are the
/// developed positions of the frames (only stored in flatPositions). Every point is computed
/// once, so vertices shared by two faces are bit-identical.
/// Returns an EMPTY result when fewer than 2 frames are given, the sizes differ, or width/height
/// are not finite and > 0. The frames must be rigid and the sweep must not fold back on itself
/// (the caller's responsibility: consecutive frames turn by less than 180 degrees).
SweptBox makeSweptBox(const std::vector<double>& stations, const std::vector<Transform>& frames, double width,
                      double height);

} // namespace fos::geometry
