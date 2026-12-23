// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Main window: menus, toolbar, status bar, docks (browser, inspector, diagnostics) and the
/// workspaces (3D, Drawings, Production, Cutting). Owns the Session: one project.
/// Standalone it is a top-level window; with a ProjectHost (shell_window.hpp) it is a child
/// widget shown as one project tab, whose menus the shell's header shows.
#include "fos/app/recent_files.hpp"
#include "fos/app/session.hpp"
#include "settings.hpp"
#include "welcome_dialog.hpp"

#include <QMainWindow>

class QAction;
class QLabel;
class QMenu;
class QTabWidget;
class QTimer;

namespace fos::viewport {
class ViewportWidget;
}

namespace fos::app::gui {

class ComponentBrowser;
class ContextMenuController;
class BatchWindow;
class CuttingWorkspace;
class DiagnosticsPanel;
class DrawingsWorkspace;
class InspectorPanel;
class LibraryWindow;
class ProductionWorkspace;
class ProjectBrowser;
class QuoteWorkspace;
class PackingWorkspace;
class PlanWorkspace;
class ProjectionWorkspace;
class RenderWorkspace;
class SectionToolBar;
class EditToolsController;
class GroupController;
class Tools3dController;
class UpdateController;
class ProjectHost;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    /// `host` null: a standalone top-level window. Otherwise an embedded project tab (child
    /// widget, Qt::Widget flags) whose New / Open / restart go through the host.
    explicit MainWindow(QWidget* parent = nullptr, ProjectHost* host = nullptr);
    ~MainWindow() override;

    /// The name shown for the project (project_name.hpp: "Project 2", the file's base name, …).
    QString displayName() const;
    /// True for an untouched new project: never saved, no changes, no items. A pristine tab is
    /// reused by Open / templates / samples instead of opening another tab.
    bool isPristine() const;
    /// The normal close questions (unsaved batch, unsaved project: Save / Discard / Cancel);
    /// when not cancelled, the recovery copy is discarded. Returns false when cancelled.
    bool prepareToClose();
    /// Reads the stored preferences again (another tab changed them) and applies them.
    void reloadPreferences();
    /// The top-level menus (File, Edit, View, Project, 3D tools, Help) as menu actions.
    QList<QAction*> menuActions() const;

    Session& session() noexcept { return session_; }
    const Session& session() const noexcept { return session_; }
    ProjectBrowser* browser() const noexcept { return browser_; }
    InspectorPanel* inspector() const noexcept { return inspector_; }
    DiagnosticsPanel* diagnostics() const noexcept { return diagnostics_; }
    DrawingsWorkspace* drawingsWorkspace() const noexcept { return drawings_; }
    ProductionWorkspace* productionWorkspace() const noexcept { return production_; }
    CuttingWorkspace* cuttingWorkspace() const noexcept { return cutting_; }
    QuoteWorkspace* quoteWorkspace() const noexcept { return quote_; }
    PackingWorkspace* packingWorkspace() const noexcept { return packing_; }
    PlanWorkspace* planWorkspace() const noexcept { return plan_; }
    /// The bCAD-style 2D projection editor (projection_workspace.hpp).
    ProjectionWorkspace* projectionWorkspace() const noexcept { return projections_; }
    /// Photorealistic render (render_workspace.hpp).
    RenderWorkspace* renderWorkspace() const noexcept { return render_; }
    /// The library editor window (nullptr until Project > Libraries… was used).
    LibraryWindow* libraryWindow() const noexcept { return libraries_; }
    ComponentBrowser* componentBrowser() const noexcept { return components_; }
    QTabWidget* workspaces() const noexcept { return tabs_; }
    SectionToolBar* sectionToolBar() const noexcept { return sectionBar_; }
    /// Free-modelling actions (Add panel, copy/paste, transform, mirror, array, align).
    EditToolsController* editTools() const noexcept { return editTools_; }
    Tools3dController* tools3d() const noexcept { return tools3d_; }
    /// Right-click menus of the 3D view and the browser, double-click editing, F2 / Ctrl+A / Esc.
    ContextMenuController* contextMenus() const noexcept { return contextMenus_; }

