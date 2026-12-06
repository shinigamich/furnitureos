// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/gl_rendering.hpp"

namespace fos::app {

QString renderingModeKey(RenderingMode mode) {
    switch (mode) {
    case RenderingMode::Hardware: return QStringLiteral("hardware");
    case RenderingMode::Software: return QStringLiteral("software");
    case RenderingMode::Automatic: break;
    }
    return QStringLiteral("automatic");
}

RenderingMode renderingModeFromKey(const QString& key) {
    const QString k = key.trimmed().toLower();
    if (k == QLatin1String("hardware")) return RenderingMode::Hardware;
    if (k == QLatin1String("software")) return RenderingMode::Software;
    return RenderingMode::Automatic;
}

GlEnvironment glEnvironment(const QString& qtOpenGl, const QString& libGlAlwaysSoftware) {
    const QString qt = qtOpenGl.trimmed().toLower();
    const QString mesa = libGlAlwaysSoftware.trimmed().toLower();
    const bool mesaSoftware = !mesa.isEmpty() && mesa != QLatin1String("0") && mesa != QLatin1String("false");
    if (qt == QLatin1String("software") || mesaSoftware) return GlEnvironment::ForceSoftware;
    if (qt == QLatin1String("desktop")) return GlEnvironment::ForceNative;
    return GlEnvironment::None;
}

bool needsGlProbe(RenderingMode mode, GlEnvironment environment) {
    return mode == RenderingMode::Automatic && environment == GlEnvironment::None;
}

GlDecision decideGlBackend(RenderingMode mode, GlEnvironment environment, std::optional<bool> nativeSufficient) {
    switch (environment) {
    case GlEnvironment::ForceSoftware: return {GlBackend::Software, GlDecisionReason::EnvironmentSoftware};
    case GlEnvironment::ForceNative: return {GlBackend::Native, GlDecisionReason::EnvironmentNative};
    case GlEnvironment::None: break;
    }
    switch (mode) {
    case RenderingMode::Hardware: return {GlBackend::Native, GlDecisionReason::UserHardware};
    case RenderingMode::Software: return {GlBackend::Software, GlDecisionReason::UserSoftware};
    case RenderingMode::Automatic: break;
    }
    if (!nativeSufficient) return {GlBackend::Native, GlDecisionReason::NotProbed};
    return *nativeSufficient ? GlDecision{GlBackend::Native, GlDecisionReason::NativeSufficient}
                             : GlDecision{GlBackend::Software, GlDecisionReason::NativeInsufficient};
}

QString glDecisionText(const GlDecision& decision) {
    const QString backend = decision.backend == GlBackend::Software ? QStringLiteral("software OpenGL")
                                                                    : QStringLiteral("graphics driver OpenGL");
    QString why;
    switch (decision.reason) {
    case GlDecisionReason::EnvironmentSoftware: why = QStringLiteral("requested by QT_OPENGL / LIBGL_ALWAYS_SOFTWARE"); break;
    case GlDecisionReason::EnvironmentNative: why = QStringLiteral("requested by QT_OPENGL=desktop"); break;
    case GlDecisionReason::UserHardware: why = QStringLiteral("Preferences: Hardware"); break;
    case GlDecisionReason::UserSoftware: why = QStringLiteral("Preferences: Software"); break;
    case GlDecisionReason::NativeSufficient: why = QStringLiteral("automatic: the graphics driver provides OpenGL 3.3"); break;
    case GlDecisionReason::NativeInsufficient:
        why = QStringLiteral("automatic: the graphics driver provides less than OpenGL 3.3");
        break;
    case GlDecisionReason::NotProbed: why = QStringLiteral("automatic, not probed"); break;
    }
    return backend + QStringLiteral(" (") + why + QLatin1Char(')');
}

} // namespace fos::app
