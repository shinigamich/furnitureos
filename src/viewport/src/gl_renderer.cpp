// SPDX-License-Identifier: AGPL-3.0-only
#include "gl_renderer.hpp"

#include "gl_shaders.hpp"

#include <QOpenGLContext>

#include <algorithm>
#include <cmath>
#include <vector>

namespace fos::viewport::detail {
namespace {

constexpr int kStateTexWidth = 1024;
QMatrix4x4 toQt(const Mat4& m) {
    // QMatrix4x4(const float*) takes row-major values; Mat4 is column-major.
    return QMatrix4x4(m.data()).transposed();
}

bool build(QOpenGLShaderProgram& p, const char* vs, const char* fs, std::string& error) {
    if (!p.addShaderFromSourceCode(QOpenGLShader::Vertex, vs) ||
        !p.addShaderFromSourceCode(QOpenGLShader::Fragment, fs) || !p.link()) {
        error = "Viewport shader compilation failed: " + p.log().toStdString();
        return false;
    }
    return true;
}

struct ColorVertex {
    float x, y, z, r, g, b;
};

} // namespace

GlRenderer::~GlRenderer() = default;

bool GlRenderer::initialize(std::string& error, std::pair<int, int> minimum) {
    ready_ = false;
    QOpenGLContext* ctx = QOpenGLContext::currentContext();
    if (!ctx) {
        error = "Viewport: no current OpenGL context.";
        return false;
    }
    // Basic entry points (glViewport, glClear, ...) exist in every OpenGL version and are used
    // by render() even when the renderer is not ready, so resolve them before any early return.
    initializeOpenGLFunctions();
    const auto fmt = ctx->format();
    if (ctx->isOpenGLES() || fmt.version() < qMakePair(minimum.first, minimum.second)) {
        error = "Viewport needs OpenGL " + std::to_string(minimum.first) + "." + std::to_string(minimum.second) +
                " (desktop); got " + std::string(ctx->isOpenGLES() ? "OpenGL ES " : "OpenGL ") +
                std::to_string(fmt.majorVersion()) + "." + std::to_string(fmt.minorVersion()) +
                ".";
        return false;
    }
    if (!build(meshProgram_, kMeshVs, kMeshFs, error) || !build(lineProgram_, kLineVs, kColorFs, error) ||
        !build(colorProgram_, kColorVs, kColorFs, error) || !build(shadowProgram_, kShadowVs, kShadowFs, error))
        return false;

    for (auto* b : {&meshVbo_, &surfaceVbo_, &meshIbo_, &lineVbo_, &gridVbo_, &triadVbo_, &capVbo_}) {
        b->create();
        b->setUsagePattern(QOpenGLBuffer::StaticDraw);
    }
    capVbo_.setUsagePattern(QOpenGLBuffer::DynamicDraw);
    gridVbo_.setUsagePattern(QOpenGLBuffer::DynamicDraw);
    capVao_.create();
    meshVao_.create();
    lineVao_.create();
    gridVao_.create();
    triadVao_.create();

    meshVao_.bind();
    meshVbo_.bind();
    meshIbo_.bind();
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), nullptr);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), reinterpret_cast<void*>(3 * sizeof(float)));
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), reinterpret_cast<void*>(6 * sizeof(float)));
    // Realistic-mode appearance from the parallel SurfaceVertex buffer (same draw call).
    surfaceVbo_.bind();
    const std::pair<int, int> surf[] = {{3, 0}, {2, 3}, {3, 5}, {1, 8}, {1, 9}}; // (components, offset)
    for (GLuint loc = 3; loc <= 7; ++loc) {
        const auto [count, offset] = surf[loc - 3];
        glEnableVertexAttribArray(loc);
        glVertexAttribPointer(loc, count, GL_FLOAT, GL_FALSE, sizeof(SurfaceVertex),
                              reinterpret_cast<void*>(static_cast<std::size_t>(offset) * sizeof(float)));
    }
    meshVao_.release();

    lineVao_.bind();
    lineVbo_.bind();
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(LineVertex), nullptr);
    glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, sizeof(LineVertex), reinterpret_cast<void*>(3 * sizeof(float)));
    lineVao_.release();

    for (auto [vao, vbo] :
         {std::pair{&gridVao_, &gridVbo_}, std::pair{&triadVao_, &triadVbo_}, std::pair{&capVao_, &capVbo_}}) {
        vao->bind();
        vbo->bind();
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(ColorVertex), nullptr);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(ColorVertex), reinterpret_cast<void*>(3 * sizeof(float)));
        vao->release();
    }
    const ColorVertex triad[6] = {{0, 0, 0, 0.85f, 0.1f, 0.1f}, {1, 0, 0, 0.85f, 0.1f, 0.1f},
                                  {0, 0, 0, 0.1f, 0.65f, 0.1f}, {0, 1, 0, 0.1f, 0.65f, 0.1f},
                                  {0, 0, 0, 0.1f, 0.2f, 0.9f},  {0, 0, 1, 0.1f, 0.2f, 0.9f}};
    triadVbo_.bind();
    triadVbo_.allocate(triad, sizeof(triad));
    triadVbo_.release();

    glGenTextures(1, &stateTexture_);
    glBindTexture(GL_TEXTURE_2D, stateTexture_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenTextures(1, &materialTexture_);
    uploadTextures(MaterialTextures::Layout{});
    if (!roomPass_.initialize(error)) return false;
    ready_ = true;
    return true;
}

