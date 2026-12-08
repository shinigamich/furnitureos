// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// The application window: the header row (header_bar.hpp) above browser-like project tabs.
/// Each tab is a complete, independent project — an embedded MainWindow with its own Session
/// (undo history, selection, workspaces, docks, toolbars, autosave / recovery entry). The
/// header shows the menus of the active tab; the window title and the header follow it.
///
/// File ▸ New (Ctrl+N) opens a new tab; Open opens the file in a new tab or focuses the tab
/// that has it already; templates, samples and recovery copies reuse an untouched tab
/// (MainWindow::isPristine). Ctrl+Tab / Ctrl+Shift+Tab switch tabs, Ctrl+W closes one with the
/// usual save question; closing the window asks for every modified tab.
#include "project_host.hpp"

#include <QMainWindow>

class QTabWidget;

namespace fos::app::gui {

class CommandPalette;
class HeaderBar;
class MainWindow;

class ShellWindow : public QMainWindow, public ProjectHost {
    Q_OBJECT
public:
    /// Starts with one new project tab ("Project 1").
    explicit ShellWindow(QWidget* parent = nullptr);
    ~ShellWindow() override;

    HeaderBar* header() const noexcept { return header_; }
    QTabWidget* projectTabs() const noexcept { return tabs_; }
    CommandPalette* commandPalette() const noexcept { return palette_; }
    int projectCount() const;
    MainWindow* project(int index) const;
    MainWindow* currentProject() const;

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

private:
    void currentTabChanged();
    void refreshTab(MainWindow* window);
    void applyThemeMode(int mode);
    void buildThemeMenu();
    void restyle();

    HeaderBar* header_ = nullptr;
    QTabWidget* tabs_ = nullptr;
    CommandPalette* palette_ = nullptr;
    QAction* closeTab_ = nullptr;
    QAction* nextTab_ = nullptr;
    QAction* previousTab_ = nullptr;
    QAction* search_ = nullptr;
    bool closing_ = false; ///< closeEvent accepted: no replacement tab for the last one
};

} // namespace fos::app::gui
