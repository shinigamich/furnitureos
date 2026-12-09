// SPDX-License-Identifier: AGPL-3.0-only
#include "room_pass.hpp"

#include <algorithm>
#include <cmath>

namespace fos::viewport::detail {
namespace {

const char* const kVs = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColor;
uniform mat4 uMvp;
uniform vec3 uLightDir;
out vec3 vColor;
void main() {
    float l = 0.55 + 0.45 * abs(dot(normalize(aNormal), uLightDir));
    vColor = aColor * l;
    gl_Position = uMvp * vec4(aPos, 1.0);
}
)";

const char* const kFs = R"(#version 330 core
in vec3 vColor;
uniform float uAlpha;
out vec4 fragColor;
void main() { fragColor = vec4(vColor, uAlpha); }
)";

struct Vertex {
    float p[3], n[3], c[3];
};

} // namespace

bool RoomPass::initialize(std::string& error) {
    initializeOpenGLFunctions();
    program_.removeAllShaders();
    if (!program_.addShaderFromSourceCode(QOpenGLShader::Vertex, kVs) ||
        !program_.addShaderFromSourceCode(QOpenGLShader::Fragment, kFs) || !program_.link()) {
        error = "Viewport: the room shader failed: " + program_.log().toStdString();
        return false;
    }
    vao_.create();
    vbo_.create();
    vbo_.setUsagePattern(QOpenGLBuffer::StaticDraw);
    ready_ = true;
    dirty_ = true;
    return true;
}

void RoomPass::set(std::vector<RoomDisplaySolid> solids, bool hideFacingWalls) {
    solids_ = std::move(solids);
    hide_ = hideFacingWalls;
    dirty_ = true;
}

bool RoomPass::facesCamera(const RoomDisplaySolid& s, geometry::Vec3 c, const Camera& camera) {
    if (!s.outward) return false;
    geometry::Vec3 to;
    if (camera.projection() == CameraProjection::Orthographic) {
        const auto d = camera.viewDirection();
        to = {-d.x, -d.y, -d.z};
    } else {
        const auto e = camera.eye();
        to = {e.x - c.x, e.y - c.y, e.z - c.z};
    }
    return s.outward->x * to.x + s.outward->y * to.y > 1e-9;
}

void RoomPass::upload() {
    std::vector<Vertex> verts;
    ranges_.clear();
    for (std::size_t si = 0; si < solids_.size(); ++si) {
        const auto& s = solids_[si];
        Range r;
        r.first = verts.size();
        r.solid = si;
        const float cr = s.color.r / 255.f, cg = s.color.g / 255.f, cb = s.color.b / 255.f;
        geometry::Vec3 lo{1e300, 1e300, 1e300}, hi{-1e300, -1e300, -1e300};
        for (const auto idx : s.mesh.indices) {
            const auto& p = s.mesh.positions[idx];
            const auto& n = s.mesh.normals[idx];
            verts.push_back({{float(p.x), float(p.y), float(p.z)}, {float(n.x), float(n.y), float(n.z)}, {cr, cg, cb}});
            lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
            hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
        }
        r.count = verts.size() - r.first;
        r.center = {(lo.x + hi.x) / 2, (lo.y + hi.y) / 2, (lo.z + hi.z) / 2};
        ranges_.push_back(r);
    }
    vao_.bind();
    vbo_.bind();
    vbo_.allocate(verts.data(), static_cast<int>(verts.size() * sizeof(Vertex)));
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, p)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, n)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, c)));
    vbo_.release();
    vao_.release();
    dirty_ = false;
}

void RoomPass::draw(const Camera& camera, const QMatrix4x4& view, const QMatrix4x4& proj) {
    if (!ready_ || solids_.empty()) return;
    if (dirty_) upload();
    program_.bind();
    program_.setUniformValue("uMvp", proj * view);
    program_.setUniformValue("uLightDir", QVector3D(0.35f, 0.55f, 0.76f).normalized());
    vao_.bind();
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(2.0f, 2.0f); // behind the floor grid and coincident part faces
    for (const bool blended : {false, true}) {
        if (blended) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
        }
        for (const auto& r : ranges_) {
            const auto& s = solids_[r.solid];
            if ((s.alpha < 1.0f) != blended || r.count == 0) continue;
            if (hide_ && facesCamera(s, r.center, camera)) continue;
            program_.setUniformValue("uAlpha", s.alpha);
            glDrawArrays(GL_TRIANGLES, static_cast<GLint>(r.first), static_cast<GLsizei>(r.count));
        }
        if (blended) {
            glDisable(GL_BLEND);
            glDepthMask(GL_TRUE);
        }
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
    vao_.release();
    program_.release();
}

void RoomPass::destroy() {
    if (vbo_.isCreated()) vbo_.destroy();
    if (vao_.isCreated()) vao_.destroy();
    program_.removeAllShaders();
    ready_ = false;
}

} // namespace fos::viewport::detail
