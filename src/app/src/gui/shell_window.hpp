// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// The application window: the header row (header_bar.hpp) above browser-like project tabs
/// (project_tab_bar.hpp). On Windows the header is the window's title bar (custom frame,
/// window_frame.hpp) unless Preferences ▸ Appearance ▸ "Use the system title bar" is set.
/// Each tab is a complete, independent project — an embedded MainWindow with its own Session
/// (undo history, selection, workspaces, docks, toolbars, autosave / recovery entry). The
/// header shows the menus of the active tab; the window title and the header follow it.
///
/// File ▸ New (Ctrl+N) opens a new tab; Open opens the file in a new tab or focuses the tab
/// that has it already; templates, samples and recovery copies reuse an untouched tab
/// (MainWindow::isPristine). Ctrl+Tab / Ctrl+Shift+Tab switch tabs, Ctrl+W closes one with the
/// usual save question; closing the window asks for every modified tab.
#include "project_host.hpp"
#include "window_frame.hpp"

#include <QMainWindow>

#include <memory>

class QStackedWidget;

namespace fos::app::gui {

class CommandPalette;
class HeaderBar;
class MainWindow;
class NativeFrame;
class ProjectTabBar;
class ProjectTabStrip;

class ShellWindow : public QMainWindow, public ProjectHost {
    Q_OBJECT
public:
    /// Starts with one new project tab ("Project 1").
    explicit ShellWindow(QWidget* parent = nullptr);
    ~ShellWindow() override;

    HeaderBar* header() const noexcept { return header_; }
    ProjectTabBar* projectTabs() const noexcept;
    ProjectTabStrip* projectTabStrip() const noexcept { return strip_; }
    CommandPalette* commandPalette() const noexcept { return palette_; }
    int projectCount() const;
    MainWindow* project(int index) const;
    MainWindow* currentProject() const;
    /// Index of the tab showing `window`, -1 when none.
    int indexOfProject(const MainWindow* window) const;
    /// Makes the tab of `window` current.
    void setCurrentProject(MainWindow* window);
    /// True when the header is the window's title bar (custom frame, Windows only).
    bool usesCustomTitleBar() const noexcept { return customFrame_; }
    /// What a point of the window (window coordinates, inside the resize borders) is for the
    /// window manager: the header's caption parts and maximise button, the empty chrome right
    /// of the project tabs (caption), everything else client area.
    FrameHit frameHitTest(QPoint pos) const;

    /// A new tab with a new project, made current.
    MainWindow* addProjectTab();
    /// Asks the tab's save question; when not cancelled the tab is removed (the last tab is
    /// replaced by a new empty project). Returns false when cancelled.
    bool closeProjectTab(int index);
    /// Opens every file (command line); the first one may reuse the untouched start tab.
    void openFiles(const QStringList& paths);
    /// Recovery copies left by a session that did not end cleanly (once at start-up).
    void offerStartupRecovery();
    /// The update check of the active tab (once from main(), not in tests).
    void startupUpdateCheck();
    /// Opens the command search (Ctrl+K).
    void showCommandSearch();

    // ProjectHost
    void newProjectTab() override;
    MainWindow* documentTarget() override;
    bool openProjectFile(const QString& path) override;
    bool restartApplication() override;
    void preferencesChanged(MainWindow* source) override;
    std::vector<std::string> openRecoveryKeys() const override;
    QList<QAction*> tabActions() const override;

protected:
    void closeEvent(QCloseEvent* event) override;
    void changeEvent(QEvent* event) override;
    bool event(QEvent* event) override;
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;

private:
    void currentTabChanged();
    void refreshTab(MainWindow* window);
    void applyThemeMode(int mode);
    void buildThemeMenu();
    void restyle();
    void toggleMaximized();
    void updateWindowState();

    HeaderBar* header_ = nullptr;
    ProjectTabStrip* strip_ = nullptr;
    ProjectTabBar* tabs_ = nullptr;
    QStackedWidget* stack_ = nullptr;
    CommandPalette* palette_ = nullptr;
    QAction* closeTab_ = nullptr;
    QAction* nextTab_ = nullptr;
    QAction* previousTab_ = nullptr;
    QAction* search_ = nullptr;
    bool closing_ = false; ///< closeEvent accepted: no replacement tab for the last one
    bool customFrame_ = false; ///< the header is the title bar (Windows custom frame)
#ifdef Q_OS_WIN
    std::unique_ptr<NativeFrame> frame_;
#endif
};

} // namespace fos::app::gui
