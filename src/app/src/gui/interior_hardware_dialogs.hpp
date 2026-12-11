// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Dialogs of the shelf / hardware tools:
///  * "Shelves / partitions between…" (context menu of two free panels): boards in the gap by a
///    spacing rule, with a live preview (fos/app/distribute_panels.hpp);
///  * "Edit joint…" (Joints box of a panel): count, edge distance, maximum spacing, explicit
///    positions, connector type and cam lock companion dowels of a saved joint (joint_rows.hpp);
///  * Edit > "Replace connectors…": one connector type by another in the selection or the whole
///    project, ONE undo step (project::commands::replaceConnectors).
#include "fos/app/distribute_panels.hpp"
#include "fos/app/joint_rows.hpp"

#include <QDialog>

class QAction;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QMenu;
class QRadioButton;
class QSpinBox;

namespace fos::app {
class Session;
}

namespace fos::app::gui {

class PanelsBetweenDialog : public QDialog {
    Q_OBJECT
public:
    /// `references` = the two selected free panels.
    PanelsBetweenDialog(Session& session, std::vector<std::string> references, QWidget* parent = nullptr);
    void accept() override;
    /// The request the fields describe (the rule as parsed; an unparsable value leaves it default).
    DistributePanelsRequest request() const;

private:
    void updatePreview();

    Session& session_;
    std::vector<std::string> references_;
    QComboBox* orientation_;
    QComboBox* material_;
    QComboBox* frontBand_;
    QComboBox* mode_;
    QLineEdit* value_;
    QLabel* preview_;
    QLabel* error_;
};

class JointPatternDialog : public QDialog {
    Q_OBJECT
public:
    JointPatternDialog(Session& session, std::string jointId, QWidget* parent = nullptr);
    void accept() override;
    JointPatternInput input() const;

private:
    void updateFields();

    Session& session_;
    std::string jointId_;
    QComboBox* type_;
    QSpinBox* count_;
    QDoubleSpinBox* edgeOffset_;
    QDoubleSpinBox* maxSpacing_;
    QLineEdit* positions_;
    QCheckBox* addDowels_;
    QDoubleSpinBox* dowelOffset_;
    QLabel* preview_;
    QLabel* error_;
};

class ReplaceConnectorsDialog : public QDialog {
    Q_OBJECT
public:
    /// `selection` = the selected items (empty = only the whole project is offered).
    ReplaceConnectorsDialog(Session& session, std::vector<std::string> selection, QWidget* parent = nullptr);
    void accept() override;
    project::ConnectorReplacement replacement() const;

private:
    void updateFields();

    Session& session_;
    std::vector<std::string> selection_;
    QComboBox* from_;
    QComboBox* to_;
    QCheckBox* addDowels_;
    QRadioButton* inSelection_;
    QRadioButton* inProject_;
    QLabel* usage_;
    QLabel* error_;
};

/// Adds "Replace connectors…" to `menu` (object name "replaceConnectors").
QAction* addReplaceConnectorsAction(QMenu* menu, Session& session, QWidget* window);

} // namespace fos::app::gui
