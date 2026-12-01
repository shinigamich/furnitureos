// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Panel machining editor: the user operations of one free panel item (project/panel_ops.hpp)
/// with a 2D preview of face A or B, add / edit / remove, mirror across the panel centre and the
/// live machining validation of the result. Clicking the preview moves the selected operation's
/// anchor (snapped to the grid). OK stores the list as ONE undoable command
/// (commands::setPanelOperations); Cancel discards it.
#include "fos/app/panel_ops_rows.hpp"

#include <QDialog>

class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QListWidget;
class QWidget;

namespace fos::app {
class Session;
}

namespace fos::app::gui {

class PanelFacePreview;

class PanelMachiningDialog : public QDialog {
    Q_OBJECT
public:
    PanelMachiningDialog(Session& session, std::string itemId, QWidget* parent = nullptr);

    /// The edited operation list.
    const std::vector<project::PanelOperation>& operations() const noexcept { return ops_; }
    /// Adds an operation of `kind` at the centre of the viewed face and selects it.
    void addOperation(PanelOpKind kind);
    /// Diagnostics of the current list (machining validation); refreshed on every change.
    const core::Diagnostics& diagnostics() const noexcept { return diagnostics_; }

private:
    void refresh();
    void rebuildList();
    void rebuildForm();
    void removeSelected();
    void mirror(project::MirrorPlane plane);
    void placeAt(double u, double v);
    void commit();
    int selectedIndex() const;
    geometry::Vec2 extentOf(domain::Face face) const;

    Session& session_;
    std::string itemId_;
    std::string partId_;
    double length_ = 0, width_ = 0, thickness_ = 0;
    std::vector<project::PanelOperation> ops_;
    core::Diagnostics diagnostics_;

    QComboBox* viewFace_;
    QDoubleSpinBox* grid_;
    PanelFacePreview* preview_;
    QListWidget* list_;
    QWidget* formHost_;
    QFormLayout* form_ = nullptr;
    QListWidget* problems_;
    QLabel* error_;
};

} // namespace fos::app::gui
