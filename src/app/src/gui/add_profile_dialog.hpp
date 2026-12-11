// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Edit > Add profile…: section (project library or a generic built-in), long-point length, run
/// direction, end cuts and the position of a new profile item (fos::app::AddProfileRequest). A
/// live preview line shows the box computed by fos::app::planAddProfile (or its error message).
/// The position starts on top of the selection (a cornice on a cabinet), else right of the model.
#include "fos/app/profile_tools.hpp"

#include <QDialog>

#include <vector>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;

namespace fos::app::gui {

class AddProfileDialog : public QDialog {
    Q_OBJECT
public:
    /// `selection`: ids of the selected items (the default position is on top of their box).
    AddProfileDialog(const Session& session, std::vector<std::string> selection, QWidget* parent = nullptr);

    AddProfileRequest request() const;
    QComboBox* sectionBox() const noexcept { return section_; }
    QLabel* preview() const noexcept { return preview_; }

private:
    void updatePreview();

    const Session& session_;
    QLineEdit* name_ = nullptr;
    QComboBox* section_ = nullptr;
    QDoubleSpinBox* length_ = nullptr;
    QComboBox* run_ = nullptr;
    QDoubleSpinBox* startAngle_ = nullptr;
    QComboBox* startPlane_ = nullptr;
    QDoubleSpinBox* endAngle_ = nullptr;
    QComboBox* endPlane_ = nullptr;
    QDoubleSpinBox* position_[3] = {};
    QLabel* preview_ = nullptr;
    QWidget* okButton_ = nullptr;
};

} // namespace fos::app::gui
