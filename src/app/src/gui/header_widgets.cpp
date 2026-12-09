// SPDX-License-Identifier: AGPL-3.0-only
#include "header_widgets.hpp"

#include "fos/app/theme.hpp"
#include "icons.hpp"
#include "theme_manager.hpp"

#include <QEnterEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace fos::app::gui {

ChromeColors chromeColors() {
    const ThemeColors& c = ThemeManager::instance().colors();
    const ThemeTokens t = ThemeManager::instance().tokens();
    const bool dark = isDarkTheme(c);
    ChromeColors k;
    k.chrome = t.surface0;
    k.surface = t.surface1;
    k.line = mixColors(t.surface0, t.text, dark ? 0.10 : 0.11);
    k.hover = mixColors(t.surface0, t.text, dark ? 0.08 : 0.07);
    k.pressed = mixColors(t.surface0, t.text, dark ? 0.14 : 0.12);
    k.text = t.text;
    k.muted = t.textMuted;
    k.accent = t.accent;
    k.field = dark ? mixColors(t.surface0, QColor(255, 255, 255), 0.05) : mixColors(t.surface0, QColor(255, 255, 255), 0.6);
    k.fieldBorder = mixColors(t.surface0, t.text, dark ? 0.12 : 0.13);
    k.tag = mixColors(t.surface0, t.text, dark ? 0.09 : 0.08);
    k.radius = t.radius;
    return k;
}

namespace {

/// Pixmap of a theme icon tinted with `color` (fosIcon tints with the palette; the chrome
/// wants its own muted / text colours).
QPixmap tintedIcon(const QString& name, int size, const QColor& color, qreal dpr) {
    QPixmap pm = fosIcon(name).pixmap(QSize(size, size), dpr);
    if (pm.isNull()) return pm;
    QPainter p(&pm);
    p.setCompositionMode(QPainter::CompositionMode_SourceIn);
    p.fillRect(pm.rect(), color);
    return pm;
}

} // namespace

// ------------------------------------------------------------------- ChromeIconButton

ChromeIconButton::ChromeIconButton(const QString& iconName, QWidget* parent)
    : QAbstractButton(parent), iconName_(iconName) {
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, qOverload<>(&QWidget::update));
}

QSize ChromeIconButton::sizeHint() const { return {28, 28}; }

void ChromeIconButton::paintEvent(QPaintEvent*) {
    const ChromeColors k = chromeColors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    if (isDown() || hovered_ || hasFocus()) {
        p.setPen(Qt::NoPen);
        p.setBrush(isDown() ? k.pressed : k.hover);
        p.drawRoundedRect(r, k.radius, k.radius);
    }
    const int s = 16;
    const QPixmap pm = tintedIcon(iconName_, s, hovered_ ? k.text : mixColors(k.text, k.muted, 0.35), devicePixelRatioF());
    p.drawPixmap(QPoint((width() - s) / 2, (height() - s) / 2), pm);
}

void ChromeIconButton::enterEvent(QEnterEvent* event) {
    hovered_ = true;
    update();
    QAbstractButton::enterEvent(event);
}

void ChromeIconButton::leaveEvent(QEvent* event) {
    hovered_ = false;
    update();
    QAbstractButton::leaveEvent(event);
}

// ------------------------------------------------------------------------- SearchBox

SearchBox::SearchBox(QWidget* parent) : QAbstractButton(parent) {
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, qOverload<>(&QWidget::update));
}

void SearchBox::setShortcutHint(const QString& hint) {
    hint_ = hint;
    updateGeometry();
    update();
}

QSize SearchBox::sizeHint() const { return {std::max(240, minimumSizeHint().width()), 26}; }

QSize SearchBox::minimumSizeHint() const {
    const QFontMetrics fm(font());
    return {28 + fm.horizontalAdvance(text()) + 16 + fm.horizontalAdvance(hint_) + 20, 26};
}

void SearchBox::paintEvent(QPaintEvent*) {
    const ChromeColors k = chromeColors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    p.setPen(QPen(hovered_ || hasFocus() ? mixColors(k.fieldBorder, k.text, 0.25) : k.fieldBorder, 1.0));
    p.setBrush(hovered_ ? mixColors(k.field, k.text, 0.03) : k.field);
    p.drawRoundedRect(r, k.radius, k.radius);

    const int s = 14;
    p.drawPixmap(QPoint(9, (height() - s) / 2), tintedIcon(QStringLiteral("search"), s, k.muted, devicePixelRatioF()));
    const QFontMetrics fm(font());
    int right = width() - 6;
    if (!hint_.isEmpty()) {
        QFont small = font();
        small.setPointSizeF(std::max(6.0, font().pointSizeF() * 0.86));
        const QFontMetrics sm(small);
        const int w = sm.horizontalAdvance(hint_) + 10;
        const QRectF key(right - w, (height() - 18) / 2.0, w, 18);
        p.setPen(Qt::NoPen);
        p.setBrush(k.tag);
        p.drawRoundedRect(key, 4, 4);
        p.setPen(k.muted);
        p.setFont(small);
        p.drawText(key, Qt::AlignCenter, hint_);
        p.setFont(font());
        right = static_cast<int>(key.left()) - 8;
    }
    p.setPen(k.muted);
    const QRect textRect(9 + s + 7, 0, std::max(0, right - (9 + s + 7)), height());
    p.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, fm.elidedText(text(), Qt::ElideRight, textRect.width()));
}

