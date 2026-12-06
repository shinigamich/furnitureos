// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Chooses the OpenGL implementation before the QApplication exists (see
/// fos/app/gl_rendering.hpp for the reasons and the decision rules).
#include "fos/app/gl_rendering.hpp"
#include "fos/viewport/gl_support.hpp"

#include <optional>

namespace fos::app::gui {

struct GlStartup {
    RenderingMode mode = RenderingMode::Automatic;  ///< stored Preferences ▸ 3D view ▸ Rendering
    GlEnvironment environment = GlEnvironment::None;
    std::optional<viewport::GlInfo> probe;          ///< native driver, when it was probed
    GlDecision decision;
};

/// Reads the stored rendering mode (QSettings "view/rendering"; organisation and application
/// names must be set) and the environment, probes the native driver when needsGlProbe() says so
/// (a temporary QGuiApplication over a COPY of argv, destroyed again before returning), and
/// applies the decision: for software rendering Qt::AA_UseSoftwareOpenGL (Windows:
/// opengl32sw.dll) and, elsewhere, LIBGL_ALWAYS_SOFTWARE=1 for Mesa. Must be called before
/// the QApplication is constructed. The result is kept for glStartup().
const GlStartup& configureOpenGl(int argc, char** argv);

/// What configureOpenGl() decided (default-constructed before it ran).
const GlStartup& glStartup();

/// Translated one-line description of a decision for Preferences and Help > About, e.g.
/// "Software rendering (the graphics driver provides less than OpenGL 3.3)".
QString glDecisionDisplayText(const GlDecision& decision);

} // namespace fos::app::gui
