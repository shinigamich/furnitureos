// SPDX-License-Identifier: AGPL-3.0-only
#include "gl_startup.hpp"

#include "fos/core/log.hpp"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QSettings>

#include <string>
#include <vector>

namespace fos::app::gui {

namespace {
GlStartup& state() {
    static GlStartup s;
    return s;
}

/// Set (with LIBGL_ALWAYS_SOFTWARE) when this process requested Mesa's software renderer
/// itself: a relaunched process inherits the environment, and must not mistake our own choice
/// for the user's (otherwise switching back to Hardware would need a second restart).
constexpr char kOwnSoftwareMarker[] = "FOS_LIBGL_SOFTWARE_BY_APP";

/// The native driver's OpenGL, probed with a temporary QGuiApplication. QGuiApplication removes
/// the Qt options it consumes from argv, so it gets a copy: the real QApplication must still
/// see "-platform xcb" and the like.
viewport::GlInfo probeNativeDriver(int argc, char** argv) {
    std::vector<std::string> storage(argv, argv + argc);
    std::vector<char*> args;
    for (std::string& s : storage) args.push_back(s.data());
    args.push_back(nullptr);
    int count = argc;
    QGuiApplication probeApp(count, args.data());
    return viewport::probeOpenGl();
}
} // namespace

const GlStartup& glStartup() { return state(); }

const GlStartup& configureOpenGl(int argc, char** argv) {
    GlStartup& s = state();
    if (qEnvironmentVariableIsSet(kOwnSoftwareMarker)) {
        qunsetenv("LIBGL_ALWAYS_SOFTWARE");
        qunsetenv(kOwnSoftwareMarker);
    }
    s.mode = renderingModeFromKey(QSettings().value(QStringLiteral("view/rendering")).toString());
    s.environment = glEnvironment(qEnvironmentVariable("QT_OPENGL"), qEnvironmentVariable("LIBGL_ALWAYS_SOFTWARE"));
    std::optional<bool> sufficient;
    if (needsGlProbe(s.mode, s.environment)) {
        s.probe = probeNativeDriver(argc, argv);
        sufficient = viewport::meetsViewportRequirement(*s.probe);
        core::logInfo("app", "OpenGL probe of the graphics driver: " +
                                 viewport::glInfoText(*s.probe).replace(QLatin1Char('\n'), QStringLiteral("; ")).toStdString());
    }
    s.decision = decideGlBackend(s.mode, s.environment, sufficient);
    if (s.decision.backend == GlBackend::Software) {
        QCoreApplication::setAttribute(Qt::AA_UseSoftwareOpenGL);
#ifndef Q_OS_WIN
        if (!qEnvironmentVariableIsSet("LIBGL_ALWAYS_SOFTWARE")) {
            qputenv("LIBGL_ALWAYS_SOFTWARE", "1");
            qputenv(kOwnSoftwareMarker, "1");
        }
#endif
    }
    core::logInfo("app", "3D view rendering: " + glDecisionText(s.decision).toStdString());
    return s;
}

QString glDecisionDisplayText(const GlDecision& decision) {
    const QString backend = decision.backend == GlBackend::Software
                                ? QCoreApplication::translate("GlStartup", "Software rendering")
                                : QCoreApplication::translate("GlStartup", "Graphics driver (hardware)");
    QString why;
    switch (decision.reason) {
    case GlDecisionReason::EnvironmentSoftware:
        why = QCoreApplication::translate("GlStartup", "requested by the environment variable QT_OPENGL or LIBGL_ALWAYS_SOFTWARE");
        break;
    case GlDecisionReason::EnvironmentNative:
        why = QCoreApplication::translate("GlStartup", "requested by the environment variable QT_OPENGL");
        break;
    case GlDecisionReason::UserHardware:
    case GlDecisionReason::UserSoftware: why = QCoreApplication::translate("GlStartup", "chosen in Preferences"); break;
    case GlDecisionReason::NativeSufficient:
        why = QCoreApplication::translate("GlStartup", "automatic: the graphics driver provides OpenGL 3.3");
        break;
    case GlDecisionReason::NativeInsufficient:
        why = QCoreApplication::translate("GlStartup", "automatic: the graphics driver provides less than OpenGL 3.3");
        break;
    case GlDecisionReason::NotProbed: why = QCoreApplication::translate("GlStartup", "automatic"); break;
    }
    return QStringLiteral("%1 (%2)").arg(backend, why);
}

} // namespace fos::app::gui
