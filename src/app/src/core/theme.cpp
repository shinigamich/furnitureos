// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/theme.hpp"

#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
#include <QStringList>

#include <algorithm>
#include <cmath>

namespace fos::app {
namespace {

QColor hex(const char* text) { return QColor(QString::fromLatin1(text)); }

struct ColorMember {
    const char* key;
    QColor ThemeColors::*member;
};
constexpr ColorMember kMembers[] = {
    {"window", &ThemeColors::window},   {"base", &ThemeColors::base},
    {"text", &ThemeColors::text},       {"highlight", &ThemeColors::highlight},
    {"button", &ThemeColors::button},   {"viewTop", &ThemeColors::viewTop},
    {"viewBottom", &ThemeColors::viewBottom}, {"paper", &ThemeColors::paper},
};

core::Error invalid(core::ErrorCode code, const QString& message) { return core::makeError(code, message.toStdString()); }

double channel(double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); }

} // namespace

QString themeModeKey(ThemeMode mode) {
    switch (mode) {
    case ThemeMode::System: break;
    case ThemeMode::Light: return QStringLiteral("light");
    case ThemeMode::Dark: return QStringLiteral("dark");
    case ThemeMode::Custom: return QStringLiteral("custom");
    }
    return QStringLiteral("system");
}

ThemeMode themeModeFromKey(const QString& key) {
    for (ThemeMode m : {ThemeMode::Light, ThemeMode::Dark, ThemeMode::Custom})
        if (key == themeModeKey(m)) return m;
    return ThemeMode::System;
}

Theme lightTheme() {
    return {QStringLiteral("Light"),
            {hex("#efefef"), hex("#ffffff"), hex("#1e1e1e"), hex("#2a6fd6"), hex("#e4e4e4"), hex("#d7dde6"),
             hex("#f7f8fa"), hex("#ffffff")}};
}

Theme darkTheme() {
    return {QStringLiteral("Dark"),
            {hex("#2b2d30"), hex("#1f2023"), hex("#e6e6e6"), hex("#4a8fea"), hex("#3a3d41"), hex("#3c4048"),
             hex("#1b1c1f"), hex("#e9e9e6")}};
}

ThemeColors themeColorsFromPalette(const QPalette& palette) {
    ThemeColors c;
    c.window = palette.color(QPalette::Active, QPalette::Window);
    c.base = palette.color(QPalette::Active, QPalette::Base);
    c.text = palette.color(QPalette::Active, QPalette::WindowText);
    c.highlight = palette.color(QPalette::Active, QPalette::Highlight);
    c.button = palette.color(QPalette::Active, QPalette::Button);
    const ThemeColors fill = isDarkTheme(c) ? darkTheme().colors : lightTheme().colors;
    c.viewTop = fill.viewTop;
    c.viewBottom = fill.viewBottom;
    c.paper = fill.paper;
    return c;
}

double relativeLuminance(const QColor& color) {
    const QColor c = color.toRgb();
    return 0.2126 * channel(c.redF()) + 0.7152 * channel(c.greenF()) + 0.0722 * channel(c.blueF());
}

