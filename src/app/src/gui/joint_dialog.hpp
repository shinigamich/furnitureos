// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Edit > Connect panels…: lists the contacts between the selected panels (or all panels of
/// the project) with a connector per row, "apply to all", a live preview of connectors / holes
/// (view-model fos/app/joint_rows.hpp). Selecting a row highlights both panels in 3D through
/// the session selection. OK saves all rows as ONE undoable command.
#include "fos/app/joint_rows.hpp"

#include <QDialog>

class QAction;
class QComboBox;
class QMenu;
class QDoubleSpinBox;
class QLabel;
class QTableWidget;

namespace fos::app {
class Session;
}

namespace fos::app::gui {

class ConnectPanelsDialog : public QDialog {
    Q_OBJECT
public:
    /// `items` empty = every panel of the project.
    ConnectPanelsDialog(Session& session, std::vector<std::string> items, QWidget* parent = nullptr);

    /// Applies the rows (session.execute); errors are shown in the dialog.
    void accept() override;
    int rowCount() const noexcept { return static_cast<int>(rows_.size()); }

private:
    void detect();
    void updatePreview();
    void applyToAll();
    void highlightRow();
    std::vector<project::ConnectorType> chosenTypes() const;

    Session& session_;
    std::vector<std::string> items_;
    std::vector<JointRow> rows_;
    QDoubleSpinBox* tolerance_;
    QTableWidget* table_;
    QComboBox* all_;
    QLabel* total_;
    QLabel* error_;
};

/// Adds "Connect panels…" to `menu` and to the right-click menu of `contextHost` (when given;
/// its context-menu policy becomes Qt::ActionsContextMenu). The dialog works on the selected
/// items when two or more are selected, otherwise on every panel of the project.
QAction* addConnectPanelsAction(QMenu* menu, Session& session, QWidget* window, QWidget* contextHost);

} // namespace fos::app::gui
