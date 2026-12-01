// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Colour themes of the desktop application (widget-free, testable): the built-in Light and
/// Dark themes, user themes as JSON documents, their QSettings storage, and the QPalette /
/// small application style sheet derived from a theme. The live application of a theme is
/// fos::app::gui::ThemeManager (src/app/src/gui/theme_manager.hpp).
#include "fos/core/result.hpp"

#include <QByteArray>
#include <QColor>
#include <QPalette>
#include <QString>

#include <vector>

class QSettings;

namespace fos::app {

/// Preferences ▸ Appearance ▸ Theme. System = the platform's native style and palette;
/// Light / Dark / Custom = the Fusion style with the theme's palette (same look on all OSes).
enum class ThemeMode { System, Light, Dark, Custom };

/// Stable settings keys: "system", "light", "dark", "custom".
QString themeModeKey(ThemeMode mode);
/// Inverse of themeModeKey; unknown or empty keys give ThemeMode::System.
ThemeMode themeModeFromKey(const QString& key);

/// The user-editable colours of a theme. All colours are opaque sRGB.
struct ThemeColors {
    QColor window;     ///< window / dialog background (QPalette::Window)
    QColor base;       ///< input fields, lists, tables (QPalette::Base)
    QColor text;       ///< text on window, base and buttons
    QColor highlight;  ///< accent: selection, focus, links (QPalette::Highlight)
    QColor button;     ///< push buttons, tool buttons, headers (QPalette::Button)
    QColor viewTop;    ///< 3D view background gradient, top edge
    QColor viewBottom; ///< 3D view background gradient, bottom edge
    QColor paper;      ///< paper of drawing / cutting-layout previews
    bool operator==(const ThemeColors&) const = default;
};

/// A named theme. Names are unique among the user's custom themes (see checkThemeName).
struct Theme {
    QString name;
    ThemeColors colors;
    bool operator==(const Theme&) const = default;
};

/// "format" member of a theme JSON document and its current version.
inline constexpr const char* kThemeFormat = "furnitureos-theme";
inline constexpr int kThemeFormatVersion = 1;
/// Longest theme name accepted (characters, after trimming).
inline constexpr int kMaxThemeNameLength = 60;
/// QSettings key holding the custom themes (a list of theme JSON documents).
inline constexpr const char* kCustomThemesKey = "themes/custom";

/// Built-in themes. Light: window #EFEFEF, base #FFFFFF, text #1E1E1E, accent #2A6FD6,
/// paper #FFFFFF. Dark: window #2B2D30, base #1F2023, text #E6E6E6, accent #4A8FEA, paper
/// #E9E9E6 (drawings keep dark lines on light paper so they stay readable).
Theme lightTheme();
Theme darkTheme();

/// Colours of the System mode: window/base/text/highlight/button from the native palette, the
/// 3D view and paper colours of the Light or Dark theme (whichever matches the palette).
ThemeColors themeColorsFromPalette(const QPalette& palette);

/// Relative luminance (WCAG 2.x, 0 = black .. 1 = white) of an sRGB colour.
double relativeLuminance(const QColor& color);
/// WCAG contrast ratio of two colours, 1 .. 21.
double contrastRatio(const QColor& a, const QColor& b);
/// True when the window colour is dark (luminance below 0.4): dark themes need light status colours.
bool isDarkTheme(const ThemeColors& colors);
/// Black or white, whichever contrasts more with `background`.
QColor contrastingText(const QColor& background);
/// Linear mix in sRGB: t = 0 gives `a`, t = 1 gives `b` (t is clamped to 0..1).
QColor mixColors(const QColor& a, const QColor& b, double t);

/// Status text colours readable on the theme's window and base colours: dark red / amber on
/// light themes, light red / amber on dark ones. Muted = halfway between text and window.
QColor errorTextColor(const ThemeColors& colors);
QColor warningTextColor(const ThemeColors& colors);
QColor mutedTextColor(const ThemeColors& colors);

/// Full QPalette (all roles and the Disabled group) derived from the theme colours.
QPalette themePalette(const ThemeColors& colors);
/// Small application style sheet: tooltips (Fusion modes only) and the status-text roles
/// QWidget[fosRole="error"|"warning"|"muted"] used by labels across the application.
QString themeStyleSheet(const ThemeColors& colors, bool fusion);

/// Parses "#RRGGBB" (case-insensitive). `role` names the colour in the error message.
core::Result<QColor> parseThemeColor(const QString& text, const QString& role);
/// Trimmed name if it is 1..kMaxThemeNameLength characters, otherwise an InvalidArgument error.
core::Result<QString> checkThemeName(const QString& name);

/// JSON document: {"format":"furnitureos-theme","version":1,"name":...,"colors":{"window":
/// "#RRGGBB", "base", "text", "highlight", "button", "viewTop", "viewBottom", "paper"}}.
QByteArray themeToJson(const Theme& theme);
/// Parses a theme document. All eight colours are required; unknown members are ignored.
/// Errors (ParseError / UnsupportedVersion / InvalidArgument) name the member at fault.
core::Result<Theme> themeFromJson(const QByteArray& json);

/// `base` if no theme in `existing` has that name (case-insensitive), otherwise
/// "<base> (2)", "<base> (3)", ... - the first free one.
QString uniqueThemeName(const QString& base, const std::vector<Theme>& existing);

/// Custom themes stored under kCustomThemesKey, sorted by name (case-insensitive); entries
/// that do not parse and duplicate names (the later one) are skipped.
std::vector<Theme> loadCustomThemes(const QSettings& settings);
void saveCustomThemes(QSettings& settings, const std::vector<Theme>& themes);

} // namespace fos::app