void GlRenderer::uploadGeometry(const Scene& scene) {
    if (!ready_) return;
    const auto buf = scene.buildBuffers();
    meshVbo_.bind();
    meshVbo_.allocate(buf.vertices.data(), static_cast<int>(buf.vertices.size() * sizeof(MeshVertex)));
    meshVbo_.release();
    surfaceVbo_.bind();
    surfaceVbo_.allocate(buf.surface.data(), static_cast<int>(buf.surface.size() * sizeof(SurfaceVertex)));
    surfaceVbo_.release();
    uploadTextures(textures_.resolve(scene.textures(), textureDirectory_));
    meshVao_.bind(); // the element buffer binding is VAO state
    meshIbo_.bind();
    meshIbo_.allocate(buf.indices.data(), static_cast<int>(buf.indices.size() * sizeof(std::uint32_t)));
    meshVao_.release();
    lineVbo_.bind();
    lineVbo_.allocate(buf.lines.data(), static_cast<int>(buf.lines.size() * sizeof(LineVertex)));
    lineVbo_.release();
    meshIndexCount_ = static_cast<int>(buf.indices.size());
    lineVertexCount_ = static_cast<int>(buf.lines.size());

    bounds_ = scene.allBounds();
}

void GlRenderer::setGrid(const std::vector<GridLine>& lines, QVector3D minor, QVector3D major) {
    if (!ready_) return;
    std::vector<ColorVertex> v;
    v.reserve(lines.size() * 2);
    for (const auto& l : lines) {
        const QVector3D c = l.major ? major : minor;
        v.push_back({float(l.a.x), float(l.a.y), float(l.a.z), c.x(), c.y(), c.z()});
        v.push_back({float(l.b.x), float(l.b.y), float(l.b.z), c.x(), c.y(), c.z()});
    }
    gridVbo_.bind();
    gridVbo_.allocate(v.data(), static_cast<int>(v.size() * sizeof(ColorVertex)));
    gridVbo_.release();
    gridVertexCount_ = static_cast<int>(v.size());
}

void GlRenderer::uploadTextures(const MaterialTextures::Layout& layout) {
    texLayer_ = layout.layer;
    texAspect_ = layout.aspect;
    const auto layers = static_cast<int>(layout.images.size());
    glBindTexture(GL_TEXTURE_2D_ARRAY, materialTexture_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    if (layers == 0) { // keep the sampler complete: one white texel
        texLayer_.fill(-1);
        texAspect_.fill(1.f);
        const std::uint8_t white[4] = {255, 255, 255, 255};
        glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, 1, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    } else {
        glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, kTextureLayerSize, kTextureLayerSize, layers, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, nullptr);
        for (int l = 0; l < layers; ++l)
            glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, l, kTextureLayerSize, kTextureLayerSize, 1, GL_RGBA,
                            GL_UNSIGNED_BYTE, layout.images[static_cast<std::size_t>(l)].constBits());
        glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    }
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
}

