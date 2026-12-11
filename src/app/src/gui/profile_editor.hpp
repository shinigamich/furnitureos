// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// "Profile" section of a profile item's inspector (ADR-0010): section (project library or a
/// generic built-in), long-point length and the two end cuts. Apply runs ONE command
/// (fos::app::editProfileCommand, one undo step); a refused edit shows the engine's message
/// inline and changes nothing.
#include "fos/project/project.hpp"

#include <QGroupBox>

#include <string>

class QComboBox;
class QDoubleSpinBox;
class QLabel;

namespace fos::app {
class Session;
}

namespace fos::app::gui {

class ProfileEditor : public QGroupBox {
    Q_OBJECT
public:
    ProfileEditor(Session& session, std::string itemId, QWidget* parent = nullptr);

    /// The definition as currently entered (id, name, placement and part id from the project).
    project::ProfileItem edited() const;
    /// Shows `item`'s section, length and cuts in the widgets (not applied).
    void setValues(const project::ProfileItem& item);
    /// Same as pressing Apply; false when refused (the message is shown inline).
    bool apply();
    QString errorText() const;
    QComboBox* sectionBox() const noexcept { return section_; }

private:
    void load();
    void updateSummary();

    Session& session_;
    std::string itemId_;
    QComboBox* section_ = nullptr;
    QDoubleSpinBox* length_ = nullptr;
    QDoubleSpinBox* startAngle_ = nullptr;
    QComboBox* startPlane_ = nullptr;
    QDoubleSpinBox* endAngle_ = nullptr;
    QComboBox* endPlane_ = nullptr;
    QLabel* summary_ = nullptr;
    QLabel* error_ = nullptr;
};

} // namespace fos::app::gui