void SearchBox::enterEvent(QEnterEvent* event) {
    hovered_ = true;
    update();
    QAbstractButton::enterEvent(event);
}

void SearchBox::leaveEvent(QEvent* event) {
    hovered_ = false;
    update();
    QAbstractButton::leaveEvent(event);
}

// ---------------------------------------------------------------------- WindowButton

WindowButton::WindowButton(Kind kind, QWidget* parent) : QAbstractButton(parent), kind_(kind) {
    setFocusPolicy(Qt::NoFocus);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, qOverload<>(&QWidget::update));
}

void WindowButton::setRestoreGlyph(bool restore) {
    if (restore_ == restore) return;
    restore_ = restore;
    update();
}

void WindowButton::setExternalState(bool hovered, bool pressed) {
    if (externalHover_ == hovered && externalDown_ == pressed) return;
    externalHover_ = hovered;
    externalDown_ = pressed;
    update();
}

QSize WindowButton::sizeHint() const { return {46, 38}; }

void WindowButton::paintEvent(QPaintEvent*) {
    const ChromeColors k = chromeColors();
    const bool hover = hovered_ || externalHover_;
    const bool down = isDown() || externalDown_;
    QPainter p(this);
    QColor glyph = k.text;
    if (hover || down) {
        if (kind_ == Kind::Close) {
            // Windows 11 close colours: #C42B1C under the mouse, a little lighter while pressed.
            p.fillRect(rect(), down ? QColor(0xC4, 0x2B, 0x1C, 230) : QColor(0xC4, 0x2B, 0x1C));
            glyph = QColor(255, 255, 255);
        } else {
            p.fillRect(rect(), down ? k.pressed : k.hover);
        }
    } else if (!isActiveWindow()) {
        glyph = k.muted;
    }
    // Glyphs on whole device pixels: 10 logical px wide, 1 device px thick (crisp at any scale).
    const qreal dpr = devicePixelRatioF();
    const qreal px = 1.0 / dpr;
    const qreal size = 10.0;
    const qreal cx = std::round(width() / 2.0 * dpr) / dpr;
    const qreal cy = std::round(height() / 2.0 * dpr) / dpr;
    QPen pen(glyph, std::max(1.0, dpr) * px);
    pen.setCapStyle(Qt::SquareCap);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    switch (kind_) {
    case Kind::Minimize: p.drawLine(QPointF(cx - size / 2, cy + px / 2), QPointF(cx + size / 2, cy + px / 2)); break;
    case Kind::Maximize:
        p.setRenderHint(QPainter::Antialiasing);
        if (restore_) {
            const QRectF front(cx - size / 2 + px / 2, cy - size / 2 + 2 + px / 2, size - 2, size - 2);
            p.drawRoundedRect(front, 1.2, 1.2);
            const QPointF back[] = {{front.left() + 2, front.top()},
                                    {front.left() + 2, front.top() - 2},
                                    {front.right() + 2, front.top() - 2},
                                    {front.right() + 2, front.bottom() - 2},
                                    {front.right(), front.bottom() - 2}};
            p.drawPolyline(back, 5);
        } else {
            p.drawRoundedRect(QRectF(cx - size / 2 + px / 2, cy - size / 2 + px / 2, size - px, size - px), 1.2, 1.2);
        }
        break;
    case Kind::Close:
        p.setRenderHint(QPainter::Antialiasing);
        p.drawLine(QPointF(cx - size / 2, cy - size / 2), QPointF(cx + size / 2, cy + size / 2));
        p.drawLine(QPointF(cx + size / 2, cy - size / 2), QPointF(cx - size / 2, cy + size / 2));
        break;
    }
}

void WindowButton::enterEvent(QEnterEvent* event) {
    hovered_ = true;
    update();
    QAbstractButton::enterEvent(event);
}

void WindowButton::leaveEvent(QEvent* event) {
    hovered_ = false;
    update();
    QAbstractButton::leaveEvent(event);
}

} // namespace fos::app::gui
