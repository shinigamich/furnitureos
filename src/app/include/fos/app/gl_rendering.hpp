// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Start-up choice of the OpenGL implementation for the 3D view (widget-free, testable).
///
/// The viewport needs desktop OpenGL 3.3. Old Intel graphics, Remote Desktop sessions, virtual
/// machines and missing drivers often give less, and the 3D view would stay empty. Qt can then
/// use a software renderer instead: on Windows `Qt::AA_UseSoftwareOpenGL` loads opengl32sw.dll
/// (Mesa llvmpipe, OpenGL 3.3+ core, shipped next to furnitureos.exe); with Mesa on Linux the
/// environment variable LIBGL_ALWAYS_SOFTWARE=1 selects llvmpipe. Both must be chosen BEFORE the
/// QApplication exists, so main() probes the native driver with a temporary QGuiApplication
/// (only in the Automatic mode) and then decides with decideGlBackend().
#include <QString>

#include <optional>

namespace fos::app {

/// Preferences ▸ 3D view ▸ Rendering (QSettings "view/rendering").
/// Automatic = the native driver when it provides OpenGL 3.3, otherwise software;
/// Hardware = always the native driver; Software = always the software renderer (compatible, slower).
enum class RenderingMode { Automatic, Hardware, Software };

/// Stable settings keys: "automatic", "hardware", "software".
QString renderingModeKey(RenderingMode mode);
/// Inverse of renderingModeKey; unknown or empty keys give RenderingMode::Automatic.
RenderingMode renderingModeFromKey(const QString& key);

/// What the environment of the process already demands.
enum class GlEnvironment {
    None,          ///< nothing set: the setting decides
    ForceSoftware, ///< QT_OPENGL=software, or LIBGL_ALWAYS_SOFTWARE set to anything but "" / "0" / "false"
    ForceNative,   ///< QT_OPENGL=desktop (and no software request)
};

/// Classifies the values of the environment variables QT_OPENGL and LIBGL_ALWAYS_SOFTWARE
/// (pass empty strings for unset variables). Comparisons ignore case and surrounding spaces;
/// a software request wins over QT_OPENGL=desktop.
GlEnvironment glEnvironment(const QString& qtOpenGl, const QString& libGlAlwaysSoftware);

/// True when main() must probe the native OpenGL driver before deciding: only in the
/// Automatic mode and when the environment does not already decide.
bool needsGlProbe(RenderingMode mode, GlEnvironment environment);

enum class GlBackend { Native, Software };

/// Why decideGlBackend() chose its backend (shown in Help ▸ About).
enum class GlDecisionReason {
    EnvironmentSoftware, ///< GlEnvironment::ForceSoftware
    EnvironmentNative,   ///< GlEnvironment::ForceNative
    UserHardware,        ///< RenderingMode::Hardware
    UserSoftware,        ///< RenderingMode::Software
    NativeSufficient,    ///< Automatic: the probe found OpenGL 3.3
    NativeInsufficient,  ///< Automatic: the probe found less than OpenGL 3.3 or no OpenGL at all
    NotProbed,           ///< Automatic without a probe result: native (nothing known against it)
};

struct GlDecision {
    GlBackend backend = GlBackend::Native;
    GlDecisionReason reason = GlDecisionReason::NotProbed;
    bool operator==(const GlDecision&) const = default;
};

/// The backend for this start. Precedence: environment, then the user's mode, then (Automatic)
/// the probe: `nativeSufficient` = whether the native driver gave desktop OpenGL 3.3
/// (nullopt = not probed).
GlDecision decideGlBackend(RenderingMode mode, GlEnvironment environment, std::optional<bool> nativeSufficient);

/// English description of a decision for logs, e.g. "software OpenGL (the graphics driver
/// provides less than OpenGL 3.3)".
QString glDecisionText(const GlDecision& decision);

} // namespace fos::app
