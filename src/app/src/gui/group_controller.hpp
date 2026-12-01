// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Groups (custom assemblies) in the main window: Edit > Group (Ctrl+G), Ungroup
/// (Ctrl+Shift+G), Save group as component…, Group production list…, and the "Group" dock
/// (GroupInspector: name, parameter table with add / remove / edit expression, bindings table).
/// Every edit is one project command (fos::app group_actions.hpp, project/group_commands.hpp).
#include "fos/project/commands.hpp"

#include <QList>
#include <QObject>
#include <QPointer>
#include <QWidget>

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

class QAction;
class QDockWidget;
class QLabel;
class QLineEdit;
class QMainWindow;
class QMenu;
class QTableWidget;
class QToolButton;

namespace fos::app {
class Session;
}

namespace fos::app::gui {

/// Group inspector: shows contextGroup() of the selection (group_actions.hpp).
class GroupInspector : public QWidget {
    Q_OBJECT
public:
    explicit GroupInspector(Session& session, QWidget* parent = nullptr);
    /// Group shown (empty = none).
    const std::string& groupId() const noexcept { return groupId_; }
    /// Commits `text` (number or expression) to group parameter `name` as the user would;
    /// returns false and shows the error when refused.
    bool submitParameter(const QString& name, const QString& text);

private:
    void rebuild();
    bool run(const project::Command& command);
    Session& session_;
    std::string groupId_;
    QLabel* title_ = nullptr;
    QLineEdit* name_ = nullptr;
    QTableWidget* parameters_ = nullptr;
    QTableWidget* bindings_ = nullptr;
    QLabel* error_ = nullptr;
    bool filling_ = false;
};

class GroupController : public QObject {
    Q_OBJECT
public:
    /// Where "Save group as component" may write and which categories exist (main window).
    struct ComponentContext {
        std::vector<std::string> categories;
        std::vector<std::filesystem::path> folders;
    };

    /// Creates the actions (owned by `window`), appends them to `allActions` and adds the
    /// "Group" dock to `window` (tabified with nothing; right dock area).
    GroupController(Session& session, QMainWindow* window, QList<QAction*>& allActions);

    void populateMenu(QMenu* edit);
    void setComponentContext(std::function<ComponentContext()> context,
                             std::function<void(const std::filesystem::path&)> saved);
    GroupInspector* inspector() const noexcept { return inspector_; }
    QAction* groupAction() const noexcept { return group_; }
    QAction* ungroupAction() const noexcept { return ungroup_; }

    void groupSelected();
    void ungroupSelected();
    void saveGroupAsComponent();
    void showProductionList();

private:
    void updateActions();
    Session& session_;
    QMainWindow* window_;
    QAction* group_ = nullptr;
    QAction* ungroup_ = nullptr;
    QAction* saveComponent_ = nullptr;
    QAction* production_ = nullptr;
    GroupInspector* inspector_ = nullptr;
    std::function<ComponentContext()> context_;
    std::function<void(const std::filesystem::path&)> saved_;
};

/// "fx" button for parameter `parameter` of item `itemId` in the panel / cabinet inspector:
/// binds the parameter to an expression of the parameters of the item's group (a dialog asks
/// for the group, when nested, and the expression; an empty expression removes the binding).
/// Returns nullptr when the item is in no group. The button is checked while a binding exists.
QToolButton* makeBindButton(Session& session, const std::string& itemId, const std::string& parameter,
                            QWidget* parent);

} // namespace fos::app::gui
