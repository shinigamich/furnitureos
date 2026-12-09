// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// The command palette (Ctrl+K): an overlay over the window with a centred, rounded card —
/// a search field above the list of every command (menu and toolbar QActions of the active
/// project tab and of the shell), filtered and ranked by fos::app::searchCommands while
/// typing. Each row shows the command's icon, its name, its menu path and its shortcut on the
/// right. Up / Down / Page Up / Page Down / Home / End move the selection, Enter or a click
/// runs the chosen command, Esc or a click outside the card closes. Disabled commands are
/// listed greyed out and cannot be run.
#include "fos/app/command_search.hpp"

#include <QList>
#include <QPointer>
#include <QWidget>

#include <vector>

class QAction;
class QLabel;
class QLineEdit;
class QListWidget;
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

class CommandPalette : public QWidget {
    Q_OBJECT
public:
    /// An overlay covering `host` (hidden until open()).
    explicit CommandPalette(QWidget* host);

    /// Shows the palette with these commands and an empty search.
    void open(std::vector<PaletteCommand> commands);
    /// Closes the palette; the focus returns to where it was before open().
    void dismiss();
    /// Sets the search text (as typed).
    void setQuery(const QString& text);
    /// Display texts of the listed commands, best match first (for tests).
    QStringList listedTexts() const;
    /// Display text of the selected command (empty when none).
    QString selectedText() const;
    /// Runs the selected command (if enabled) after closing the palette; false when none.
    bool runSelected();

    QLineEdit* searchField() const noexcept { return field_; }
    /// The card (geometry in palette coordinates; for tests and screenshots).
    QWidget* card() const noexcept { return card_; }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

private:
    void refill();
    void placeCard();
    void restyle();
    void step(int delta);

    QWidget* card_ = nullptr;
    QLineEdit* field_ = nullptr;
    QListWidget* list_ = nullptr;
    QLabel* footer_ = nullptr;
    QPointer<QWidget> previousFocus_;
    std::vector<PaletteCommand> commands_;
    std::vector<int> shown_;
};

} // namespace fos::app::gui
