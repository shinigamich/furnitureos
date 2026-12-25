// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// The Delete key of a list that has its own "Remove" button. Without this the key reaches the
/// main window, whose Delete item action removes the selected CABINET.
#include <QEvent>
#include <QKeyEvent>
#include <QObject>
#include <QPushButton>
#include <QTimer>
#include <QWidget>

namespace fos::app::gui {

/// Plain Delete (also on the keypad); not QKeySequence::Delete, which includes Ctrl+D on Linux.
inline bool isDeleteKey(const QKeyEvent& key) {
    return key.key() == Qt::Key_Delete && (key.modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier;
}

/// Event filter (child of the list): Delete presses `button`. While the button is disabled the key does
/// nothing, or with `passWhenDisabled` goes on to the window.
class DeleteKeyFilter : public QObject {
public:
    DeleteKeyFilter(QWidget* list, QPushButton* button, bool passWhenDisabled = false)
        : QObject(list), button_(button), passWhenDisabled_(passWhenDisabled) {
        list->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) {
            if (isDeleteKey(*static_cast<QKeyEvent*>(event)) && (button_->isEnabled() || !passWhenDisabled_)) {
                // Later: the click may rebuild and destroy the list that is handling this event.
                if (event->type() == QEvent::KeyPress) QTimer::singleShot(0, button_, &QPushButton::click);
                event->accept();
                return true;
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QPushButton* button_;
    bool passWhenDisabled_;
};

} // namespace fos::app::gui
