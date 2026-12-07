// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Project browser dock content: items -> parts (a one-part item is one row) (fos::app::buildBrowserTree),
/// selection synchronised with the Session. Item and group rows are renamed inline (double-click,
/// F2; one renameItem / renameGroup command); Ctrl+A selects all items, Esc clears the selection.
/// The right-click menu is shown by ContextMenuController (customContextMenuRequested).
#include <QTreeWidget>

namespace fos::app {
class Session;
}

namespace fos::app::gui {

class ProjectBrowser : public QTreeWidget {
    Q_OBJECT
public:
    explicit ProjectBrowser(Session& session, QWidget* parent = nullptr);

    /// Number of part rows currently shown (for tests and the status bar).
    int partCount() const;
    /// Starts inline editing of the name of the selected group, else of the primary selected
    /// item (also when one of its parts is selected). Returns false when nothing can be renamed.
    bool renameSelected();
    /// True while a name is being edited inline.
    bool isRenaming() const { return state() == QAbstractItemView::EditingState; }

protected:
    void keyPressEvent(QKeyEvent* event) override;

private:
    void commitRename(QTreeWidgetItem* row);
    void rebuild();
    void syncFromSession();
    void pushToSession();

    Session& session_;
    bool syncing_ = false;
};

} // namespace fos::app::gui
