// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// What OpenGL the 3D viewport needs, and a start-up probe of what the system provides.
/// The application uses probeOpenGl() before its main window exists to decide whether Qt
/// must load the software OpenGL renderer (Windows: opengl32sw.dll, Mesa llvmpipe), and
/// ViewportWidget::glInfo() for Help > About.
#include <QString>

namespace fos::viewport {

/// Minimum desktop OpenGL version of the renderer (GLSL 330 shaders).
inline constexpr int kRequiredGlMajor = 3;
inline constexpr int kRequiredGlMinor = 3;

/// Description of an OpenGL context (or of the failure to create one).
struct GlInfo {
    bool contextCreated = false; ///< A context was created and made current.
    bool openGles = false;       ///< OpenGL ES instead of desktop OpenGL.
    int major = 0, minor = 0;    ///< Version of the created context.
    QString vendor, renderer, version, glslVersion; ///< glGetString() texts (empty when unknown).
    QString error;               ///< Why no context could be created (empty otherwise).
};

/// True when `info` describes a desktop OpenGL context of at least
/// kRequiredGlMajor.kRequiredGlMinor (the version the renderer needs).
bool meetsViewportRequirement(const GlInfo& info);

/// Creates a QOffscreenSurface and a QOpenGLContext with the viewport's request (3.3 core
/// profile) and reads the version and the GL_VENDOR / GL_RENDERER / GL_VERSION /
/// GL_SHADING_LANGUAGE_VERSION strings. Needs a QGuiApplication; on platforms without OpenGL
/// ("offscreen", "minimal") it returns contextCreated = false with the reason in `error`.
GlInfo probeOpenGl();

/// Fills an info record from the CURRENT context (glGetString and the context format);
/// contextCreated = false with an error when no context is current.
GlInfo currentGlInfo();

/// Plain English, one fact per line, for copying into a bug report, e.g.
/// "OpenGL: 4.5\nVendor: Mesa\nRenderer: llvmpipe (LLVM 15.0.7, 256 bits)\n
///  Version string: 4.5 (Core Profile) Mesa 23.2.1\nGLSL: 4.50", or "OpenGL: unavailable (reason)".
QString glInfoText(const GlInfo& info);

} // namespace fos::viewport
