// SPDX-License-Identifier: AGPL-3.0-only
#include "project_tab_bar.hpp"

#include "fos/app/theme.hpp"
#include "header_widgets.hpp"
#include "theme_manager.hpp"

#include <QApplication>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>

#include <algorithm>
#include <utility>

namespace fos::app::gui {

namespace {
constexpr int kStripHeight = 34; ///< px, the whole row
constexpr int kTabTop = 5;       ///< px of chrome above a tab
constexpr int kPadLeft = 14;     ///< px before the name
constexpr int kCloseSize = 16;   ///< px, square close / modified area
constexpr int kPadRight = 8;     ///< px after the close area
constexpr int kMinTabWidth = 96;
constexpr int kMaxTabWidth = 220;
constexpr int kMinShrunkWidth = 72; ///< narrowest a tab gets before the scroll buttons appear
} // namespace

// ---------------------------------------------------------------------- ProjectTabBar

ProjectTabBar::ProjectTabBar(QWidget* parent) : QTabBar(parent) {
    setObjectName(QStringLiteral("projectTabBar"));
    setDrawBase(false);
    setExpanding(false);
    setMovable(false); // reordering is done here (dragTo), with the custom painting
    setTabsClosable(false); // the close glyph is painted; no QAbstractButton per tab
    setElideMode(Qt::ElideRight);
    setUsesScrollButtons(true);
    setDocumentMode(true);
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    connect(this, &QTabBar::tabMoved, this, [this](int from, int to) {
        if (from >= 0 && to >= 0 && from < modified_.size() && to < modified_.size()) modified_.move(from, to);
    });
    auto restyle = [this] {
        const ChromeColors k = chromeColors();
        // QTabBar's own scroll arrows, flat on the chrome.
        setStyleSheet(QStringLiteral("QTabBar#projectTabBar QToolButton { background: %1; border: none; }"
                                     "QTabBar#projectTabBar QToolButton:hover { background: %2; }")
                          .arg(k.chrome.name(), k.hover.name()));
        update();
    };
    restyle();
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, restyle);
}

void ProjectTabBar::setTabModified(int index, bool modified) {
    if (index < 0 || index >= modified_.size() || modified_[index] == modified) return;
    modified_[index] = modified;
    update();
}

bool ProjectTabBar::isTabModified(int index) const {
    return index >= 0 && index < modified_.size() && modified_[index];
}

QRect ProjectTabBar::closeRectFor(const QRect& tab) const {
    const int cy = tab.top() + kTabTop + (tab.height() - kTabTop) / 2;
    return {tab.right() - kPadRight - kCloseSize + 1, cy - kCloseSize / 2, kCloseSize, kCloseSize};
}

bool ProjectTabBar::showsClose(int index) const {
    return index == hoverIndex_ || index == dragIndex_ || (index == currentIndex() && !isTabModified(index));
}

QRect ProjectTabBar::closeRect(int index) const {
    if (index < 0 || index >= count() || !showsClose(index)) return {};
    return closeRectFor(tabRect(index));
}

QSize ProjectTabBar::tabSizeHint(int index) const {
    const int text = fontMetrics().horizontalAdvance(tabText(index));
    return {std::clamp(kPadLeft + text + 8 + kCloseSize + kPadRight, kMinTabWidth, kMaxTabWidth), kStripHeight};
}

QSize ProjectTabBar::minimumTabSizeHint(int index) const {
    return {std::min(tabSizeHint(index).width(), kMinShrunkWidth), kStripHeight};
}

QSize ProjectTabBar::minimumSizeHint() const {
    const QSize base = QTabBar::minimumSizeHint();
    return {std::min(base.width(), sizeHint().width()), base.height()};
}

