// SPDX-License-Identifier: AGPL-3.0-only
// Colour themes (theme.hpp): built-in themes, JSON round trip, colour validation, storage.
#include "fos/app/theme.hpp"
#include "test_support.hpp"

#include <QSettings>

namespace fos::app::test {
namespace {

Theme sample() {
    Theme t{QStringLiteral("Workshop night"), darkTheme().colors};
    t.colors.highlight = QColor(QStringLiteral("#ff8800"));
    t.colors.paper = QColor(QStringLiteral("#fafaf0"));
    return t;
}

QByteArray withColor(const char* key, const char* value) {
    // Replaces whatever value the key has in the indented JSON ("key": "#RRGGBB") by `value`.
    const QByteArray json = themeToJson(sample());
    const QByteArray prefix = QByteArray("\"") + key + "\": \"";
    const qsizetype valueStart = json.indexOf(prefix) + prefix.size();
    const qsizetype valueEnd = json.indexOf('"', valueStart);
    return json.left(valueStart) + value + json.mid(valueEnd);
}

TEST(Theme, ModeKeysRoundTripAndUnknownIsSystem) {
    for (ThemeMode m : {ThemeMode::System, ThemeMode::Light, ThemeMode::Dark, ThemeMode::Custom})
        EXPECT_EQ(themeModeFromKey(themeModeKey(m)), m);
    EXPECT_EQ(themeModeKey(ThemeMode::Dark), QStringLiteral("dark"));
    EXPECT_EQ(themeModeFromKey(QStringLiteral("solarized")), ThemeMode::System);
    EXPECT_EQ(themeModeFromKey(QString()), ThemeMode::System);
}

TEST(Theme, DefaultThemesAreReadable) {
    const ThemeColors light = lightTheme().colors, dark = darkTheme().colors;
    EXPECT_FALSE(isDarkTheme(light));
    EXPECT_TRUE(isDarkTheme(dark));
    EXPECT_EQ(light.base, QColor(Qt::white));
    // WCAG AA (4.5:1) for text on window and base, and for the status colours on the window.
    for (const ThemeColors& c : {light, dark}) {
        EXPECT_GE(contrastRatio(c.text, c.window), 4.5);
        EXPECT_GE(contrastRatio(c.text, c.base), 4.5);
        EXPECT_GE(contrastRatio(errorTextColor(c), c.window), 4.5);
        EXPECT_GE(contrastRatio(warningTextColor(c), c.window), 4.5);
        // Drawings keep dark lines: the paper stays light in both themes.
        EXPECT_GT(relativeLuminance(c.paper), 0.7);
    }
    // The dark theme uses light status colours, the light theme dark ones.
    EXPECT_LT(relativeLuminance(errorTextColor(light)), relativeLuminance(errorTextColor(dark)));
}

TEST(Theme, LuminanceAndContrastMatchWcag) {
    EXPECT_DOUBLE_EQ(relativeLuminance(Qt::black), 0.0);
    EXPECT_NEAR(relativeLuminance(Qt::white), 1.0, 1e-9);
    // (1 + 0.05) / (0 + 0.05) = 21.
    EXPECT_NEAR(contrastRatio(Qt::black, Qt::white), 21.0, 1e-9);
    // #777777: c = 119/255 = 0.46667 -> ((c + 0.055) / 1.055)^2.4 = 0.18447; ratio to white 1.05 / 0.23447 = 4.478.
    EXPECT_NEAR(contrastRatio(QColor(0x77, 0x77, 0x77), Qt::white), 4.478, 0.01);
    EXPECT_EQ(contrastingText(QColor(QStringLiteral("#2a6fd6"))), QColor(Qt::white));
    EXPECT_EQ(contrastingText(QColor(QStringLiteral("#ffd54f"))), QColor(Qt::black));
    // Midpoint of black and #C8C8C8 (200): 100.
    EXPECT_EQ(mixColors(Qt::black, QColor(200, 200, 200), 0.5), QColor(100, 100, 100));
    EXPECT_EQ(mixColors(Qt::black, Qt::white, 3.0), QColor(Qt::white)); // clamped
}

TEST(Theme, JsonRoundTrip) {
    const Theme t = sample();
    const QByteArray json = themeToJson(t);
    EXPECT_TRUE(json.contains("\"format\": \"furnitureos-theme\""));
    EXPECT_TRUE(json.contains("\"highlight\": \"#FF8800\""));
    auto back = themeFromJson(json);
    ASSERT_TRUE(back) << back.error().message;
    EXPECT_EQ(back.value(), t);
}

TEST(Theme, ColourValidation) {
    EXPECT_EQ(parseThemeColor(QStringLiteral("#1e1E1e"), QStringLiteral("text")).value(), QColor(30, 30, 30));
    for (const char* bad : {"1E1E1E", "#1E1E1", "#1E1E1E1E", "#GGGGGG", "red", "", " #1E1E1E"}) {
        auto r = parseThemeColor(QString::fromLatin1(bad), QStringLiteral("base"));
        ASSERT_FALSE(r) << bad;
        EXPECT_EQ(r.error().code, core::ErrorCode::InvalidArgument);
        EXPECT_NE(r.error().message.find("\"base\""), std::string::npos);
        EXPECT_NE(r.error().message.find("#RRGGBB"), std::string::npos);
    }
    auto r = themeFromJson(withColor("paper", "#12345"));
    ASSERT_FALSE(r);
    EXPECT_NE(r.error().message.find("Colour \"paper\" is \"#12345\""), std::string::npos) << r.error().message;
}

TEST(Theme, JsonErrorsNameTheProblem) {
    EXPECT_EQ(themeFromJson("{ not json").error().code, core::ErrorCode::ParseError);
    EXPECT_EQ(themeFromJson("[1, 2]").error().code, core::ErrorCode::ParseError);
    EXPECT_EQ(themeFromJson(R"({"format":"other","version":1})").error().code, core::ErrorCode::ParseError);
    auto future = themeFromJson(R"({"format":"furnitureos-theme","version":2,"name":"X","colors":{}})");
    ASSERT_FALSE(future);
    EXPECT_EQ(future.error().code, core::ErrorCode::UnsupportedVersion);
    auto noName = themeFromJson(R"({"format":"furnitureos-theme","version":1,"name":"  ","colors":{}})");
    ASSERT_FALSE(noName);
    EXPECT_EQ(noName.error().message, "The theme name is empty.");
    auto missing = themeFromJson(R"({"format":"furnitureos-theme","version":1,"name":"X","colors":{"window":"#000000"}})");
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().message, "Theme \"X\" is missing the colour \"base\".");
    const QString longName(kMaxThemeNameLength + 1, QLatin1Char('a'));
    EXPECT_FALSE(checkThemeName(longName));
    EXPECT_EQ(checkThemeName(QStringLiteral("  Mine ")).value(), QStringLiteral("Mine"));
}

TEST(Theme, UniqueNamesAndStorage) {
    std::vector<Theme> themes{sample(), {QStringLiteral("Alpha"), lightTheme().colors}};
    EXPECT_EQ(uniqueThemeName(QStringLiteral("Beta"), themes), QStringLiteral("Beta"));
    EXPECT_EQ(uniqueThemeName(QStringLiteral("alpha"), themes), QStringLiteral("alpha (2)"));
    themes.push_back({QStringLiteral("Alpha (2)"), lightTheme().colors});
    EXPECT_EQ(uniqueThemeName(QStringLiteral("Alpha"), themes), QStringLiteral("Alpha (3)"));

    TempDir dir;
    QSettings settings(QString::fromStdString((dir.path / "settings.ini").string()), QSettings::IniFormat);
    saveCustomThemes(settings, themes);
    // A broken entry and a duplicate name are skipped; the rest is sorted by name.
    QStringList docs = settings.value(QLatin1String(kCustomThemesKey)).toStringList();
    docs << QStringLiteral("garbage") << QString::fromUtf8(themeToJson({QStringLiteral("ALPHA"), darkTheme().colors}));
    settings.setValue(QLatin1String(kCustomThemesKey), docs);
    const std::vector<Theme> loaded = loadCustomThemes(settings);
    ASSERT_EQ(loaded.size(), 3u);
    EXPECT_EQ(loaded[0].name, QStringLiteral("Alpha"));
    EXPECT_EQ(loaded[0].colors, lightTheme().colors);
    EXPECT_EQ(loaded[1].name, QStringLiteral("Alpha (2)"));
    EXPECT_EQ(loaded[2], sample());
}

TEST(Theme, PaletteAndStyleSheet) {
    const ThemeColors c = darkTheme().colors;
    const QPalette p = themePalette(c);
    EXPECT_EQ(p.color(QPalette::Active, QPalette::Window), c.window);
    EXPECT_EQ(p.color(QPalette::Active, QPalette::Base), c.base);
    EXPECT_EQ(p.color(QPalette::Active, QPalette::Text), c.text);
    EXPECT_EQ(p.color(QPalette::Active, QPalette::Highlight), c.highlight);
    EXPECT_EQ(p.color(QPalette::Active, QPalette::HighlightedText), QColor(Qt::white));
    // Disabled text: 55 % of the way from text to window, less contrast than enabled text.
    EXPECT_LT(contrastRatio(p.color(QPalette::Disabled, QPalette::Text), c.window), contrastRatio(c.text, c.window));
    // System colours read back from the palette; the 3D view / paper colours follow dark or light.
    const ThemeColors sys = themeColorsFromPalette(p);
    EXPECT_EQ(sys.window, c.window);
    EXPECT_EQ(sys.viewTop, darkTheme().colors.viewTop);
    EXPECT_EQ(themeColorsFromPalette(themePalette(lightTheme().colors)).paper, lightTheme().colors.paper);

    const QString css = themeStyleSheet(c, true);
    EXPECT_TRUE(css.contains(QStringLiteral("[fosRole=\"error\"] { color: #ff7b72; }")));
    EXPECT_TRUE(css.contains(QStringLiteral("QToolTip")));
    EXPECT_FALSE(themeStyleSheet(c, false).contains(QStringLiteral("QToolTip")));
}

TEST(Theme, TokensForBuiltInAndCustomThemes) {
    // Built-in themes: the hand-tuned values.
    const ThemeTokens dark = themeTokens(darkTheme().colors);
    EXPECT_EQ(dark.surface1, darkTheme().colors.window);
    EXPECT_EQ(dark.accent, QColor(QStringLiteral("#3574f0")));
    EXPECT_EQ(dark.radius, 5);
    EXPECT_EQ(dark.spacing, 8);
    const ThemeTokens light = themeTokens(lightTheme().colors);
    EXPECT_EQ(light.field, QColor(Qt::white));
    // Every theme, built-in or custom (a green-on-brown one here): surfaces ordered by
    // lightness in the theme's direction, muted text still AA-readable on the panel, the
    // status colours equal to the error / warning text colours.
    ThemeColors custom = darkTheme().colors;
    custom.window = QColor(QStringLiteral("#3b2f2a"));
    custom.text = QColor(QStringLiteral("#d8e8c8"));
    custom.highlight = QColor(QStringLiteral("#2e7d32"));
    ThemeColors customLight = lightTheme().colors;
    customLight.window = QColor(QStringLiteral("#e8e2d6"));
    for (const ThemeColors& c : {darkTheme().colors, lightTheme().colors, custom, customLight}) {
        const ThemeTokens t = themeTokens(c);
        EXPECT_EQ(t.surface1, c.window);
        EXPECT_GE(contrastRatio(t.textMuted, t.surface1), 4.5);
        EXPECT_GT(contrastRatio(t.text, t.surface1), contrastRatio(t.textMuted, t.surface1));
        EXPECT_GE(contrastRatio(t.onAccent, t.accent), 3.0);
        EXPECT_EQ(t.danger, errorTextColor(c));
        EXPECT_EQ(t.warning, warningTextColor(c));
        EXPECT_EQ(mutedTextColor(c), t.textMuted);
        if (isDarkTheme(c)) EXPECT_LT(relativeLuminance(t.surface0), relativeLuminance(t.surface1));
        else EXPECT_LE(relativeLuminance(t.surface0), relativeLuminance(t.surface1));
        EXPECT_NE(t.surfaceHover, t.surface1);
    }
    // Custom theme: derived, not a copy of a built-in one.
    EXPECT_EQ(themeTokens(custom).accent, custom.highlight);
    EXPECT_NE(themeTokens(custom).surface0, dark.surface0);
}

TEST(Theme, ApplicationStyleSheetCoversTheWidgets) {
    const ThemeColors c = darkTheme().colors;
    const QString css = themeStyleSheet(c, true, QStringLiteral("/tmp/fos-icons"));
    for (const char* selector : {"QDockWidget::title", "QTabBar::tab:selected", "QToolButton:checked", "QMenu::item",
                                 "QLineEdit", "QAbstractSpinBox", "QComboBox::drop-down", "QPushButton:default",
                                 "QCheckBox::indicator", "QRadioButton::indicator", "QHeaderView::section",
                                 "QScrollBar::handle", "QStatusBar", "QToolTip", "QSplitter::handle", "QGroupBox",
                                 "QToolButton[fosSection=\"true\"]", "QMainWindow::separator"})
        EXPECT_TRUE(css.contains(QLatin1String(selector))) << selector;
    // Tokens are substituted: no placeholder is left, the accent underlines the active tab.
    EXPECT_FALSE(css.contains(QStringLiteral("@{")));
    EXPECT_TRUE(css.contains(QStringLiteral("border-bottom: 2px solid #3574f0")));
    EXPECT_TRUE(css.contains(QStringLiteral("url(\"/tmp/fos-icons/chevron-down.svg\")")));
    // Without an indicator directory the image declarations are left out, the rules stay.
    const QString plain = themeStyleSheet(c, true);
    EXPECT_FALSE(plain.contains(QStringLiteral("url(")));
    EXPECT_EQ(plain.count(QLatin1Char('{')), plain.count(QLatin1Char('}')));
    EXPECT_TRUE(plain.contains(QStringLiteral("QCheckBox::indicator:checked")));
    // Native (System) mode: only the status roles.
    EXPECT_FALSE(themeStyleSheet(c, false).contains(QStringLiteral("QDockWidget")));

    // Indicator images: well-formed SVG drawn in the theme's colours.
    const auto svgs = themeIndicatorSvgs(c);
    EXPECT_GE(svgs.size(), 10u);
    for (const auto& [name, data] : svgs) {
        EXPECT_TRUE(name.endsWith(QStringLiteral(".svg")));
        EXPECT_TRUE(data.startsWith("<svg ")) << name.toStdString();
        EXPECT_TRUE(data.endsWith("</svg>")) << name.toStdString();
    }
    EXPECT_TRUE(svgs.front().second.contains(themeTokens(c).textMuted.name().toLatin1()));
}

} // namespace
} // namespace fos::app::test
