// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Live application of colour themes (fos/app/theme.hpp) to the running application.
///
/// Usage by custom-painted widgets (3D view, drawing canvas, plan, layouts):
///   const ThemeColors& c = ThemeManager::instance().colors();  // current effective colours
///   connect(&ThemeManager::instance(), &ThemeManager::changed, this, [this] { ...; update(); });
/// Ordinary widgets need nothing: they follow the application palette, which is replaced on
/// every theme change (with the style re-polishing all widgets).
#include "fos/app/theme.hpp"

#include <QObject>
#include <QPalette>
#include <QString>

#include <vector>

class QWidget;

namespace fos::app::gui {

class ThemeManager : public QObject {
    Q_OBJECT
public:
    /// The application-wide instance (a child of qApp). The first call records the native
    /// style and palette, so call it in main() before any theme is applied.
    static ThemeManager& instance();

    ThemeMode mode() const noexcept { return mode_; }
    /// Name of the custom theme when mode() is Custom (empty otherwise).
    const QString& customThemeName() const noexcept { return customName_; }
    /// Effective colours now shown (System: read from the native palette; during a preview:
    /// the previewed colours).
    const ThemeColors& colors() const noexcept { return colors_; }
    bool isDark() const { return isDarkTheme(colors_); }
    QColor errorText() const { return errorTextColor(colors_); }
    QColor warningText() const { return warningTextColor(colors_); }
    QColor mutedText() const { return mutedTextColor(colors_); }

    /// Applies a theme and remembers it as the current one. Custom: the saved theme of that
    /// name; an unknown name falls back to System (the choice itself stays Custom).
    void apply(ThemeMode mode, const QString& customName = {});
    /// Shows `colors` (Fusion style) without changing the current choice: live preview.
    void preview(const ThemeColors& colors);
    /// Shows the colours of a mode without changing the current choice (Preferences preview).
    void previewMode(ThemeMode mode, const QString& customName = {});
    /// Undoes preview()/previewMode(): re-applies mode() / customThemeName().
    void restore();

    /// Saved custom themes (QSettings kCustomThemesKey), sorted by name.
    std::vector<Theme> customThemes() const;
    void setCustomThemes(const std::vector<Theme>& themes);

    /// Colours a mode would show (Custom with an unknown name: the System colours).
    ThemeColors colorsFor(ThemeMode mode, const QString& customName) const;

signals:
    /// After every change of the shown colours (apply, preview, restore).
    void changed();

private:
    explicit ThemeManager(QObject* parent);
    void show(const ThemeColors& colors, bool fusion);

    ThemeMode mode_ = ThemeMode::System;
    QString customName_;
    ThemeColors colors_;
    QString nativeStyle_;
    QPalette nativePalette_;
    bool fusionShown_ = false;
};

/// Status-text role of a label (or any widget): coloured by the application style sheet of
/// the current theme (see themeStyleSheet), so it stays readable in Light and Dark themes and
/// follows live theme changes.
enum class TextRole { Normal, Error, Warning, Muted };
void setTextRole(QWidget* widget, TextRole role);

} // namespace fos::app::gui
