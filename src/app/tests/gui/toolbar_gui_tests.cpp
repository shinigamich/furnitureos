// SPDX-License-Identifier: AGPL-3.0-only
// GUI step: the icon set (theme tinting), one context toolbar per workspace with icons and
// shortcut tooltips, and the empty-state card of the 3D view.
#include "empty_state_overlay.hpp"
#include "icons.hpp"
#include "main_window.hpp"
#include "theme_manager.hpp"

#include <QAction>
#include <QApplication>
#include <QDirIterator>
#include <QFileInfo>
#include <QImage>
#include <QSettings>
#include <QTabWidget>
#include <QToolBar>
#include <QToolButton>
#include <QWidgetAction>
#include <QTest>

#include <gtest/gtest.h>

namespace fos::app::gui {
namespace {

void settle(int ms = 100) {
    QApplication::processEvents();
    QTest::qWait(ms);
}

/// The most frequent opaque colour of a rendered icon.
QColor inkOf(const QIcon& icon, QIcon::Mode mode = QIcon::Normal, QIcon::State state = QIcon::Off) {
    const QImage img = icon.pixmap(QSize(48, 48), 1.0, mode, state).toImage().convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x)
            if (qAlpha(img.pixel(x, y)) == 255) return QColor::fromRgb(img.pixel(x, y));
    return {};
}

TEST(ToolbarGui, EveryIconLoadsAndFollowsTheTheme) {
    (void)fosIcon(QStringLiteral("file-new")); // registers the resources
    int count = 0;
    for (QDirIterator it(QStringLiteral(":/icons")); it.hasNext();) {
        const QFileInfo file(it.next());
        if (file.isDir()) continue; // e.g. :/icons/app holds the raster application icons
        const QString name = file.completeBaseName();
        const QIcon icon = fosIcon(name);
        ASSERT_FALSE(icon.isNull()) << name.toStdString();
        EXPECT_TRUE(inkOf(icon).isValid()) << name.toStdString() << " renders nothing";
        ++count;
    }
    EXPECT_GE(count, 35);
    EXPECT_TRUE(fosIcon(QStringLiteral("no-such-icon")).isNull());

    // Light theme: dark strokes; dark theme: light strokes (palette ButtonText).
    auto& theme = ThemeManager::instance();
    theme.preview(lightTheme().colors);
    const QColor light = inkOf(fosIcon(QStringLiteral("tool-move")));
    theme.preview(darkTheme().colors);
    const QColor dark = inkOf(fosIcon(QStringLiteral("tool-move")));
    theme.restore();
    EXPECT_LT(light.lightness(), 100);
    EXPECT_GT(dark.lightness(), 150);
}

TEST(ToolbarGui, OneContextToolbarPerWorkspaceWithIconsAndShortcuts) {
    MainWindow w;
    w.resize(1440, 900);
    w.show();
    settle();
    auto* tabs = w.workspaces();
    auto visibleBars = [&w] {
        QStringList names;
        for (QToolBar* b : w.findChildren<QToolBar*>())
            if (b->isVisible() && b->parentWidget() == &w) names << b->objectName();
        names.sort();
        return names;
    };
    tabs->setCurrentIndex(0);
    settle();
    EXPECT_EQ(visibleBars(), QStringList({QStringLiteral("mainToolbar"), QStringLiteral("tools3dToolbar")}));
    tabs->setCurrentIndex(1);
    settle();
    EXPECT_EQ(visibleBars(), QStringList({QStringLiteral("drawingsToolbar"), QStringLiteral("mainToolbar")}));
    tabs->setCurrentIndex(0);
    settle();

    // Every action button of the visible toolbars has an icon and a tooltip; shortcuts are in it.
    for (QToolBar* bar : w.findChildren<QToolBar*>()) {
        if (bar->parentWidget() != &w) continue;
        for (QAction* a : bar->actions()) {
            if (a->isSeparator() || qobject_cast<QWidgetAction*>(a)) continue;
            EXPECT_FALSE(a->icon().isNull()) << bar->objectName().toStdString() << ": " << a->text().toStdString();
            EXPECT_FALSE(toolTipWithShortcut(a).isEmpty());
            if (!a->shortcut().isEmpty()) {
                EXPECT_TRUE(toolTipWithShortcut(a).contains(a->shortcut().toString(QKeySequence::NativeText)))
                    << a->text().toStdString();
            }
        }
    }
    auto* move = w.findChild<QAction*>(QStringLiteral("actionToolMove"));
    ASSERT_NE(move, nullptr);
    EXPECT_TRUE(toolTipWithShortcut(move).endsWith(QStringLiteral("(M, G)")));
    EXPECT_NE(w.findChild<QToolButton*>(QStringLiteral("displayModeButton")), nullptr);
}

TEST(ToolbarGui, EmptyStateCardInTheEmptyModel) {
    QSettings().remove(QString::fromLatin1(kEmptyStateHiddenKey));
    MainWindow w;
    w.resize(1440, 900);
    w.show();
    w.session().newProject();
    settle();
    auto* card = w.findChild<EmptyStateOverlay*>(QStringLiteral("emptyStateOverlay"));
    ASSERT_NE(card, nullptr);
    EXPECT_TRUE(card->isVisible());

    // "Draw a panel" starts the Draw panel tool; the card steps aside while a tool runs.
    QTest::mouseClick(card->findChild<QToolButton*>(QStringLiteral("emptyStateDrawPanel")), Qt::LeftButton);
    settle();
    EXPECT_TRUE(w.findChild<QAction*>(QStringLiteral("actionToolDrawPanel"))->isChecked());
    EXPECT_FALSE(card->isVisible());
    w.findChild<QAction*>(QStringLiteral("actionToolSelect"))->trigger();
    settle();
    EXPECT_TRUE(card->isVisible());

    // A project with items: no card.
    ASSERT_TRUE(w.newFromTemplate(TemplateKind::BaseCabinet, std::nullopt));
    settle();
    EXPECT_FALSE(card->isVisible());
}

} // namespace
} // namespace fos::app::gui