void GlRenderer::uploadState(const Scene& scene, std::optional<std::size_t> hovered) {
    if (!ready_) return;
    const std::size_t n = scene.parts().size();
    const int rows = std::max(1, static_cast<int>((n + kStateTexWidth - 1) / kStateTexWidth));
    std::vector<std::uint8_t> texels(static_cast<std::size_t>(rows) * kStateTexWidth * 4, 0);
    for (std::size_t i = 0; i < n; ++i) {
        const auto& c = scene.parts()[i].color;
        std::uint8_t* t = &texels[i * 4];
        t[0] = c.r;
        t[1] = c.g;
        t[2] = c.b;
        t[3] = static_cast<std::uint8_t>((scene.isVisible(i) ? 1 : 0) | (scene.isSelected(i) ? 2 : 0) |
                                         (hovered == i ? 4 : 0));
    }
    glBindTexture(GL_TEXTURE_2D, stateTexture_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (rows != stateRows_) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kStateTexWidth, rows, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels.data());
        stateRows_ = rows;
    } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, kStateTexWidth, rows, GL_RGBA, GL_UNSIGNED_BYTE, texels.data());
    }
    glBindTexture(GL_TEXTURE_2D, 0);
}

void GlRenderer::render(const Camera& camera, DisplayMode mode, int dw, int dh, double dpr,
                        const std::optional<SectionPlane>& section, const RenderStyle& style) {
    glViewport(0, 0, dw, dh);
    glClearColor(style.background.x(), style.background.y(), style.background.z(), 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    capsDrawn_ = false;
    if (!ready_) return;
    if (style.gradient) drawGradient(style);
    QVector4D clip(0, 0, 0, 1); // always >= 0: nothing clipped
    if (section) {
        const auto e = section->equation();
        clip = QVector4D(float(e[0]), float(e[1]), float(e[2]), float(e[3]));
        glEnable(GL_CLIP_DISTANCE0);
    }
    const bool caps = section && mode != DisplayMode::Wireframe && meshIndexCount_ > 0 && stencilBits() > 0;

    const QMatrix4x4 view = toQt(camera.viewMatrix());
    const QMatrix4x4 proj = toQt(camera.projectionMatrix());
    const QVector3D highlight(kHighlightR / 255.f, kHighlightG / 255.f, kHighlightB / 255.f);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);

    if (style.showGrid && gridVertexCount_ > 0) {
        colorProgram_.bind();
        colorProgram_.setUniformValue("uMvp", proj * view);
        gridVao_.bind();
        glDrawArrays(GL_LINES, 0, gridVertexCount_);
        gridVao_.release();
    }

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, stateTexture_);
    if (style.groundShadow && mode != DisplayMode::Wireframe && meshIndexCount_ > 0) {
        if (section) glDisable(GL_CLIP_DISTANCE0); // the shadow shader writes no clip distance
        drawShadow(proj * view);
        if (section) glEnable(GL_CLIP_DISTANCE0);
    }
    const bool xray = style.xray && mode != DisplayMode::Wireframe && mode != DisplayMode::HiddenLine;
    if (mode != DisplayMode::Wireframe && meshIndexCount_ > 0) {
        // Without caps the inside of cut parts must stay visible (back faces drawn).
        if (!section || caps) glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);
        // Push faces back so that coincident edge lines win the depth test (no z-fighting).
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(1.0f, 1.0f);
        meshProgram_.bind();
        meshProgram_.setUniformValue("uView", view);
        meshProgram_.setUniformValue("uProj", proj);
        meshProgram_.setUniformValue("uState", 0);
        meshProgram_.setUniformValue("uHighlight", highlight);
        meshProgram_.setUniformValue("uLightDir", QVector3D(0.35f, 0.55f, 0.76f).normalized());
        meshProgram_.setUniformValue("uClip", clip);
        meshProgram_.setUniformValue("uRealistic", mode == DisplayMode::Realistic ? 1 : 0);
        meshProgram_.setUniformValue("uTex", 1);
        meshProgram_.setUniformValue("uTexTile", float(kTextureTileMm));
        meshProgram_.setUniformValue("uAlpha", xray ? 0.35f : 1.0f);
        meshProgram_.setUniformValue("uFlat", mode == DisplayMode::HiddenLine ? 1 : 0);
        meshProgram_.setUniformValue("uFlatColor", style.background);
        meshProgram_.setUniformValue("uHover", style.hover);
        meshProgram_.setUniformValueArray("uTexLayer", texLayer_.data(), kMaxTextureLayers);
        meshProgram_.setUniformValueArray("uTexAspect", texAspect_.data(), kMaxTextureLayers, 1);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D_ARRAY, materialTexture_);
        glActiveTexture(GL_TEXTURE0);
        meshVao_.bind();
        if (xray) { // see-through faces: blended, no depth writes (edges stay depth-tested opaque)
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
        }
        glDrawElements(GL_TRIANGLES, meshIndexCount_, GL_UNSIGNED_INT, nullptr);
        if (xray) {
            glDisable(GL_BLEND);
            glDepthMask(GL_TRUE);
        }
        glDisable(GL_POLYGON_OFFSET_FILL);
        glDisable(GL_CULL_FACE);
        if (caps) {
            // Stencil pass: toggle bit 0 for every clipped surface fragment along each pixel ray
            // (no depth test, both facings). Odd parity = the plane point is inside material.
            glEnable(GL_STENCIL_TEST);
            glStencilMask(0x01);
            glClearStencil(0);
            glClear(GL_STENCIL_BUFFER_BIT);
            glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
            glDepthMask(GL_FALSE);
            glDisable(GL_DEPTH_TEST);
            glStencilFunc(GL_ALWAYS, 0, 0x01);
            glStencilOp(GL_KEEP, GL_KEEP, GL_INVERT);
            glDrawElements(GL_TRIANGLES, meshIndexCount_, GL_UNSIGNED_INT, nullptr);
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            glDepthMask(GL_TRUE);
            glEnable(GL_DEPTH_TEST);
        }
        meshVao_.release();
        if (caps) {
            glDisable(GL_CLIP_DISTANCE0);
            drawCaps(*section, proj * view);
            glEnable(GL_CLIP_DISTANCE0);
            glDisable(GL_STENCIL_TEST);
            capsDrawn_ = true;
        }
    }
    if (mode != DisplayMode::Wireframe && !roomPass_.empty()) roomPass_.draw(camera, view, proj);
    if (mode != DisplayMode::Shaded && mode != DisplayMode::Realistic && lineVertexCount_ > 0) {
        lineProgram_.bind();
        lineProgram_.setUniformValue("uView", view);
        lineProgram_.setUniformValue("uProj", proj);
        lineProgram_.setUniformValue("uState", 0);
        lineProgram_.setUniformValue("uHighlight", highlight);
        lineProgram_.setUniformValue("uEdgeColor", mode == DisplayMode::Wireframe || mode == DisplayMode::HiddenLine
                                                       ? style.wireEdge
                                                       : style.edge);
        lineProgram_.setUniformValue("uClip", clip);
        lineVao_.bind();
        glDrawArrays(GL_LINES, 0, lineVertexCount_);
        lineVao_.release();
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    if (section) glDisable(GL_CLIP_DISTANCE0);

    if (!style.showTriad) {
        glViewport(0, 0, dw, dh);
        return;
    }
    // Axis triad (X red, Y green, Z blue) in the bottom-left corner: rotation only.
    const int size = static_cast<int>(std::lround(90 * dpr));
    glViewport(0, 0, size, size);
    glDisable(GL_DEPTH_TEST);
    QMatrix4x4 rot = view;
    rot.setColumn(3, QVector4D(0, 0, 0, 1));
    QMatrix4x4 ortho;
    ortho.ortho(-1.3f, 1.3f, -1.3f, 1.3f, -2.f, 2.f);
    colorProgram_.bind();
    colorProgram_.setUniformValue("uMvp", ortho * rot);
    triadVao_.bind();
    glDrawArrays(GL_LINES, 0, 6);
    triadVao_.release();
    colorProgram_.release();
    glViewport(0, 0, dw, dh);
}

