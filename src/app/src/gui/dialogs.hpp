// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Small dialogs: template size, preferences, keyboard shortcuts, label barcode options.
#include "fos/app/templates.hpp"
#include "settings.hpp"

#include <QDialog>

#include <optional>

class QAction;
class QComboBox;
class QCheckBox;
class QDoubleSpinBox;
class QListWidget;
class QSpinBox;

namespace fos::app::gui {

/// Width / height / depth of a new cabinet, pre-filled with the template's own size.
class TemplateSizeDialog : public QDialog {
    Q_OBJECT
public:
    explicit TemplateSizeDialog(TemplateKind kind, QWidget* parent = nullptr);
    TemplateSize size() const;

private:
    QDoubleSpinBox* width_;
    QDoubleSpinBox* height_;
    QDoubleSpinBox* depth_;
};

/// Asks for the barcode of a label export, pre-filled from and saved to QSettings
/// (loadLabelBarcodeSettings / saveLabelBarcodeSettings). std::nullopt when cancelled.
std::optional<LabelBarcodeSettings> askLabelBarcode(QWidget* parent);

class PreferencesDialog : public QDialog {
    Q_OBJECT
public:
    explicit PreferencesDialog(const Preferences& current, QWidget* parent = nullptr);
    Preferences preferences() const;
    /// OK applies the chosen theme (ThemeManager::apply); Cancel undoes its live preview.
    void done(int result) override;

private:
    QWidget* buildAppearancePage(const Preferences& current);
    QWidget* buildViewPage(const Preferences& current);
    void fillCustomThemes(const QString& select);
    void previewTheme();

    QComboBox* theme_;
    QComboBox* customTheme_;
    QComboBox* language_;
    QSpinBox* autosave_;
    QListWidget* componentFolders_; ///< Empty list = default per-user folder.
    QCheckBox* checkUpdates_;
    QComboBox* updateChannel_;
    QComboBox* rendering_; ///< 3D view rendering (RenderingMode)
    QCheckBox* eskdTitleBlock_;
    QCheckBox* systemTitleBar_ = nullptr; ///< only where the custom title bar exists (Windows)
    bool initialSystemTitleBar_ = false;
    UpdateConsent initialConsent_; ///< kept as "not asked" unless the box is toggled
};

/// Lists the shortcuts of the given actions (read from the actions themselves).
class ShortcutsDialog : public QDialog {
    Q_OBJECT
public:
    ShortcutsDialog(const QList<QAction*>& actions, QWidget* parent = nullptr);
};

} // namespace fos::app::gui