double contrastRatio(const QColor& a, const QColor& b) {
    const double la = relativeLuminance(a), lb = relativeLuminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

bool isDarkTheme(const ThemeColors& colors) { return relativeLuminance(colors.window) < 0.4; }

QColor contrastingText(const QColor& background) {
    return contrastRatio(background, Qt::black) >= contrastRatio(background, Qt::white) ? QColor(Qt::black)
                                                                                         : QColor(Qt::white);
}

QColor mixColors(const QColor& a, const QColor& b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    const QColor x = a.toRgb(), y = b.toRgb();
    const auto lerp = [t](int u, int v) { return static_cast<int>(std::lround(u + (v - u) * t)); };
    return QColor(lerp(x.red(), y.red()), lerp(x.green(), y.green()), lerp(x.blue(), y.blue()));
}

QColor errorTextColor(const ThemeColors& colors) { return isDarkTheme(colors) ? hex("#ff7b72") : hex("#b00020"); }

QColor warningTextColor(const ThemeColors& colors) { return isDarkTheme(colors) ? hex("#e3b341") : hex("#9a6700"); }

QColor mutedTextColor(const ThemeColors& colors) { return mixColors(colors.text, colors.window, 0.45); }

QPalette themePalette(const ThemeColors& c) {
    const bool dark = isDarkTheme(c);
    QPalette p;
    const QColor light = c.button.lighter(dark ? 135 : 150);
    const QColor midlight = mixColors(c.button, light, 0.5);
    const QColor darkShade = c.button.darker(dark ? 160 : 200);
    const QColor mid = mixColors(c.button, darkShade, 0.5);
    const QColor highlightedText = contrastingText(c.highlight);
    const QColor link = dark ? c.highlight.lighter(125) : c.highlight;
    for (QPalette::ColorGroup g : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
        p.setColor(g, QPalette::Window, c.window);
        p.setColor(g, QPalette::WindowText, c.text);
        p.setColor(g, QPalette::Base, c.base);
        p.setColor(g, QPalette::AlternateBase, mixColors(c.base, c.window, 0.5));
        p.setColor(g, QPalette::ToolTipBase, c.base);
        p.setColor(g, QPalette::ToolTipText, c.text);
        p.setColor(g, QPalette::PlaceholderText, mutedTextColor(c));
        p.setColor(g, QPalette::Text, c.text);
        p.setColor(g, QPalette::Button, c.button);
        p.setColor(g, QPalette::ButtonText, c.text);
        p.setColor(g, QPalette::BrightText, dark ? QColor(Qt::white) : QColor(Qt::red));
        p.setColor(g, QPalette::Light, light);
        p.setColor(g, QPalette::Midlight, midlight);
        p.setColor(g, QPalette::Mid, mid);
        p.setColor(g, QPalette::Dark, darkShade);
        p.setColor(g, QPalette::Shadow, dark ? QColor(Qt::black) : c.button.darker(300));
        p.setColor(g, QPalette::Highlight, c.highlight);
        p.setColor(g, QPalette::HighlightedText, highlightedText);
        p.setColor(g, QPalette::Link, link);
        p.setColor(g, QPalette::LinkVisited, link.darker(dark ? 90 : 130));
    }
    const QColor disabledText = mixColors(c.text, c.window, 0.55);
    for (QPalette::ColorRole r : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, r, disabledText);
    p.setColor(QPalette::Disabled, QPalette::Highlight, mixColors(c.highlight, c.window, 0.5));
    p.setColor(QPalette::Inactive, QPalette::Highlight, mixColors(c.highlight, c.window, 0.25));
    return p;
}

QString themeStyleSheet(const ThemeColors& c, bool fusion) {
    QString css = QStringLiteral("[fosRole=\"error\"] { color: %1; }\n"
                                 "[fosRole=\"warning\"] { color: %2; }\n"
                                 "[fosRole=\"muted\"] { color: %3; }\n")
                      .arg(errorTextColor(c).name(), warningTextColor(c).name(), mutedTextColor(c).name());
    if (fusion)
        css += QStringLiteral("QToolTip { color: %1; background-color: %2; border: 1px solid %3; }\n")
                   .arg(c.text.name(), c.base.name(), mixColors(c.text, c.base, 0.6).name());
    return css;
}

core::Result<QColor> parseThemeColor(const QString& text, const QString& role) {
    static const QRegularExpression re(QStringLiteral("^#[0-9A-Fa-f]{6}$"));
    if (!re.match(text).hasMatch())
        return invalid(core::ErrorCode::InvalidArgument,
                       QStringLiteral("Colour \"%1\" is \"%2\"; expected #RRGGBB with six hexadecimal digits "
                                      "(for example #1E1E1E).")
                           .arg(role, text));
    return QColor(text);
}

core::Result<QString> checkThemeName(const QString& name) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) return invalid(core::ErrorCode::InvalidArgument, QStringLiteral("The theme name is empty."));
    if (trimmed.size() > kMaxThemeNameLength)
        return invalid(core::ErrorCode::InvalidArgument,
                       QStringLiteral("The theme name \"%1\" has %2 characters; at most %3 are allowed.")
                           .arg(trimmed)
                           .arg(trimmed.size())
                           .arg(kMaxThemeNameLength));
    return trimmed;
}

