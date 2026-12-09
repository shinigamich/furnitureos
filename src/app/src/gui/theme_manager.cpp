// SPDX-License-Identifier: AGPL-3.0-only
#include "theme_manager.hpp"

#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QMenu>
#include <QSettings>
#include <QStyle>
#include <QStyleFactory>
#include <QVariant>
#include <QWidget>

#include <algorithm>

namespace fos::app::gui {

ThemeManager& ThemeManager::instance() {
    static ThemeManager* manager = new ThemeManager(QCoreApplication::instance());
    return *manager;
}

ThemeManager::ThemeManager(QObject* parent) : QObject(parent) {
    if (QStyle* s = QApplication::style()) nativeStyle_ = s->name();
    nativePalette_ = QApplication::palette();
    nativeFont_ = QApplication::font();
    colors_ = themeColorsFromPalette(nativePalette_);
    qApp->installEventFilter(this);
}

namespace {
/// UI font of the themed (Fusion) modes: Segoe UI Variable / Segoe UI on Windows, Inter or Noto
/// Sans elsewhere, about 13 px (9.75 pt at 96 dpi), falling back to the native font's family.
QFont themedFont(const QFont& native) {
    QFont f = native;
    f.setFamilies({QStringLiteral("Segoe UI Variable Text"), QStringLiteral("Segoe UI"), QStringLiteral("Inter"),
                   QStringLiteral("Noto Sans"), native.family()});
    f.setPointSizeF(9.75);
    return f;
}
} // namespace

bool ThemeManager::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::Polish && fusionShown_ && watched->isWidgetType()) {
        auto* w = static_cast<QWidget*>(watched);
        if ((qobject_cast<QMenu*>(w) || w->inherits("QTipLabel")) && !w->testAttribute(Qt::WA_WState_Created)) {
            w->setAttribute(Qt::WA_TranslucentBackground);
            w->setWindowFlag(Qt::FramelessWindowHint);
            w->setWindowFlag(Qt::NoDropShadowWindowHint);
        }
    }
    return QObject::eventFilter(watched, event);
}

QString ThemeManager::writeIndicators(const ThemeColors& colors) {
    if (!indicatorRoot_.isValid()) return {};
    const auto svgs = themeIndicatorSvgs(colors);
    // One directory per colour set: the style sheet caches images by path.
    QCryptographicHash hash(QCryptographicHash::Sha1);
    for (const auto& [name, data] : svgs) hash.addData(data);
    const QString dir = indicatorRoot_.filePath(QString::fromLatin1(hash.result().toHex().left(12)));
    if (!QDir(dir).exists()) {
        if (!QDir().mkpath(dir)) return {};
        for (const auto& [name, data] : svgs) {
            QFile f(QDir(dir).filePath(name));
            if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size()) return {};
        }
    }
    return QDir::fromNativeSeparators(dir);
}

std::vector<Theme> ThemeManager::customThemes() const { return loadCustomThemes(QSettings()); }

void ThemeManager::setCustomThemes(const std::vector<Theme>& themes) {
    QSettings settings;
    saveCustomThemes(settings, themes);
}

ThemeColors ThemeManager::colorsFor(ThemeMode mode, const QString& customName) const {
    switch (mode) {
    case ThemeMode::System: break;
    case ThemeMode::Light: return lightTheme().colors;
    case ThemeMode::Dark: return darkTheme().colors;
    case ThemeMode::Custom:
        for (const Theme& t : customThemes())
            if (t.name == customName) return t.colors;
        break;
    }
    return themeColorsFromPalette(nativePalette_);
}

void ThemeManager::apply(ThemeMode mode, const QString& customName) {
    mode_ = mode;
    customName_ = mode == ThemeMode::Custom ? customName : QString();
    restore();
}

void ThemeManager::previewMode(ThemeMode mode, const QString& customName) {
    bool fusion = mode != ThemeMode::System;
    if (mode == ThemeMode::Custom) {
        const auto themes = customThemes();
        fusion = std::any_of(themes.begin(), themes.end(), [&](const Theme& t) { return t.name == customName; });
    }
    show(colorsFor(mode, customName), fusion);
}

void ThemeManager::preview(const ThemeColors& colors) { show(colors, true); }

void ThemeManager::restore() { previewMode(mode_, customName_); }

void ThemeManager::show(const ThemeColors& colors, bool fusion) {
    if (fusion) {
        if (!fusionShown_) {
            QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
            fusionShown_ = true;
        }
        QApplication::setPalette(themePalette(colors));
        QApplication::setFont(themedFont(nativeFont_));
    } else {
        if (fusionShown_) {
            if (QStyle* native = QStyleFactory::create(nativeStyle_)) QApplication::setStyle(native);
            fusionShown_ = false;
        }
        QApplication::setPalette(nativePalette_);
        QApplication::setFont(nativeFont_);
    }
    // The style sheet re-polishes every widget (dynamic fosRole properties included).
    if (auto* app = qobject_cast<QApplication*>(QCoreApplication::instance()))
        app->setStyleSheet(themeStyleSheet(colors, fusion, fusion ? writeIndicators(colors) : QString()));
    colors_ = colors;
    emit changed();
}

void setTextRole(QWidget* widget, TextRole role) {
    if (!widget) return;
    const char* value = "";
    switch (role) {
    case TextRole::Normal: break;
    case TextRole::Error: value = "error"; break;
    case TextRole::Warning: value = "warning"; break;
    case TextRole::Muted: value = "muted"; break;
    }
    if (widget->property("fosRole").toString() == QLatin1String(value)) return;
    widget->setProperty("fosRole", QString::fromLatin1(value));
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}

} // namespace fos::app::gui