void ProjectTabBar::paintTab(QPainter& p, int index, const QRect& r) const {
    const ChromeColors k = chromeColors();
    const bool active = index == currentIndex();
    const bool hover = index == hoverIndex_;
    const QRectF shape = QRectF(r).adjusted(1, kTabTop, -1, 0);
    if (active) {
        // Rounded top corners, open at the bottom: the tab continues into the content.
        const qreal rad = 7;
        QPainterPath path;
        path.moveTo(shape.left(), shape.bottom() + 1);
        path.lineTo(shape.left(), shape.top() + rad);
        path.arcTo(QRectF(shape.left(), shape.top(), 2 * rad, 2 * rad), 180, -90);
        path.lineTo(shape.right() - rad, shape.top());
        path.arcTo(QRectF(shape.right() - 2 * rad, shape.top(), 2 * rad, 2 * rad), 90, -90);
        path.lineTo(shape.right(), shape.bottom() + 1);
        p.setPen(Qt::NoPen);
        p.setBrush(k.surface);
        p.drawPath(path);
        p.setPen(QPen(k.line, 1));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path.translated(0.5, 0.5));
    } else if (hover) {
        p.setPen(Qt::NoPen);
        p.setBrush(k.hover);
        p.drawRoundedRect(shape.adjusted(2, 1, -2, -4), k.radius, k.radius);
    }

    const QRect close = closeRectFor(r);
    const QRect text(r.left() + kPadLeft, r.top() + kTabTop, std::max(0, close.left() - 6 - (r.left() + kPadLeft)),
                     r.height() - kTabTop);
    p.setPen(active ? k.text : (hover ? mixColors(k.muted, k.text, 0.5) : k.muted));
    p.drawText(text, Qt::AlignLeft | Qt::AlignVCenter, fontMetrics().elidedText(tabText(index), Qt::ElideRight, text.width()));

    const QColor bg = active ? k.surface : (hover ? k.hover : k.chrome);
    if (showsClose(index)) {
        if (hover && hoverClose_) {
            p.setPen(Qt::NoPen);
            p.setBrush(mixColors(bg, k.text, 0.14));
            p.drawRoundedRect(QRectF(close), 4, 4);
        }
        QPen pen(active || hover ? k.text : k.muted, 1.3);
        pen.setCapStyle(Qt::RoundCap);
        p.setPen(pen);
        const QPointF c = QRectF(close).center();
        const qreal d = 3.5;
        p.drawLine(c + QPointF(-d, -d), c + QPointF(d, d));
        p.drawLine(c + QPointF(d, -d), c + QPointF(-d, d));
    } else if (isTabModified(index)) {
        p.setPen(Qt::NoPen);
        p.setBrush(active ? k.text : mixColors(k.muted, k.text, 0.3));
        p.drawEllipse(QRectF(close).center(), 3.5, 3.5);
    }
}

void ProjectTabBar::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const ChromeColors k = chromeColors();
    const int current = currentIndex();
    for (int i = 0; i < count(); ++i)
        if (i != dragIndex_) paintTab(p, i, tabRect(i));
    // Hairline separators between two quiet tabs.
    p.setPen(QPen(k.line, 1));
    auto quiet = [&](int i) { return i != current && i != hoverIndex_ && i != dragIndex_; };
    for (int i = 0; i + 1 < count(); ++i) {
        if (!quiet(i) || !quiet(i + 1)) continue;
        const QRect r = tabRect(i);
        const qreal x = r.right() + 0.5;
        p.drawLine(QPointF(x, r.top() + kTabTop + 8), QPointF(x, r.bottom() - 6));
    }
    if (dragIndex_ >= 0) {
        QRect r = tabRect(dragIndex_);
        r.moveLeft(dragX_);
        paintTab(p, dragIndex_, r);
    }
}

void ProjectTabBar::setHover(int index, bool overClose) {
    if (index == hoverIndex_ && overClose == hoverClose_) return;
    hoverIndex_ = index;
    hoverClose_ = overClose;
    update();
}

void ProjectTabBar::mousePressEvent(QMouseEvent* event) {
    const QPoint pos = event->position().toPoint();
    const int index = tabAt(pos);
    setHover(index, index >= 0 && closeRectFor(tabRect(index)).contains(pos));
    if (event->button() == Qt::MiddleButton) {
        event->accept(); // closes on release
        return;
    }
    if (event->button() == Qt::LeftButton && index >= 0 && closeRect(index).contains(pos)) {
        pressClose_ = index;
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton && index >= 0) {
        pressIndex_ = index;
        pressPos_ = pos;
        grabDx_ = pos.x() - tabRect(index).left();
    }
    QTabBar::mousePressEvent(event);
}