QByteArray themeToJson(const Theme& theme) {
    QJsonObject colors;
    for (const auto& m : kMembers) colors.insert(QLatin1String(m.key), (theme.colors.*m.member).name().toUpper());
    QJsonObject root;
    root.insert(QStringLiteral("format"), QLatin1String(kThemeFormat));
    root.insert(QStringLiteral("version"), kThemeFormatVersion);
    root.insert(QStringLiteral("name"), theme.name);
    root.insert(QStringLiteral("colors"), colors);
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

core::Result<Theme> themeFromJson(const QByteArray& json) {
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError)
        return invalid(core::ErrorCode::ParseError, QStringLiteral("The theme file is not valid JSON (%1 at byte %2).")
                                                        .arg(error.errorString())
                                                        .arg(error.offset));
    if (!doc.isObject())
        return invalid(core::ErrorCode::ParseError, QStringLiteral("The theme file must contain a JSON object."));
    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("format")).toString() != QLatin1String(kThemeFormat))
        return invalid(core::ErrorCode::ParseError,
                       QStringLiteral("The file is not a FurnitureOS theme: member \"format\" must be \"%1\".")
                           .arg(QLatin1String(kThemeFormat)));
    const int version = root.value(QStringLiteral("version")).toInt(0);
    if (version < 1 || version > kThemeFormatVersion)
        return invalid(core::ErrorCode::UnsupportedVersion,
                       QStringLiteral("Theme format version %1 is not supported; this FurnitureOS reads version 1 to %2.")
                           .arg(root.value(QStringLiteral("version")).toVariant().toString())
                           .arg(kThemeFormatVersion));
    auto name = checkThemeName(root.value(QStringLiteral("name")).toString());
    if (!name) return name.error();
    Theme theme;
    theme.name = name.value();
    const QJsonValue colorsValue = root.value(QStringLiteral("colors"));
    if (!colorsValue.isObject())
        return invalid(core::ErrorCode::InvalidArgument,
                       QStringLiteral("Theme \"%1\" has no \"colors\" object.").arg(theme.name));
    const QJsonObject colors = colorsValue.toObject();
    for (const auto& m : kMembers) {
        const QString key = QLatin1String(m.key);
        if (!colors.contains(key))
            return invalid(core::ErrorCode::InvalidArgument,
                           QStringLiteral("Theme \"%1\" is missing the colour \"%2\".").arg(theme.name, key));
        auto c = parseThemeColor(colors.value(key).toString(), key);
        if (!c) return c.error();
        theme.colors.*m.member = c.value();
    }
    return theme;
}

QString uniqueThemeName(const QString& base, const std::vector<Theme>& existing) {
    const auto taken = [&](const QString& n) {
        return std::any_of(existing.begin(), existing.end(),
                           [&](const Theme& t) { return t.name.compare(n, Qt::CaseInsensitive) == 0; });
    };
    if (!taken(base)) return base;
    for (int i = 2;; ++i) {
        const QString candidate = QStringLiteral("%1 (%2)").arg(base).arg(i);
        if (!taken(candidate)) return candidate;
    }
}

std::vector<Theme> loadCustomThemes(const QSettings& settings) {
    std::vector<Theme> out;
    for (const QString& doc : settings.value(QLatin1String(kCustomThemesKey)).toStringList()) {
        auto t = themeFromJson(doc.toUtf8());
        if (!t) continue;
        if (uniqueThemeName(t.value().name, out) != t.value().name) continue; // duplicate name
        out.push_back(std::move(t).value());
    }
    std::stable_sort(out.begin(), out.end(), [](const Theme& a, const Theme& b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return out;
}

void saveCustomThemes(QSettings& settings, const std::vector<Theme>& themes) {
    QStringList docs;
    for (const Theme& t : themes) docs << QString::fromUtf8(themeToJson(t));
    settings.setValue(QLatin1String(kCustomThemesKey), docs);
}

} // namespace fos::app