void GlRenderer::drawGradient(const RenderStyle& style) {
    // Full-screen quad in clip space (identity matrix), no depth test or writes.
    const QVector3D t = style.backgroundTop, b = style.backgroundBottom;
    const ColorVertex quad[6] = {{-1, -1, 0, b.x(), b.y(), b.z()}, {1, -1, 0, b.x(), b.y(), b.z()},
                                 {1, 1, 0, t.x(), t.y(), t.z()},   {-1, -1, 0, b.x(), b.y(), b.z()},
                                 {1, 1, 0, t.x(), t.y(), t.z()},   {-1, 1, 0, t.x(), t.y(), t.z()}};
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    colorProgram_.bind();
    colorProgram_.setUniformValue("uMvp", QMatrix4x4());
    capVao_.bind();
    capVbo_.bind();
    capVbo_.allocate(quad, sizeof(quad));
    glDrawArrays(GL_TRIANGLES, 0, 6);
    capVbo_.release();
    capVao_.release();
    colorProgram_.release();
    glDepthMask(GL_TRUE);
}

void GlRenderer::drawShadow(const QMatrix4x4& viewProj) {
    // Just above the grid (z = 0) so the shadow wins the depth test against the grid lines;
    // parts standing on the floor hide it where they touch.
    const bool stencil = stencilBits() > 0;
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    if (stencil) { // each pixel darkened once, however many parts overlap
        glEnable(GL_STENCIL_TEST);
        glStencilMask(0x02);
        glClearStencil(0);
        glClear(GL_STENCIL_BUFFER_BIT);
        glStencilFunc(GL_NOTEQUAL, 0x02, 0x02);
        glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    }
    shadowProgram_.bind();
    shadowProgram_.setUniformValue("uMvp", viewProj);
    shadowProgram_.setUniformValue("uState", 0);
    shadowProgram_.setUniformValue("uShadowZ", 0.5f);
    shadowProgram_.setUniformValue("uColor", QVector4D(0.f, 0.f, 0.f, 0.22f));
    meshVao_.bind();
    glDrawElements(GL_TRIANGLES, meshIndexCount_, GL_UNSIGNED_INT, nullptr);
    meshVao_.release();
    shadowProgram_.release();
    if (stencil) {
        glStencilMask(0xFF);
        glDisable(GL_STENCIL_TEST);
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

int GlRenderer::stencilBits() {
    GLint fbo = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fbo);
    const GLenum attachment = fbo == 0 ? GL_STENCIL : GL_STENCIL_ATTACHMENT;
    GLint type = GL_NONE, bits = 0;
    glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, attachment, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &type);
    if (type != GL_NONE)
        glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, attachment, GL_FRAMEBUFFER_ATTACHMENT_STENCIL_SIZE,
                                              &bits);
    while (glGetError() != GL_NO_ERROR) {
    } // a driver that rejects the query reports no stencil
    return type == GL_NONE ? 0 : bits;
}

