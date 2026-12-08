// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// The command search popup of the header (Ctrl+K): a search field over a list of every
/// command (menu and toolbar QActions of the active project tab and of the shell), filtered
/// and ranked by fos::app::searchCommands while typing; Enter or a click runs the chosen
/// command, Esc closes. Disabled commands are listed greyed out and cannot be run.
#include "fos/app/command_search.hpp"

#include <QFrame>
#include <QList>
#include <QPointer>

#include <vector>

class QAction;
class QLineEdit;
class QListWidget;
class QMenu;
class QMenuBar;
class QToolBar;

namespace fos::app::gui {

/// One searchable command: the action and its text, menu path and shortcut.
struct PaletteCommand {
    QPointer<QAction> action;
    CommandCandidate candidate;
};

/// The commands of `menuBar` (recursively, with their menu paths "File ▸ Export"), then those
/// of `toolBars` and `extra` that are not in a menu. Menus themselves, separators, invisible
/// actions and actions without text are skipped; each action is listed once.
std::vector<PaletteCommand> collectCommands(const QMenuBar* menuBar, const QList<QToolBar*>& toolBars,
                                            const QList<QAction*>& extra = {});

class CommandPalette : public QFrame {
    Q_OBJECT
public:
    explicit CommandPalette(QWidget* parent = nullptr);

    /// Shows the popup with these commands, below the top edge of `anchor` and centred on it.
    void open(std::vector<PaletteCommand> commands, QWidget* anchor);
    /// Sets the search text (as typed).
    void setQuery(const QString& text);
    /// Display texts of the listed commands, best match first (for tests).
    QStringList listedTexts() const;
    /// Runs the selected command (if enabled) after closing the popup; false when none.
    bool runSelected();

    QLineEdit* searchField() const noexcept { return field_; }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void refill();

    QLineEdit* field_ = nullptr;
    QListWidget* list_ = nullptr;
    std::vector<PaletteCommand> commands_;
    std::vector<int> shown_;
};

} // namespace fos::app::gui
