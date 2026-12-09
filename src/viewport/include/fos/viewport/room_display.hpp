// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/domain/material.hpp"
#include "fos/geometry/mesh.hpp"

#include <optional>
#include <vector>

namespace fos::viewport {

/// One solid of the room shown in the 3D view (project frame, mm). Display only: it is never
/// picked and does not take part in snapping or measuring.
struct RoomDisplaySolid {
    geometry::TriangleMesh mesh;   ///< World coordinates, flat shaded.
    domain::Color color;
    float alpha = 1.0f;            ///< 1 = opaque; < 1 is blended without depth writes.
    /// Horizontal unit vector pointing out of the room for wall pieces / openings / skirting,
    /// used to hide walls that face the camera (ViewportWidget::setRoom); nullopt for floor / ceiling.
    std::optional<geometry::Vec2> outward;
};

} // namespace fos::viewport