void ProjectTabBar::dragTo(int x) {
    const int w = tabRect(dragIndex_).width();
    const int minX = tabRect(0).left();
    const int maxX = tabRect(count() - 1).right() + 1 - w;
    dragX_ = std::clamp(x, minX, std::max(minX, maxX));
    // Swap with a neighbour once the dragged tab's centre passes the neighbour's centre.
    while (dragIndex_ + 1 < count() && dragX_ + w / 2 > tabRect(dragIndex_ + 1).center().x()) {
        moveTab(dragIndex_, dragIndex_ + 1);
        ++dragIndex_;
    }
    while (dragIndex_ > 0 && dragX_ + w / 2 < tabRect(dragIndex_ - 1).center().x()) {
        moveTab(dragIndex_, dragIndex_ - 1);
        --dragIndex_;
    }
    update();
}

void ProjectTabBar::mouseMoveEvent(QMouseEvent* event) {
    const QPoint pos = event->position().toPoint();
    if ((event->buttons() & Qt::LeftButton) && pressIndex_ >= 0 && count() > 1) {
        if (dragIndex_ < 0 && (pos - pressPos_).manhattanLength() >= QApplication::startDragDistance()) {
            dragIndex_ = pressIndex_;
            hoverIndex_ = -1;
        }
        if (dragIndex_ >= 0) {
            dragTo(pos.x() - grabDx_);
            event->accept();
            return;
        }
    }
    const int index = tabAt(pos);
    setHover(index, index >= 0 && closeRectFor(tabRect(index)).contains(pos));
    QTabBar::mouseMoveEvent(event);
}

void ProjectTabBar::mouseReleaseEvent(QMouseEvent* event) {
    const QPoint pos = event->position().toPoint();
    const int index = tabAt(pos);
    if (event->button() == Qt::MiddleButton) {
        if (index >= 0) emit tabCloseRequested(index);
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton) {
        const int pressedClose = std::exchange(pressClose_, -1);
        const bool dragged = dragIndex_ >= 0;
        dragIndex_ = -1;
        pressIndex_ = -1;
        if (pressedClose >= 0) {
            if (index == pressedClose && closeRect(index).contains(pos)) emit tabCloseRequested(index);
            event->accept();
            return;
        }
        if (dragged) {
            setHover(index, false);
            update();
            event->accept();
            return;
        }
    }
    QTabBar::mouseReleaseEvent(event);
}

void ProjectTabBar::leaveEvent(QEvent* event) {
    setHover(-1, false);
    QTabBar::leaveEvent(event);
}

void ProjectTabBar::tabInserted(int index) {
    modified_.insert(std::clamp(index, 0, static_cast<int>(modified_.size())), false);
    QTabBar::tabInserted(index);
}

void ProjectTabBar::tabRemoved(int index) {
    if (index >= 0 && index < modified_.size()) modified_.removeAt(index);
    hoverIndex_ = -1;
    hoverClose_ = false;
    QTabBar::tabRemoved(index);
}

// -------------------------------------------------------------------- ProjectTabStrip

ProjectTabStrip::ProjectTabStrip(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("projectTabStrip"));
    setFixedHeight(kStripHeight);
    bar_ = new ProjectTabBar(this);
    plus_ = new ChromeIconButton(QStringLiteral("tab-new"), this);
    plus_->setObjectName(QStringLiteral("newProjectTabButton"));
    plus_->setToolTip(tr("New project in a new tab (Ctrl+N)"));
    plus_->setFixedSize(26, 26);
    connect(plus_, &QAbstractButton::clicked, this, &ProjectTabStrip::newTabRequested);
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(6, 0, 6, 0);
    row->setSpacing(4);
    row->addWidget(bar_, 0, Qt::AlignBottom);
    // Centred on the tabs (below the chrome margin above them).
    auto* plusBox = new QVBoxLayout;
    plusBox->setContentsMargins(0, kTabTop, 0, 0);
    plusBox->addWidget(plus_, 0, Qt::AlignVCenter);
    row->addLayout(plusBox);
    row->addStretch(1);
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, qOverload<>(&QWidget::update));
}

bool ProjectTabStrip::isEmptyArea(QPoint pos) const {
    if (!rect().contains(pos)) return false;
    QWidget* child = childAt(pos);
    if (!child) return true;
    if (child == bar_) return bar_->tabAt(bar_->mapFrom(this, pos)) < 0;
    return false;
}

void ProjectTabStrip::paintEvent(QPaintEvent*) {
    const ChromeColors k = chromeColors();
    QPainter p(this);
    p.fillRect(rect(), k.chrome);
    // The line between the chrome and the content; the active tab covers it.
    p.fillRect(QRect(0, height() - 1, width(), 1), k.line);
}

} // namespace fos::app::gui
