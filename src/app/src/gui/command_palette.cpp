// SPDX-License-Identifier: AGPL-3.0-only
#include "command_palette.hpp"

#include "fos/app/theme.hpp"
#include "icons.hpp"
#include "theme_manager.hpp"

#include <QAction>
#include <QApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWidgetAction>

#include <algorithm>
#include <cstdlib>

namespace fos::app::gui {

namespace {

constexpr int kPathRole = Qt::UserRole + 1;     ///< menu path "File ▸ Export"
constexpr int kShortcutRole = Qt::UserRole + 2; ///< shortcut text
constexpr int kIndexRole = Qt::UserRole + 3;    ///< index into the palette's commands
constexpr int kRowHeight = 36;                  ///< px
constexpr int kVisibleRows = 9;
constexpr int kCardWidth = 640; ///< px, at most
constexpr int kCardRadius = 10; ///< px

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

struct CardColors {
    QColor card, border, text, muted, disabled, selected, tag, scrim;
};

CardColors cardColors() {
    const ThemeColors& c = ThemeManager::instance().colors();
    const ThemeTokens t = ThemeManager::instance().tokens();
    const bool dark = isDarkTheme(c);
    CardColors k;
    k.card = t.surface2;
    k.border = t.borderStrong;
    k.text = t.text;
    k.muted = t.textMuted;
    k.disabled = t.textDisabled;
    k.selected = mixColors(t.surface2, t.accent, dark ? 0.26 : 0.15);
    k.tag = mixColors(t.surface2, t.text, dark ? 0.1 : 0.07);
    k.scrim = QColor(0, 0, 0, dark ? 96 : 56);
    return k;
}

/// The card's rounded background and border, and the line below the search field.
class Card : public QWidget {
public:
    using QWidget::QWidget;
    QWidget* field = nullptr;

protected:
    void paintEvent(QPaintEvent*) override {
        const CardColors k = cardColors();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(k.border, 1));
        p.setBrush(k.card);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), kCardRadius, kCardRadius);
        if (field) {
            const qreal y = field->geometry().bottom() + 6.5;
            p.setPen(QPen(mixColors(k.card, k.text, 0.1), 1));
            p.drawLine(QPointF(1, y), QPointF(width() - 1, y));
        }
    }
};

