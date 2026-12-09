// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/viewport/camera.hpp"
#include "fos/viewport/room_display.hpp"

#include <QMatrix4x4>
#include <QOpenGLBuffer>
#include <QOpenGLExtraFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>

#include <string>
#include <vector>

namespace fos::viewport::detail {

/// Draws the room solids (private to the viewport module; the GL context must be current).
/// Two-sided lambert shading; opaque solids first, then blended ones without depth writes.
class RoomPass : protected QOpenGLExtraFunctions {
public:
    /// Compiles the shader; false (error filled) when it fails.
    bool initialize(std::string& error);
    /// Replaces the solids (cheap CPU copy; the GPU upload happens in draw()).
    void set(std::vector<RoomDisplaySolid> solids, bool hideFacingWalls);
    bool empty() const noexcept { return solids_.empty(); }
    /// Wall pieces whose outward side faces the camera are skipped when hideFacingWalls is set.
    /// Perspective: faces the eye position; orthographic: faces the viewer.
    static bool facesCamera(const RoomDisplaySolid& solid, geometry::Vec3 center, const Camera& camera);
    void draw(const Camera& camera, const QMatrix4x4& view, const QMatrix4x4& proj);
    void destroy();

private:
    struct Range {
        std::size_t first = 0, count = 0;
        geometry::Vec3 center;
        std::size_t solid = 0;
    };
    std::vector<RoomDisplaySolid> solids_;
    bool hide_ = true;
    bool dirty_ = false;
    bool ready_ = false;
    QOpenGLShaderProgram program_;
    QOpenGLVertexArrayObject vao_;
    QOpenGLBuffer vbo_{QOpenGLBuffer::VertexBuffer};
    std::vector<Range> ranges_;
    void upload();
};

} // namespace fos::viewport::detail
