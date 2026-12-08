// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Matching of the command search (Ctrl+K in the header): which commands (menu and toolbar
/// actions) match what the user typed, best first. Widget-free and testable; the popup in
/// the GUI collects the candidates from the actions and runs the chosen one.
#include <QString>

#include <vector>

namespace fos::app {

/// One command offered by the search.
struct CommandCandidate {
    QString text;     ///< The action's text as in the menu ("Save &As…"); see commandDisplayText.
    QString path;     ///< Menu path for context, e.g. "File ▸ Export" (empty for toolbar-only actions).
    QString shortcut; ///< Shortcut text, for display only.
    bool enabled = true;
};

/// The text shown in the search list: mnemonic '&' markers removed ("&&" stays one '&'), the
/// part after a tab removed, a trailing "…" or "..." removed and blanks trimmed.
/// Example: commandDisplayText("Save &As…") == "Save As".
QString commandDisplayText(const QString& actionText);

/// Indices into `candidates` of the commands matching `query`, best first, at most `limit`.
/// The query is split at blanks into words; a candidate matches when every word occurs,
/// ignoring case, in its display text or its path (candidates with an empty display text never
/// match). Ranking, each word adding points: at the start of the display text 30, at the start
/// of another word of it 20, elsewhere in it 10, only in the path 2; plus 100 when the whole
/// query equals the display text (ignoring case). Equal scores: enabled before disabled, then
/// the order of `candidates`. A blank query lists every candidate with a display text in
/// that order (enabled first).
std::vector<int> searchCommands(const std::vector<CommandCandidate>& candidates, const QString& query, int limit = 50);

} // namespace fos::app
