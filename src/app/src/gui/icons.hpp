// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// The application's own monochrome icon set (resources/icons/*.svg, embedded under
/// ":/icons/"). Every icon is a 24 × 24 line drawing whose strokes and fills use the colour
/// `currentColor`; fosIcon() replaces it when the icon is painted, so the same icon follows
/// the current theme (ThemeManager, application palette):
///   normal → palette ButtonText, checked (state On) → palette Highlight,
///   disabled → disabled ButtonText, selected (menus, lists) → HighlightedText.
/// Rendered pixmaps are cached per name / size / colour; the cache is dropped on every
/// ThemeManager::changed().
#include <QIcon>
#include <QString>

class QAction;
class QToolBar;

namespace fos::app::gui {

/// The icon `name` (file ":/icons/<name>.svg"), tinted for the current theme at paint time.
/// An unknown name gives a null QIcon (and a qWarning once).
QIcon fosIcon(const QString& name);

/// True when ":/icons/<name>.svg" exists.
bool hasFosIcon(const QString& name);

/// Sets `action`'s icon to fosIcon(name); menus keep showing the action's text.
void setActionIcon(QAction* action, const QString& name);

/// Tool-button tooltips of `bar` show the action's shortcut(s), e.g. "Move tool (M, G)". The
/// tooltip is composed when it is shown, so changing action texts (Undo <command>) and
/// shortcuts stay current. Also applies to buttons added to the toolbar later.
void showShortcutsInToolTips(QToolBar* bar);

/// The tooltip text showShortcutsInToolTips() shows for `action` (exposed for tests).
QString toolTipWithShortcut(const QAction* action);

} // namespace fos::app::gui