/// One row: icon, name, menu path (muted) and the shortcut in a key box on the right.
class RowDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const CardColors k = cardColors();
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const bool enabled = index.flags() & Qt::ItemIsEnabled;
        const bool selected = option.state & QStyle::State_Selected;
        const QRect row = option.rect.adjusted(2, 1, -2, -1);
        if (selected) {
            p->setPen(Qt::NoPen);
            p->setBrush(k.selected);
            p->drawRoundedRect(QRectF(row), 6, 6);
        }
        int x = row.left() + 10;
        const QIcon icon = index.data(Qt::DecorationRole).value<QIcon>();
        if (!icon.isNull()) icon.paint(p, QRect(x, row.center().y() - 9, 18, 18), Qt::AlignCenter, enabled ? QIcon::Normal : QIcon::Disabled);
        x += 28;

        int right = row.right() - 10;
        const QString shortcut = index.data(kShortcutRole).toString();
        QFont small = option.font;
        small.setPointSizeF(std::max(6.0, option.font.pointSizeF() * 0.88));
        const QFontMetrics sm(small);
        if (!shortcut.isEmpty()) {
            const int w = sm.horizontalAdvance(shortcut) + 12;
            const QRectF key(right - w, row.center().y() - 10.5, w, 21);
            p->setPen(Qt::NoPen);
            p->setBrush(k.tag);
            p->drawRoundedRect(key, 4, 4);
            p->setFont(small);
            p->setPen(enabled ? k.muted : k.disabled);
            p->drawText(key, Qt::AlignCenter, shortcut);
            right = static_cast<int>(key.left()) - 12;
        }
        p->setFont(option.font);
        const QFontMetrics fm = p->fontMetrics();
        const QString name = index.data(Qt::DisplayRole).toString();
        const int available = std::max(0, right - x);
        const int fullWidth = fm.horizontalAdvance(name) + 1;
        const int nameWidth = std::min(fullWidth, available);
        p->setPen(enabled ? k.text : k.disabled);
        p->drawText(QRect(x, row.top(), nameWidth, row.height()), Qt::AlignLeft | Qt::AlignVCenter,
                    fullWidth <= available ? name : fm.elidedText(name, Qt::ElideRight, nameWidth));
        const QString path = index.data(kPathRole).toString();
        const int pathLeft = x + nameWidth + 12;
        if (!path.isEmpty() && right - pathLeft > 30) {
            p->setFont(small);
            p->setPen(enabled ? k.muted : k.disabled);
            p->drawText(QRect(pathLeft, row.top(), right - pathLeft, row.height()), Qt::AlignLeft | Qt::AlignVCenter,
                        sm.elidedText(path, Qt::ElideRight, right - pathLeft));
        }
        p->restore();
    }
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const override {
        return {option.rect.width(), kRowHeight};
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

CommandPalette::CommandPalette(QWidget* host) : QWidget(host) {
    setObjectName(QStringLiteral("commandPalette"));
    setVisible(false);
    auto* card = new Card(this);
    card->setObjectName(QStringLiteral("commandPaletteCard"));
    card_ = card;
    field_ = new QLineEdit(card_);
    field_->setObjectName(QStringLiteral("commandSearchField"));
    field_->setPlaceholderText(tr("Type a command, e.g. \"save\", \"export pdf\", \"measure\""));
    field_->setClearButtonEnabled(true);
    field_->setFrame(false);
    field_->addAction(fosIcon(QStringLiteral("search")), QLineEdit::LeadingPosition);
    card->field = field_;
    list_ = new QListWidget(card_);
    list_->setObjectName(QStringLiteral("commandSearchList"));
    list_->setItemDelegate(new RowDelegate(list_));
    list_->setUniformItemSizes(true);
    list_->setFocusPolicy(Qt::NoFocus);
    list_->setFrameShape(QFrame::NoFrame);
    list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list_->setMouseTracking(true);
    footer_ = new QLabel(card_);
    footer_->setObjectName(QStringLiteral("commandPaletteFooter"));
    auto* layout = new QVBoxLayout(card_);
    layout->setContentsMargins(8, 8, 8, 6);
    layout->setSpacing(12);
    layout->addWidget(field_);
    layout->addWidget(list_, 1);
    layout->addWidget(footer_);
    connect(field_, &QLineEdit::textChanged, this, &CommandPalette::refill);
    connect(field_, &QLineEdit::returnPressed, this, [this] { runSelected(); });
    connect(list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        list_->setCurrentItem(item);
        runSelected();
    });
    field_->installEventFilter(this);
    host->installEventFilter(this);
    restyle();
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, &CommandPalette::restyle);
}

void CommandPalette::restyle() {
    const CardColors k = cardColors();
    QFont big = font();
    if (big.pointSizeF() > 0) big.setPointSizeF(big.pointSizeF() * 1.12);
    field_->setFont(big);
    QFont small = font();
    if (small.pointSizeF() > 0) small.setPointSizeF(std::max(6.0, small.pointSizeF() * 0.88));
    footer_->setFont(small);
    card_->setStyleSheet(QStringLiteral(
                             "#commandSearchField { background: transparent; border: none; color: %1; padding: 4px 2px;"
                             " selection-background-color: %3; }"
                             "#commandSearchList { background: transparent; border: none; outline: none; }"
                             "#commandPaletteFooter { color: %2; padding: 0px 6px; }")
                             .arg(k.text.name(), k.muted.name(), k.selected.name()));
    update();
}

void CommandPalette::open(std::vector<PaletteCommand> commands) {
    commands_ = std::move(commands);
    if (QWidget* focus = QApplication::focusWidget(); focus && focus != field_) previousFocus_ = focus;
    field_->clear();
    refill();
    setGeometry(parentWidget()->rect());
    placeCard();
    show();
    raise();
    field_->setFocus(Qt::PopupFocusReason);
}

void CommandPalette::dismiss() {
    if (!isVisible()) return;
    hide();
    if (previousFocus_) previousFocus_->setFocus(Qt::PopupFocusReason);
}

void CommandPalette::setQuery(const QString& text) { field_->setText(text); }

QStringList CommandPalette::listedTexts() const {
    QStringList out;
    for (int i = 0; i < list_->count(); ++i) out << list_->item(i)->text();
    return out;
}

