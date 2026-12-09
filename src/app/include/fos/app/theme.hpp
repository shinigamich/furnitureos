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

#include <utility>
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

/// Built-in themes. Light: window #F7F8FA, base #FFFFFF, text #1F2024, accent #3574F0,
/// paper #FFFFFF. Dark: window #2B2D30, base #1E1F22, text #DFE1E5, accent #3574F0, paper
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
/// light themes, light red / amber on dark ones. Muted = ThemeTokens::textMuted (between text
/// and window, at least 4.5:1 on the window colour).
QColor errorTextColor(const ThemeColors& colors);
QColor warningTextColor(const ThemeColors& colors);
QColor mutedTextColor(const ThemeColors& colors);

/// Design tokens of the application look, derived from the eight theme colours. The built-in
/// Light and Dark themes use hand-tuned values; any other colours (custom themes, the System
/// palette) get tokens computed from them, so every theme gets the complete set.
struct ThemeTokens {
    QColor surface0;       ///< lowest level: main-window background, gaps between docks, status bar
    QColor surface1;       ///< panels: docks, toolbars, tab strips, dialogs (= window colour)
    QColor surface2;       ///< raised: menus, tooltips, secondary buttons, popups
    QColor surfaceHover;   ///< hover background of flat buttons, tabs and rows
    QColor surfacePressed; ///< pressed background of flat buttons
    QColor field;          ///< filled input fields (line edits, spin boxes, combo boxes)
    QColor view;           ///< background of trees, tables and lists
    QColor viewAlternate;  ///< alternating rows of trees and tables (a subtle step from `view`)
    QColor border;         ///< 1 px separators and field outlines
    QColor borderStrong;   ///< hovered field outlines, menu frames
    QColor text;           ///< primary text
    QColor textMuted;      ///< secondary text (labels, headers, shortcuts); >= 4.5:1 on surface1
    QColor textDisabled;   ///< disabled text
    QColor accent;         ///< selection / active / primary-button colour
    QColor accentHover;    ///< accent under the mouse
    QColor accentMuted;    ///< selection background behind normal text (rows, menu items, checked tools)
    QColor onAccent;       ///< text on `accent`
    QColor focusRing;      ///< outline of the focused field
    QColor danger;         ///< error text and destructive actions (= errorTextColor)
    QColor warning;        ///< warning text (= warningTextColor)
    QColor success;        ///< success / OK text
    int radius = 5;        ///< corner radius of controls (px)
    int radiusLarge = 8;   ///< corner radius of menus and popups (px)
    int spacing = 8;       ///< base spacing unit (px); paddings are multiples or halves of it
    bool operator==(const ThemeTokens&) const = default;
};

/// Tokens of a theme (see ThemeTokens).
ThemeTokens themeTokens(const ThemeColors& colors);

/// Full QPalette (all roles and the Disabled group) derived from the theme colours.
QPalette themePalette(const ThemeColors& colors);
/// Application style sheet. Always: the status-text roles QWidget[fosRole="error"|"warning"|
/// "muted"|"success"] used by labels across the application. Fusion modes (fusion = true): the
/// complete flat look built from themeTokens() - docks, tabs, toolbars, menus, fields, buttons,
/// item views, scroll bars, status bar, tooltips, splitters, group boxes and collapsible sections.
/// `iconDir` is a directory holding the theme's small indicator images (chevrons, check marks,
/// dock buttons; see themeIndicatorSvgs); empty = the style's own indicators.
QString themeStyleSheet(const ThemeColors& colors, bool fusion, const QString& iconDir = {});

/// File name -> SVG document of the small indicator images the style sheet refers to, drawn in
/// the theme's colours: "chevron-down.svg", "chevron-up.svg", "chevron-right.svg",
/// "check.svg", "radio.svg", "close.svg", "float.svg" (and "-disabled" variants of chevrons).
std::vector<std::pair<QString, QByteArray>> themeIndicatorSvgs(const ThemeColors& colors);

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
