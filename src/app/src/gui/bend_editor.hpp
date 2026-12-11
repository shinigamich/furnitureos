// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// "Bend" section of a free panel's inspector (ADR-0009): makes the panel a bent panel or edits
/// its bend through the bend_rows view-model. Apply runs commands::setPanelBend (one undo step);
/// a refused bend shows the engine's message inline and changes nothing; Reset reloads the
/// stored bend.
#include "fos/app/bend_rows.hpp"

#include <QGroupBox>

#include <string>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;

namespace fos::app::gui {

class BendEditor : public QGroupBox {
    Q_OBJECT
public:
    BendEditor(Session& session, std::string itemId, QWidget* parent = nullptr);

    /// The values as currently entered in the widgets.
    BendInput input() const;
    /// Shows `input` in the widgets (not applied).
    void setInput(const BendInput& input);
    /// Same as pressing Apply; false when refused (the message is shown inline).
    bool apply();
    /// Inline error currently shown (empty = none).
    QString errorText() const;

private:
    void load();
    void updateEnabled();

    Session& session_;
    std::string itemId_;
    bool lengthIsExpression_ = false;
    QCheckBox* bent_ = nullptr;
    QLineEdit* radius_ = nullptr;
    QComboBox* radiusOn_ = nullptr;
    QLineEdit* angle_ = nullptr;
    QComboBox* direction_ = nullptr;
    QLineEdit* before_ = nullptr;
    QLineEdit* after_ = nullptr;
    QComboBox* developedOn_ = nullptr;
    QLabel* summary_ = nullptr;
    QLabel* error_ = nullptr;
};

} // namespace fos::app::gui
