// SPDX-License-Identifier: AGPL-3.0-only
// Application look (label `gui`): the Dark and Light themes apply the token style sheet to the
// whole application, and every workspace and the main dialogs render in both.
// Optional: FOS_APP_STYLE_SHOT_DIR=<dir> writes screenshots (<theme>-<page>.png) for review.
#include "dialogs.hpp"
#include "fos/app/samples.hpp"
#include "settings.hpp"
#include "library_window.hpp"
#include "main_window.hpp"
#include "theme_manager.hpp"

#include <QApplication>
#include <QDir>
#include <QDockWidget>
#include <QFileInfo>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QTabWidget>
#include <QTest>
#include <QToolButton>

#include <gtest/gtest.h>

namespace fos::app::gui {
namespace {

void settle(int ms = 150) {
    QApplication::processEvents();
    QTest::qWait(ms);
}

void shot(QWidget* w, const QString& name) {
    const QImage image = w->grab().toImage();
    EXPECT_FALSE(image.isNull()) << name.toStdString();
    const QString dir = qEnvironmentVariable("FOS_APP_STYLE_SHOT_DIR");
    if (dir.isEmpty()) return;
    QDir().mkpath(dir);
    image.save(QDir(dir).filePath(name + QStringLiteral(".png")));
}

TEST(StyleGui, ThemesStyleEveryWorkspaceAndDialog) {
    auto& theme = ThemeManager::instance();
    const std::vector<SampleProject> samples = sampleProjects();
    ASSERT_FALSE(samples.empty());
    for (const auto& [mode, name] : {std::pair{ThemeMode::Dark, "dark"}, std::pair{ThemeMode::Light, "light"}}) {
        SCOPED_TRACE(name);
        theme.apply(mode);
        const QString prefix = QLatin1String(name);
        // The token sheet is installed and its indicator images exist.
        const QString css = qApp->styleSheet();
        EXPECT_TRUE(css.contains(QStringLiteral("QDockWidget::title")));
        const qsizetype at = css.indexOf(QStringLiteral("url(\"")) + 5;
        ASSERT_GT(at, 5);
        const QString image = css.mid(at, css.indexOf(QLatin1Char('"'), at) - at);
        EXPECT_TRUE(QFileInfo::exists(image)) << image.toStdString();
        EXPECT_EQ(theme.tokens(), themeTokens(mode == ThemeMode::Dark ? darkTheme().colors : lightTheme().colors));

        MainWindow w;
        w.resize(1440, 900);
        w.show();
        ASSERT_TRUE(w.openSample(samples.front().key));
        settle(300);
        // Collapsible inspector sections (shown for a selected cabinet) carry the style hook.
        for (const auto& item : w.session().project().items)
            if (item.cabinet()) {
                w.session().selectItem(item.id());
                break;
            }
        settle(200);
        bool sectionStyled = false;
        for (auto* b : w.findChildren<QToolButton*>())
            if (b->objectName().startsWith(QStringLiteral("sectionHeader:")))
                sectionStyled = sectionStyled || b->property("fosSection").toBool();
        EXPECT_TRUE(sectionStyled);
        // The diagnostics dock starts low.
        auto* diag = w.findChild<QDockWidget*>(QStringLiteral("diagnosticsDock"));
        ASSERT_NE(diag, nullptr);
        EXPECT_LE(diag->height(), 170);
        for (int i = 0; i < w.workspaces()->count(); ++i) {
            w.workspaces()->setCurrentIndex(i);
            settle(350);
            QString tab = w.workspaces()->tabText(i).remove(QLatin1Char('&')).replace(QLatin1Char(' '), QLatin1Char('_'));
            shot(&w, prefix + QStringLiteral("-ws%1-").arg(i) + tab);
        }
        w.workspaces()->setCurrentIndex(0);
        settle();
        // A menu, painted on top of the window.
        if (QMenu* menu = w.menuBar()->actions().value(0) ? w.menuBar()->actions().value(0)->menu() : nullptr) {
            menu->popup(w.mapToGlobal(QPoint(8, 30)));
            settle(250);
            QPixmap full = w.grab();
            {
                QPainter p(&full);
                p.drawPixmap(menu->mapToGlobal(QPoint()) - w.mapToGlobal(QPoint()), menu->grab());
            }
            const QString dir = qEnvironmentVariable("FOS_APP_STYLE_SHOT_DIR");
            if (!dir.isEmpty()) full.save(QDir(dir).filePath(prefix + QStringLiteral("-menu.png")));
            menu->hide();
        }
        {
            PreferencesDialog prefs(Preferences::load(), &w);
            prefs.show();
            settle(250);
            auto* pages = prefs.findChild<QTabWidget*>();
            const int count = pages ? pages->count() : 1;
            for (int i = 0; i < count; ++i) {
                if (pages) pages->setCurrentIndex(i);
                settle(120);
                shot(&prefs, prefix + QStringLiteral("-preferences%1").arg(i));
            }
            prefs.reject();
        }
        {
            LibraryWindow libraries(w.session(), &w);
            libraries.resize(1200, 800);
            libraries.show();
            settle(300);
            auto* pages = libraries.findChild<QTabWidget*>();
            const int count = pages ? std::min(pages->count(), 4) : 1;
            for (int i = 0; i < count; ++i) {
                if (pages) pages->setCurrentIndex(i);
                settle(150);
                shot(&libraries, prefix + QStringLiteral("-libraries%1").arg(i));
            }
            libraries.close();
        }
        settle();
    }
    theme.apply(ThemeMode::System);
}

} // namespace
} // namespace fos::app::gui
