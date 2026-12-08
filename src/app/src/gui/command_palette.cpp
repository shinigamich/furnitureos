// SPDX-License-Identifier: AGPL-3.0-only
#include "command_palette.hpp"

#include "theme_manager.hpp"

#include <QAction>
#include <QApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QScreen>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWidgetAction>

#include <algorithm>

namespace fos::app::gui {

namespace {

constexpr int kDetailRole = Qt::UserRole + 1; ///< "File ▸ Export   Ctrl+E", painted right-aligned
constexpr int kIndexRole = Qt::UserRole + 2;  ///< index into the palette's commands

bool searchable(const QAction* a) {
    return a && !a->isSeparator() && !a->menu() && a->isVisible() && !qobject_cast<const QWidgetAction*>(a) &&
           !commandDisplayText(a->text()).isEmpty();
}

void addMenu(const QMenu* menu, const QString& path, std::vector<PaletteCommand>& out, QList<const QAction*>& seen) {
    for (QAction* a : menu->actions()) {
        if (a->menu()) {
            addMenu(a->menu(), path + QString::fromUtf8(" ▸ ") + commandDisplayText(a->text()), out, seen);
            continue;
        }
        if (!searchable(a) || seen.contains(a)) continue;
        seen << a;
        out.push_back({a, {a->text(), path, a->shortcut().toString(QKeySequence::NativeText), a->isEnabled()}});
    }
}

/// Paints the menu path and shortcut right-aligned and muted after the command text.
class DetailDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        QStyledItemDelegate::paint(painter, option, index);
        const QString detail = index.data(kDetailRole).toString();
        if (detail.isEmpty()) return;
        painter->save();
        const bool selected = option.state & QStyle::State_Selected;
        painter->setPen(selected ? option.palette.color(QPalette::HighlightedText) : ThemeManager::instance().mutedText());
        const QRect r = option.rect.adjusted(0, 0, -10, 0);
        painter->drawText(r, Qt::AlignRight | Qt::AlignVCenter, detail);
        painter->restore();
    }
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        QSize s = QStyledItemDelegate::sizeHint(option, index);
        s.setHeight(std::max(s.height(), option.fontMetrics.height() + 10));
        return s;
    }
};

} // namespace

std::vector<PaletteCommand> collectCommands(const QMenuBar* menuBar, const QList<QToolBar*>& toolBars,
                                            const QList<QAction*>& extra) {
    std::vector<PaletteCommand> out;
    QList<const QAction*> seen;
    if (menuBar)
        for (QAction* top : menuBar->actions())
            if (top->menu()) addMenu(top->menu(), commandDisplayText(top->text()), out, seen);
    QList<QAction*> rest;
    for (const QToolBar* bar : toolBars)
        if (bar) rest << bar->actions();
    rest << extra;
    for (QAction* a : rest) {
        if (!searchable(a) || seen.contains(a)) continue;
        seen << a;
        out.push_back({a, {a->text(), QString(), a->shortcut().toString(QKeySequence::NativeText), a->isEnabled()}});
    }
    return out;
}

CommandPalette::CommandPalette(QWidget* parent) : QFrame(parent, Qt::Popup) {
    setObjectName(QStringLiteral("commandPalette"));
    setFrameShape(QFrame::StyledPanel);
    field_ = new QLineEdit(this);
    field_->setObjectName(QStringLiteral("commandSearchField"));
    field_->setPlaceholderText(tr("Type a command, e.g. \"save\", \"export pdf\", \"measure\""));
    field_->setClearButtonEnabled(true);
    list_ = new QListWidget(this);
    list_->setObjectName(QStringLiteral("commandSearchList"));
    list_->setItemDelegate(new DetailDelegate(list_));
    list_->setUniformItemSizes(true);
    list_->setFocusPolicy(Qt::NoFocus);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(4);
    layout->addWidget(field_);
    layout->addWidget(list_);
    resize(560, 380);
    connect(field_, &QLineEdit::textChanged, this, &CommandPalette::refill);
    connect(field_, &QLineEdit::returnPressed, this, [this] { runSelected(); });
    connect(list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        list_->setCurrentItem(item);
        runSelected();
    });
    field_->installEventFilter(this);
}

