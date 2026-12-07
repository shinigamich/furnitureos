// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Right-click context menus of the 3D view and the project browser, double-click editing in
/// the 3D view and the selection keys shared by both views (F2 rename, Ctrl+A select all, Esc
/// clear selection; Delete is the main window's Delete action).
///
/// The menus only REUSE the existing actions of the main window (found by object name: copy,
/// move / rotate, mirror, array, group, hide, connect panels, …) and the existing dialogs, so
/// every edit is the same single undoable command as from the Edit menu. The entries offered are
/// decided by fos::app::planContextMenu (context_actions.hpp). A right DRAG in the 3D view still
/// orbits; only a right click below the drag threshold opens the menu.
#include "fos/app/context_actions.hpp"
#include "fos/app/templates.hpp"
#include "fos/geometry/ray.hpp"

#include <QObject>
#include <QPoint>
#include <QString>

#include <functional>
#include <optional>
#include <string>

class QAction;
class QMainWindow;
class QMenu;
class QWidget;

namespace fos::viewport {
class ViewportWidget;
}

namespace fos::app::gui {

class InspectorPanel;
class ProjectBrowser;

class ContextMenuController : public QObject {
    Q_OBJECT
public:
    /// `addFromTemplate` opens the main window's "Add cabinet" size dialog for a template.
    /// New actions (F2, Ctrl+A) are owned by `window` and appended to `allActions`.
    ContextMenuController(QMainWindow& window, Session& session, viewport::ViewportWidget& viewport,
                          ProjectBrowser& browser, InspectorPanel& inspector,
                          std::function<void(TemplateKind)> addFromTemplate, QList<QAction*>& allActions);

    /// Builds the menu for the CURRENT selection (caller owns it). `floorPoint`: the point on the
    /// floor (z = 0, project frame, mm) under the cursor in the 3D view, used by "Paste here";
    /// nullopt = plain paste (browser). Every action carries the object name
    /// "ctx<Name>" of its ContextAction (e.g. "ctxDelete", "ctxMaterial:<material id>").
    QMenu* buildMenu(QWidget* parent, std::optional<geometry::Vec3> floorPoint = std::nullopt);
    /// The plan buildMenu() used last (for tests).
    const ContextMenuPlan& lastPlan() const noexcept { return plan_; }

    /// Right click in the 3D view on `partId` (empty = empty space) at widget-local `position`:
    /// applies contextSelection() and shows the menu (nothing while a tool or measuring runs).
    void showViewportMenu(const QString& partId, const QPoint& position);
    /// Right click in the project browser at viewport-local `position`.
    void showBrowserMenu(const QPoint& position);
    /// Shows the Properties dock; with `focusSize` the size field (free panel: length; cabinet:
    /// width parameter) gets the keyboard focus with its text selected. Returns whether a field
    /// was focused (focusSize) / the dock was shown.
    bool openProperties(bool focusSize);
    /// Double click on a part in the 3D view: selects its item (a free panel or the cabinet) and
    /// opens its Properties with the size field focused.
    void editPart(const QString& partId);
    /// F2: inline rename of the selected item / group in the project browser.
    bool renameSelected();
    void selectAll();

signals:
    /// Emitted right before a menu is executed (tests close or drive it from here).
    void menuAboutToShow(QMenu* menu);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void execMenu(QMenu* menu, const QPoint& globalPos);
    QAction* named(const char* objectName) const;
    /// Material ▸ or Edge bands ▸ of the plan's panel (context_menu_panel.cpp).
    void addPanelSubmenu(QMenu* menu, ContextAction which);
    void addEntry(QMenu* menu, ContextAction action, const std::optional<geometry::Vec3>& floorPoint);
    void runCommand(const QString& title, const core::Result<project::Command>& command);
    std::string clipboardText() const;

    QMainWindow& window_;
    Session& session_;
    viewport::ViewportWidget& viewport_;
    ProjectBrowser& browser_;
    InspectorPanel& inspector_;
    std::function<void(TemplateKind)> addFromTemplate_;
    ContextMenuPlan plan_;
    geometry::Ray3 menuRay_;   ///< Cursor ray of the last 3D-view menu ("Draw panel here").
    std::string menuPartId_;   ///< Part under that cursor (empty: empty space).
};

} // namespace fos::app::gui