QString CommandPalette::selectedText() const {
    const QListWidgetItem* item = list_->currentItem();
    return item ? item->text() : QString();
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
        item->setData(kPathRole, c.path);
        item->setData(kShortcutRole, c.shortcut);
        item->setData(kIndexRole, index);
        if (const QAction* a = commands_[static_cast<std::size_t>(index)].action) item->setIcon(a->icon());
        if (!c.enabled) item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
        QStringList tip;
        if (!c.path.isEmpty()) tip << c.path;
        if (!c.shortcut.isEmpty()) tip << c.shortcut;
        if (!c.enabled) tip << tr("not available now");
        item->setToolTip(tip.join(QStringLiteral(" · ")));
    }
    for (int i = 0; i < list_->count(); ++i)
        if (list_->item(i)->flags() & Qt::ItemIsEnabled) {
            list_->setCurrentRow(i);
            break;
        }
    if (list_->count() == 0)
        footer_->setText(field_->text().trimmed().isEmpty() ? tr("No commands available")
                                                            : tr("No command matches \"%1\"").arg(field_->text().trimmed()));
    else
        footer_->setText(tr("↑ ↓ select    Enter run    Esc close"));
    placeCard();
}

void CommandPalette::placeCard() {
    const QWidget* host = parentWidget();
    if (!host) return;
    const int w = std::min(kCardWidth, std::max(260, host->width() - 48));
    const int rows = std::clamp(list_->count(), 1, kVisibleRows);
    const int fieldH = field_->sizeHint().height();
    const int footerH = footer_->sizeHint().height();
    const int h = 8 + fieldH + 12 + rows * kRowHeight + 4 + 12 + footerH + 6;
    const int top = std::max(16, std::min(host->height() / 8, 110));
    card_->setGeometry((width() - w) / 2, top, w, std::min(h, std::max(120, height() - top - 16)));
    update();
}

bool CommandPalette::runSelected() {
    QListWidgetItem* item = list_->currentItem();
    if (!item || !(item->flags() & Qt::ItemIsEnabled)) return false;
    const int index = item->data(kIndexRole).toInt();
    QPointer<QAction> action = commands_[static_cast<std::size_t>(index)].action;
    if (!action || !action->isEnabled()) return false;
    dismiss();
    // After the palette has closed (the command may open a dialog).
    QTimer::singleShot(0, action.data(), [action] {
        if (action) action->trigger();
    });
    return true;
}

void CommandPalette::step(int delta) {
    const int count = list_->count();
    if (count == 0) return;
    int row = list_->currentRow();
    const int dir = delta > 0 ? 1 : -1;
    // Page keys stop at the ends; arrows wrap around.
    if (std::abs(delta) > 1) row = std::clamp(row + delta, 0, count - 1);
    else row = (row + delta + count) % count;
    for (int n = 0; n < count && !(list_->item(row)->flags() & Qt::ItemIsEnabled); ++n) row = (row + dir + count) % count;
    list_->setCurrentRow(row);
}

bool CommandPalette::eventFilter(QObject* watched, QEvent* event) {
    if (watched == parentWidget() && event->type() == QEvent::Resize && isVisible()) {
        setGeometry(parentWidget()->rect());
        placeCard();
    }
    if (watched == field_ && event->type() == QEvent::KeyPress) {
        const auto* key = static_cast<QKeyEvent*>(event);
        const int count = list_->count();
        switch (key->key()) {
        case Qt::Key_Down: step(1); return true;
        case Qt::Key_Up: step(-1); return true;
        case Qt::Key_PageDown: step(kVisibleRows - 1); return true;
        case Qt::Key_PageUp: step(-(kVisibleRows - 1)); return true;
        case Qt::Key_Home:
            if (key->modifiers() & Qt::ControlModifier && count > 0) {
                list_->setCurrentRow(count - 1);
                step(1); // the first enabled row
                return true;
            }
            break;
        case Qt::Key_End:
            if (key->modifiers() & Qt::ControlModifier && count > 0) {
                list_->setCurrentRow(0);
                step(-1); // the last enabled row
                return true;
            }
            break;
        case Qt::Key_Escape: dismiss(); return true;
        default: break;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void CommandPalette::paintEvent(QPaintEvent*) {
    const CardColors k = cardColors();
    QPainter p(this);
    p.fillRect(rect(), k.scrim);
    // A soft shadow below the card.
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    const QRectF r = card_->geometry();
    for (int i = 1; i <= 12; ++i) {
        p.setBrush(QColor(0, 0, 0, std::max(1, 22 - i * 2)));
        p.drawRoundedRect(r.adjusted(-i, -i + 4, i, i + 4), kCardRadius + i, kCardRadius + i);
    }
}

void CommandPalette::mousePressEvent(QMouseEvent* event) {
    // A click outside the card closes the palette.
    if (!card_->geometry().contains(event->position().toPoint())) dismiss();
    event->accept();
}

} // namespace fos::app::gui