void CommandPalette::open(std::vector<PaletteCommand> commands, QWidget* anchor) {
    commands_ = std::move(commands);
    field_->clear();
    refill();
    if (anchor) {
        const QPoint top = anchor->mapToGlobal(QPoint(anchor->width() / 2, anchor->height() + 4));
        QPoint at(top.x() - width() / 2, top.y());
        if (const QScreen* screen = anchor->screen()) {
            const QRect area = screen->availableGeometry();
            at.setX(std::clamp(at.x(), area.left(), std::max(area.left(), area.right() - width())));
        }
        move(at);
    }
    show();
    raise();
    activateWindow();
    field_->setFocus();
}

void CommandPalette::setQuery(const QString& text) { field_->setText(text); }

QStringList CommandPalette::listedTexts() const {
    QStringList out;
    for (int i = 0; i < list_->count(); ++i) out << list_->item(i)->text();
    return out;
}

void CommandPalette::refill() {
    std::vector<CommandCandidate> candidates;
    candidates.reserve(commands_.size());
    for (const PaletteCommand& c : commands_) {
        CommandCandidate candidate = c.candidate;
        if (c.action) candidate.enabled = c.action->isEnabled(); // as it is now
        else candidate.text.clear();                             // deleted meanwhile: never listed
        candidates.push_back(candidate);
    }
    shown_ = searchCommands(candidates, field_->text(), 60);
    list_->clear();
    for (int index : shown_) {
        const CommandCandidate& c = candidates[static_cast<std::size_t>(index)];
        auto* item = new QListWidgetItem(commandDisplayText(c.text), list_);
        QStringList detail;
        if (!c.path.isEmpty()) detail << c.path;
        if (!c.shortcut.isEmpty()) detail << c.shortcut;
        item->setData(kDetailRole, detail.join(QStringLiteral("   ")));
        item->setData(kIndexRole, index);
        if (const QAction* a = commands_[static_cast<std::size_t>(index)].action) item->setIcon(a->icon());
        if (!c.enabled) item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
    }
    for (int i = 0; i < list_->count(); ++i)
        if (list_->item(i)->flags() & Qt::ItemIsEnabled) {
            list_->setCurrentRow(i);
            break;
        }
}

bool CommandPalette::runSelected() {
    QListWidgetItem* item = list_->currentItem();
    if (!item || !(item->flags() & Qt::ItemIsEnabled)) return false;
    const int index = item->data(kIndexRole).toInt();
    QPointer<QAction> action = commands_[static_cast<std::size_t>(index)].action;
    if (!action || !action->isEnabled()) return false;
    hide();
    // After the popup has closed (the command may open a dialog).
    QTimer::singleShot(0, action.data(), [action] {
        if (action) action->trigger();
    });
    return true;
}

bool CommandPalette::eventFilter(QObject* watched, QEvent* event) {
    if (watched == field_ && event->type() == QEvent::KeyPress) {
        const auto* key = static_cast<QKeyEvent*>(event);
        const int count = list_->count();
        auto step = [&](int delta) {
            if (count == 0) return;
            int row = list_->currentRow();
            for (int n = 0; n < count; ++n) {
                row = (row + delta + count) % count;
                if (list_->item(row)->flags() & Qt::ItemIsEnabled) break;
            }
            list_->setCurrentRow(row);
        };
        switch (key->key()) {
        case Qt::Key_Down: step(1); return true;
        case Qt::Key_Up: step(-1); return true;
        case Qt::Key_PageDown: step(8); return true;
        case Qt::Key_PageUp: step(-8); return true;
        case Qt::Key_Escape: hide(); return true;
        default: break;
        }
    }
    return QFrame::eventFilter(watched, event);
}

} // namespace fos::app::gui
