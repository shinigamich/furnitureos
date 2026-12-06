// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/viewport/gl_support.hpp"

#include <QGuiApplication>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QSurfaceFormat>

namespace fos::viewport {

namespace {
QString glString(QOpenGLFunctions* f, GLenum name) {
    const auto* s = reinterpret_cast<const char*>(f->glGetString(name));
    return s ? QString::fromLatin1(s) : QString();
}
} // namespace

bool meetsViewportRequirement(const GlInfo& info) {
    if (!info.contextCreated || info.openGles) return false;
    return info.major > kRequiredGlMajor || (info.major == kRequiredGlMajor && info.minor >= kRequiredGlMinor);
}

GlInfo currentGlInfo() {
    GlInfo info;
    QOpenGLContext* ctx = QOpenGLContext::currentContext();
    if (!ctx) {
        info.error = QStringLiteral("no current OpenGL context");
        return info;
    }
    info.contextCreated = true;
    info.openGles = ctx->isOpenGLES();
    info.major = ctx->format().majorVersion();
    info.minor = ctx->format().minorVersion();
    QOpenGLFunctions* f = ctx->functions();
    info.vendor = glString(f, GL_VENDOR);
    info.renderer = glString(f, GL_RENDERER);
    info.version = glString(f, GL_VERSION);
    info.glslVersion = glString(f, GL_SHADING_LANGUAGE_VERSION);
    return info;
}

GlInfo probeOpenGl() {
    GlInfo info;
    const QString platform = QGuiApplication::platformName();
    if (platform == QLatin1String("offscreen") || platform == QLatin1String("minimal")) {
        info.error = QStringLiteral("the Qt platform '%1' has no OpenGL").arg(platform);
        return info;
    }
    QSurfaceFormat fmt;
    fmt.setRenderableType(QSurfaceFormat::OpenGL);
    fmt.setVersion(kRequiredGlMajor, kRequiredGlMinor);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext ctx;
    ctx.setFormat(fmt);
    if (!ctx.create()) {
        info.error = QStringLiteral("no OpenGL context could be created");
        return info;
    }
    QOffscreenSurface surface;
    surface.setFormat(ctx.format());
    surface.create();
    if (!surface.isValid() || !ctx.makeCurrent(&surface)) {
        info.error = QStringLiteral("the OpenGL context could not be made current");
        return info;
    }
    info = currentGlInfo();
    ctx.doneCurrent();
    return info;
}

QString glInfoText(const GlInfo& info) {
    if (!info.contextCreated)
        return QStringLiteral("OpenGL: unavailable (%1)").arg(info.error.isEmpty() ? QStringLiteral("unknown reason")
                                                                                  : info.error);
    QString text = QStringLiteral("OpenGL: %1%2.%3").arg(info.openGles ? QStringLiteral("ES ") : QString()).arg(info.major).arg(info.minor);
    if (!meetsViewportRequirement(info))
        text += QStringLiteral(" (the 3D view needs desktop OpenGL %1.%2)").arg(kRequiredGlMajor).arg(kRequiredGlMinor);
    const auto line = [&text](const char* label, const QString& value) {
        text += QLatin1Char('\n') + QLatin1String(label) + QStringLiteral(": ") +
                (value.isEmpty() ? QStringLiteral("unknown") : value);
    };
    line("Vendor", info.vendor);
    line("Renderer", info.renderer);
    line("Version string", info.version);
    line("GLSL", info.glslVersion);
    return text;
}

} // namespace fos::viewport
