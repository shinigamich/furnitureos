// SPDX-License-Identifier: AGPL-3.0-only
#include "theme_manager.hpp"

#include <QApplication>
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
    colors_ = themeColorsFromPalette(nativePalette_);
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
    } else {
        if (fusionShown_) {
            if (QStyle* native = QStyleFactory::create(nativeStyle_)) QApplication::setStyle(native);
            fusionShown_ = false;
        }
        QApplication::setPalette(nativePalette_);
    }
    // The style sheet re-polishes every widget (dynamic fosRole properties included).
    if (auto* app = qobject_cast<QApplication*>(QCoreApplication::instance()))
        app->setStyleSheet(themeStyleSheet(colors, fusion));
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
