// SPDX-License-Identifier: AGPL-3.0-only
#include "icons.hpp"

#include "theme_manager.hpp"

#include <QAction>
#include <QChildEvent>
#include <QEvent>
#include <QFile>
#include <QGuiApplication>
#include <QHash>
#include <QHelpEvent>
#include <QIconEngine>
#include <QImage>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QPixmapCache>
#include <QSet>
#include <QSvgRenderer>
#include <QToolBar>
#include <QToolButton>
#include <QToolTip>

#include <algorithm>

#include <cmath>
#include <utility>

// Q_INIT_RESOURCE must be used outside a namespace (static library: the resource
// registration would otherwise be dropped by the linker).
static void initIconResources() { Q_INIT_RESOURCE(icons); }

namespace fos::app::gui {
namespace {

QString pathOf(const QString& name) { return QStringLiteral(":/icons/%1.svg").arg(name); }

void ensureResources() {
    static const bool done = [] {
        initIconResources();
        // Theme change: drop the rendered pixmaps (their colours are part of the key anyway,
        // this only frees memory) and repaint every widget showing an icon.
        QObject::connect(&ThemeManager::instance(), &ThemeManager::changed, [] { QPixmapCache::clear(); });
        return true;
    }();
    (void)done;
}

/// SVG text of an icon (cached; empty when missing).
const QByteArray& svgText(const QString& name) {
    static QHash<QString, QByteArray> cache;
    auto it = cache.find(name);
    if (it == cache.end()) {
        QFile f(pathOf(name));
        it = cache.insert(name, f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray());
        if (it->isEmpty()) qWarning("FurnitureOS: icon '%s' is missing", qPrintable(name));
    }
    return *it;
}

QColor tintFor(QIcon::Mode mode, QIcon::State state) {
    const QPalette pal = QGuiApplication::palette();
    switch (mode) {
    case QIcon::Disabled: return pal.color(QPalette::Disabled, QPalette::ButtonText);
    case QIcon::Selected: return pal.color(QPalette::HighlightedText);
    case QIcon::Normal:
    case QIcon::Active: break;
    }
    if (state == QIcon::On) {
        // The accent, unless it is too close to the button colour to be seen.
        const QColor accent = pal.color(QPalette::Highlight);
        const QColor button = pal.color(QPalette::Button);
        if (std::abs(accent.lightness() - button.lightness()) >= 60) return accent;
    }
    return pal.color(QPalette::ButtonText);
}

class TintedSvgEngine final : public QIconEngine {
public:
    explicit TintedSvgEngine(QString name) : name_(std::move(name)) {}

    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State state) override {
        const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
        painter->drawPixmap(rect, scaledPixmap(rect.size(), mode, state, dpr));
    }
    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override {
        return scaledPixmap(size, mode, state, 1.0);
    }
    QPixmap scaledPixmap(const QSize& size, QIcon::Mode mode, QIcon::State state, qreal scale) override {
        const QColor color = tintFor(mode, state);
        const QSize px(std::max(1, static_cast<int>(std::lround(size.width() * scale))),
                       std::max(1, static_cast<int>(std::lround(size.height() * scale))));
        const QString key = QStringLiteral("fosicon:%1:%2x%3:%4")
                                .arg(name_)
                                .arg(px.width())
                                .arg(px.height())
                                .arg(color.name(QColor::HexArgb));
        QPixmap pm;
        if (!QPixmapCache::find(key, &pm)) {
            QByteArray svg = svgText(name_);
            svg.replace("currentColor", color.name(QColor::HexRgb).toLatin1());
            QImage img(px, QImage::Format_ARGB32_Premultiplied);
            img.fill(Qt::transparent);
            QSvgRenderer renderer(svg);
            if (renderer.isValid()) {
                QPainter p(&img);
                p.setRenderHint(QPainter::Antialiasing);
                if (color.alpha() < 255) p.setOpacity(color.alphaF());
                renderer.render(&p, QRectF(QPointF(0, 0), QSizeF(px)));
            }
            pm = QPixmap::fromImage(img);
            QPixmapCache::insert(key, pm);
        }
        pm.setDevicePixelRatio(scale);
        return pm;
    }
    QSize actualSize(const QSize& size, QIcon::Mode, QIcon::State) override { return size; }
    QIconEngine* clone() const override { return new TintedSvgEngine(name_); }
    QString key() const override { return QStringLiteral("fos-tinted-svg"); }
    QString iconName() override { return name_; }
    bool isNull() override { return svgText(name_).isEmpty(); }

private:
    QString name_;
};

/// Shows the composed tooltip for tool buttons of one toolbar.
class ShortcutToolTips final : public QObject {
public:
    explicit ShortcutToolTips(QToolBar* bar) : QObject(bar) {
        bar->installEventFilter(this);
        for (QToolButton* b : bar->findChildren<QToolButton*>()) watch(b);
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::ChildAdded) {
            if (auto* b = qobject_cast<QToolButton*>(static_cast<QChildEvent*>(event)->child())) watch(b);
        } else if (event->type() == QEvent::ToolTip) {
            auto* b = qobject_cast<QToolButton*>(watched);
            if (b && b->defaultAction()) {
                const QString text = toolTipWithShortcut(b->defaultAction());
                if (!text.isEmpty()) {
                    QToolTip::showText(static_cast<QHelpEvent*>(event)->globalPos(), text, b);
                    return true;
                }
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    void watch(QToolButton* b) {
        if (watched_.contains(b)) return;
        watched_.insert(b);
        b->installEventFilter(this);
        connect(b, &QObject::destroyed, this, [this, b] { watched_.remove(b); });
    }
    QSet<QObject*> watched_;
};

} // namespace

QIcon fosIcon(const QString& name) {
    ensureResources();
    if (svgText(name).isEmpty()) return {};
    return QIcon(new TintedSvgEngine(name));
}

bool hasFosIcon(const QString& name) {
    ensureResources();
    return QFile::exists(pathOf(name));
}

void setActionIcon(QAction* action, const QString& name) {
    if (!action) return;
    action->setIcon(fosIcon(name));
    action->setIconVisibleInMenu(true);
}

QString toolTipWithShortcut(const QAction* action) {
    if (!action) return {};
    QString tip = action->toolTip(); // the action's text without '&' when no tooltip was set
    if (tip.endsWith(QChar(0x2026))) tip.chop(1);
    const auto keys = action->shortcuts();
    QStringList parts;
    for (const QKeySequence& k : keys)
        if (!k.isEmpty()) parts << k.toString(QKeySequence::NativeText);
    if (!parts.isEmpty()) tip += QStringLiteral(" (%1)").arg(parts.join(QStringLiteral(", ")));
    return tip;
}

void showShortcutsInToolTips(QToolBar* bar) {
    if (!bar || bar->property("fosShortcutToolTips").toBool()) return;
    bar->setProperty("fosShortcutToolTips", true);
    new ShortcutToolTips(bar);
}

} // namespace fos::app::gui
