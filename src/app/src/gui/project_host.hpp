// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// What a MainWindow embedded as a project tab (shell_window.hpp) asks of the window that hosts
/// it. A standalone MainWindow (no host, as in the GUI tests) does all of this itself.
#include <QList>
#include <QString>

#include <string>
#include <vector>

class QAction;

namespace fos::app::gui {

class MainWindow;

class ProjectHost {
public:
    virtual ~ProjectHost() = default;
    /// File > New: a new project in a new tab.
    virtual void newProjectTab() = 0;
    /// Where a new document (template, sample, recovery copy) goes: the current tab while it
    /// holds an untouched new project (MainWindow::isPristine), otherwise a new tab.
    virtual MainWindow* documentTarget() = 0;
    /// Opens `path` in a tab: focuses the tab that has it open already, otherwise opens it in
    /// documentTarget() (a new tab is removed again when opening fails). True when shown.
    virtual bool openProjectFile(const QString& path) = 0;
    /// Restarts the application with every open project (MainWindow::restartApplication).
    virtual bool restartApplication() = 0;
    /// `source` saved changed preferences: the other tabs reload theirs.
    virtual void preferencesChanged(MainWindow* source) = 0;
    /// Recovery keys (Session::recoveryKey) of every open tab.
    virtual std::vector<std::string> openRecoveryKeys() const = 0;
    /// Close tab / next tab / previous tab, shown in the File and View menus of every tab.
    virtual QList<QAction*> tabActions() const = 0;
};

} // namespace fos::app::gui