void GlRenderer::drawCaps(const SectionPlane& section, const QMatrix4x4& viewProj) {
    // Quad on the plane covering all parts (+10 mm), drawn where the stencil parity is odd.
    if (bounds_.empty()) return;
    const geometry::Vec3 lo = bounds_.min - geometry::Vec3{10, 10, 10}, hi = bounds_.max + geometry::Vec3{10, 10, 10};
    const float r = kCapR / 255.f, g = kCapG / 255.f, b = kCapB / 255.f;
    auto corner = [&](double u, double v) {
        const float p = float(section.position);
        switch (section.axis) {
        case SectionAxis::X: return ColorVertex{p, float(u), float(v), r, g, b};
        case SectionAxis::Y: return ColorVertex{float(u), p, float(v), r, g, b};
        case SectionAxis::Z: break;
        }
        return ColorVertex{float(u), float(v), p, r, g, b};
    };
    double u0 = lo.x, u1 = hi.x, v0 = lo.z, v1 = hi.z; // Y axis: (x, z)
    if (section.axis == SectionAxis::X) u0 = lo.y, u1 = hi.y;
    if (section.axis == SectionAxis::Z) v0 = lo.y, v1 = hi.y;
    const ColorVertex quad[6] = {corner(u0, v0), corner(u1, v0), corner(u1, v1),
                                 corner(u0, v0), corner(u1, v1), corner(u0, v1)};
    glStencilFunc(GL_EQUAL, 1, 0x01);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    colorProgram_.bind();
    colorProgram_.setUniformValue("uMvp", viewProj);
    capVao_.bind();
    capVbo_.bind();
    capVbo_.allocate(quad, sizeof(quad));
    glDrawArrays(GL_TRIANGLES, 0, 6);
    capVbo_.release();
    capVao_.release();
}

void GlRenderer::destroy() {
    if (stateTexture_) glDeleteTextures(1, &stateTexture_);
    stateTexture_ = 0;
    if (materialTexture_) glDeleteTextures(1, &materialTexture_);
    materialTexture_ = 0;
    for (auto* b : {&meshVbo_, &surfaceVbo_, &meshIbo_, &lineVbo_, &gridVbo_, &triadVbo_, &capVbo_}) b->destroy();
    for (auto* v : {&meshVao_, &lineVao_, &gridVao_, &triadVao_, &capVao_}) v->destroy();
    meshProgram_.removeAllShaders();
    lineProgram_.removeAllShaders();
    colorProgram_.removeAllShaders();
    shadowProgram_.removeAllShaders();
    roomPass_.destroy();
    ready_ = false;
}

} // namespace fos::viewport::detail
