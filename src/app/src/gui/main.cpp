// SPDX-License-Identifier: AGPL-3.0-only
// FurnitureOS desktop application entry point.
#include "fos/app/relaunch.hpp"
#include "fos/app/version.hpp"
#include "gl_startup.hpp"
#include "main_window.hpp"
#include "settings.hpp"
#include "theme_manager.hpp"

#include <QApplication>
#include <QTimer>

int main(int argc, char** argv) {
    using namespace fos::app::gui;
    // Names first: the OpenGL choice below reads QSettings before the application exists.
    QCoreApplication::setOrganizationName(QString::fromLatin1(fos::app::kOrganization));
    QCoreApplication::setApplicationName(QString::fromLatin1(fos::app::kApplicationName));
    // Software OpenGL (opengl32sw.dll / Mesa llvmpipe) when the graphics driver cannot give the
    // 3D view OpenGL 3.3, or when Preferences > 3D view says so; only possible before QApplication.
    configureOpenGl(argc, argv);
    QApplication app(argc, argv);
    QApplication::setApplicationVersion(QString::fromLatin1(fos::app::applicationVersion()));

    // Language: Preferences, otherwise the system locale (Ukrainian -> uk, anything else -> en);
    // no dialog at start-up (Help > Welcome and Preferences change it).
    const Preferences preferences = Preferences::load();
    applyLanguage(effectiveLanguage(preferences));
    // Theme before the first widget exists (the manager records the native style first).
    ThemeManager::instance().apply(preferences.theme, preferences.customTheme);

    // Project file given on the command line (options such as "-style fusion" are skipped).
    const QString file = fos::app::projectFileArgument(QApplication::arguments());

    // Straight into the main window with an empty new project (or the file); everything that
    // may ask or wait runs after the window is shown.
    MainWindow window;
    window.show();
    if (!file.isEmpty()) window.openFile(file);
    QTimer::singleShot(0, &window, [&window] {
        window.offerStartupRecovery();
        // Opt-in update check: asks once, never checks without consent, offline use unaffected.
        QTimer::singleShot(1500, &window, &MainWindow::startupUpdateCheck);
    });
    return app.exec();
}
