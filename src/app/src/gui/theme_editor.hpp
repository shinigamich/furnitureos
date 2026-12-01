// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Preferences ▸ Appearance ▸ Edit custom themes: create, duplicate, delete, import and export
/// named colour themes, with a live preview of the whole application while editing.
#include "fos/app/theme.hpp"

#include <QDialog>

#include <vector>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

namespace fos::app::gui {

class ThemeEditorDialog : public QDialog {
    Q_OBJECT
public:
    /// Edits a copy of the saved custom themes; `select` is shown first when it exists.
    explicit ThemeEditorDialog(const QString& select, QWidget* parent = nullptr);
    /// Name of the theme selected when the dialog was accepted (empty if there is none).
    QString selectedTheme() const;

    void done(int result) override; ///< OK saves the themes; Cancel undoes the preview.

private:
    void rebuildList(const QString& select);
    void showCurrent();
    void editColor(int index);
    void renameCurrent();
    void addTheme(const Theme& base, const QString& name);
    void deleteCurrent();
    void importTheme();
    void exportTheme();
    Theme* current();

    std::vector<Theme> themes_;
    QListWidget* list_;
    QLineEdit* name_;
    std::vector<QPushButton*> colorButtons_;
    QLabel* sample3d_;
    QLabel* samplePaper_;
    QPushButton* duplicate_;
    QPushButton* delete_;
    QPushButton* export_;
    bool updating_ = false;
};

} // namespace fos::app::gui
