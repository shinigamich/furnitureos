// SPDX-License-Identifier: AGPL-3.0-only
// FurnitureOS desktop application entry point.
#include "fos/app/relaunch.hpp"
#include "fos/app/version.hpp"
#include "gl_startup.hpp"
#include "settings.hpp"
#include "shell_window.hpp"
#include "theme_manager.hpp"

#include <QApplication>
#include <QIcon>
#include <QTimer>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <shobjidl.h>  // SetCurrentProcessExplicitAppUserModelID
#endif

namespace {
/// The application icon with every size of the .ico (embedded PNG frames), for window, taskbar
/// and dialogs. The executable icon itself comes from the .rc resource (IDI_ICON1).
QIcon applicationIcon() {
    QIcon icon;
    for (const int size : {16, 24, 32, 48, 64, 128, 256})
        icon.addFile(QStringLiteral(":/app/furnitureos-%1.png").arg(size), QSize(size, size));
    return icon;
}
}  // namespace

int main(int argc, char** argv) {
    using namespace fos::app::gui;
    // Names first: the OpenGL choice below reads QSettings before the application exists.
    QCoreApplication::setOrganizationName(QString::fromLatin1(fos::app::kOrganization));
    QCoreApplication::setApplicationName(QString::fromLatin1(fos::app::kApplicationName));
    // Software OpenGL (opengl32sw.dll / Mesa llvmpipe) when the graphics driver cannot give the
    // 3D view OpenGL 3.3, or when Preferences > 3D view says so; only possible before QApplication.
    configureOpenGl(argc, argv);
#ifdef Q_OS_WIN
    // Groups the windows under one taskbar button and lets the user pin it with the right icon;
    // must match the installer's shortcut AppUserModelID (packaging/windows/furnitureos.iss).
    SetCurrentProcessExplicitAppUserModelID(L"Shinigamich.FurnitureOS");
#endif
    QApplication app(argc, argv);
    QApplication::setApplicationVersion(QString::fromLatin1(fos::app::applicationVersion()));
    QApplication::setWindowIcon(applicationIcon());

    // Language: Preferences, otherwise the system locale (Ukrainian -> uk, anything else -> en);
    // no dialog at start-up (Help > Welcome and Preferences change it).
    const Preferences preferences = Preferences::load();
    applyLanguage(effectiveLanguage(preferences));
    // Theme before the first widget exists (the manager records the native style first).
    ThemeManager::instance().apply(preferences.theme, preferences.customTheme);

    // Project files given on the command line (options such as "-style fusion" are skipped);
    // each opens in a project tab of its own.
    const QStringList files = fos::app::projectFileArguments(QApplication::arguments());

    // Straight into the window with an empty new project ("Project 1") or the files; everything
    // that may ask or wait runs after the window is shown.
    ShellWindow window;
    window.show();
    window.openFiles(files);
    QTimer::singleShot(0, &window, [&window] {
        window.offerStartupRecovery();
        // Opt-in update check: asks once, never checks without consent, offline use unaffected.
        QTimer::singleShot(1500, &window, &ShellWindow::startupUpdateCheck);
    });
    return app.exec();
}
