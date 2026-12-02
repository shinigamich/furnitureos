// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Inspector sections of a free panel item ("Material & edges" and "Machining"): role, material (thickness from the material), the four
/// edge bands (band or raw), grain (automatic / none / along length / along width), finished and
/// cut size, and the user machining (count, Machining… editor, Copy to same-size panels…).
/// Every change is one undoable command (commands::setPanelProperties / copyPanelOperations).
#include <QGroupBox>

#include <string>

class QLabel;

namespace fos::app {
class Session;
}

namespace fos::app::gui {

class PanelPropertiesBox : public QGroupBox {
    Q_OBJECT
public:
    PanelPropertiesBox(Session& session, std::string itemId, QWidget* parent = nullptr);
    /// The "Machining" group (operation count, Machining…, Copy to panels…): a sibling box
    /// (child of `parent`) that the inspector shows as its own section.
    QGroupBox* machiningBox() const noexcept { return machiningBox_; }

private:
    void openMachining();
    void openCopy();

    Session& session_;
    std::string itemId_;
    QLabel* error_;
    QGroupBox* machiningBox_ = nullptr;
};

} // namespace fos::app::gui