    /// Opens a project file (with recovery offer when a newer autosave/backup exists);
    /// errors are shown with the core's message. Returns true when the file was opened.
    bool openFile(const QString& path, bool offerRecovery = true);
    /// Saves to `path` (Save As without the dialog). Errors are shown; returns success.
    bool saveToFile(const QString& path);
    /// "New from template" without the size dialog (nullopt = template size).
    bool newFromTemplate(TemplateKind kind, const std::optional<TemplateSize>& size);
    /// Lists the recovery copies left by a session that did not end cleanly (RecoveryDialog)
    /// and restores / discards them (called once at start-up; nothing shown when none).
    void offerStartupRecovery();
    /// Previous update result, the one-time consent question and (if allowed) the update
    /// check; called once from main() after start-up (not by tests).
    void startupUpdateCheck();
    /// Opens a recovery copy as the modified document (asks to save the current one first).
    bool restoreRecovery(const RecoveryEntry& entry);
    // main_window_start.cpp
    /// Help > Welcome: the Welcome dialog over the window, then its chosen action.
    void showWelcome();
    /// Carries out a Welcome choice (asks to save the current project first).
    void runWelcomeAction(const WelcomeChoice& choice);
    /// Opens the bundled sample `key` (SampleProject::key) as an untitled copy.
    bool openSample(const QString& key);
    /// Restarts the application (e.g. for a new language): the normal close flow first
    /// (unsaved changes: Save / Discard / Cancel; Cancel aborts), then the same executable is
    /// started again with the same options and the saved document, and this process exits.
    /// When the new process cannot be started, the window stays open and a message explains
    /// it. Returns false when cancelled or failed.
    bool restartApplication();

signals:
    /// The project name or its modified state changed (window title updated).
    void titleChanged();

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    // main_window.cpp
    void buildDocks();
    void buildStatusBar();
    void updateTitle();
    void updateStatus();
    void updateUndoRedo();
    void syncViewportSelection();
    /// Resize handles of the selected item in the 3D view (app/resize.hpp), none without one.
    void updateResizeHandles();
    void showError(const QString& title, const core::Error& error);
    // main_window_actions.cpp
    void buildActions();
    void buildMenus();
    void rebuildRecentMenu();
    void buildViewTools(); // measure + section plane (main_window_actions.cpp)
    void buildWorkspaceToolBars(); // one context toolbar per workspace tab (main_window_actions.cpp)
    void buildEmptyState();        // guidance card in the empty 3D view (main_window_actions.cpp)
    // main_window_files.cpp
    bool maybeSave();
    void newProject();
    void newFromTemplateDialog(TemplateKind kind);
    void addFromTemplateDialog(TemplateKind kind);
    void openDialog();
    bool save();
    bool saveAs();
    void exportCutListCsv();
    void exportProductionHtml();
    void showBatchWindow();
    void showLibraryWindow();
    void exportLabelsSvg();
    void exportModelObj();
    void importDxfOutline();
    void compareWithDialog();
    void autosaveTick();
    void applyPreferences();
    void showPreferences();
    /// After a change of the effective language: offers to restart now (restartApplication).
    void offerRestartForLanguage(); // main_window_start.cpp
    /// After a change of Preferences > 3D view > Rendering: offers to restart now.
    void offerRestartForRendering(); // main_window_start.cpp
    /// After a change of the title bar choice (Preferences ▸ Appearance): offers to restart now.
    void offerRestartForTitleBar(); // main_window_start.cpp
    /// Version, system, rendering choice and OpenGL details (plain English) for Help > About.
    QString systemInformation() const;
    void showAbout();
    void deleteSelectedItem();
    void duplicateSelectedItem();
    void addWorktopDialog();
    void addPlinthDialog();
    void editWorktopDialog();
    void updateKitchenDialog();
    /// Sends the project room to the 3D view (floor, walls without those facing the camera ...).
    void updateViewportRoom();
    void saveSelectedAsComponent();

    ProjectHost* host_ = nullptr;
    Session session_;
    Preferences preferences_;
    RecentFiles recent_;
    QTimer* autosaveTimer_ = nullptr;
    UpdateController* updates_ = nullptr;

    QTabWidget* tabs_ = nullptr;
    viewport::ViewportWidget* viewport_ = nullptr;
    DrawingsWorkspace* drawings_ = nullptr;
    ProductionWorkspace* production_ = nullptr;
    CuttingWorkspace* cutting_ = nullptr;
    QuoteWorkspace* quote_ = nullptr;
    PackingWorkspace* packing_ = nullptr;
    PlanWorkspace* plan_ = nullptr;
    ProjectionWorkspace* projections_ = nullptr;
    RenderWorkspace* render_ = nullptr;
    BatchWindow* batch_ = nullptr;
    LibraryWindow* libraries_ = nullptr;
    ProjectBrowser* browser_ = nullptr;
    InspectorPanel* inspector_ = nullptr;
    DiagnosticsPanel* diagnostics_ = nullptr;
    ComponentBrowser* components_ = nullptr;
    QLabel* selectionLabel_ = nullptr;
    QLabel* validationLabel_ = nullptr;
    QLabel* measureLabel_ = nullptr;
    SectionToolBar* sectionBar_ = nullptr;
    EditToolsController* editTools_ = nullptr;
    GroupController* groups_ = nullptr; ///< Group / Ungroup, group dock (group_controller.hpp).
    Tools3dController* tools3d_ = nullptr;
    ContextMenuController* contextMenus_ = nullptr;
    bool fitOnNextModel_ = true;
    bool restarting_ = false; ///< restartApplication() started the new process.

    struct Actions {
        QAction *newProject, *open, *save, *saveAs, *print, *quit, *batch;
        QAction *exportCsv, *exportHtml, *exportLabels, *exportPdf, *exportSvg, *exportDxf, *exportObj, *importDxf, *compare, *exportJobPack, *exportCnc;
        QAction *editRoom, *hideFacingWalls;
        QAction *undo, *redo, *addWorktop, *addPlinth, *editWorktop, *updateKitchen, *deleteItem, *duplicateItem, *saveAsComponent, *preferences;
        QAction *fitAll, *perspective, *orthographic, *shaded, *shadedEdges, *wireframe, *realistic;
        QAction *measure, *section;
        QAction *pricingSettings, *showQuote, *showPacking, *libraries;
        QAction *about, *shortcuts, *checkUpdates;
    } a_{};
    QMenu* recentMenu_ = nullptr;
    QList<QAction*> allActions_;
};

} // namespace fos::app::gui
