// SPDX-License-Identifier: AGPL-3.0-only
// Project tabs (shell_window.hpp): two projects open at once, editing one, switching, closing
// with the save question; the header (menus of the active tab, project pill, command search).
// Optional: FOS_APP_SHELL_SHOT_DIR=<dir> writes light and dark screenshots with two tabs.
#include "command_palette.hpp"
#include "fos/app/project_name.hpp"
#include "header_bar.hpp"
#include "main_window.hpp"
#include "settings.hpp"
#include "shell_window.hpp"
#include "theme_manager.hpp"

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QTabBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QTranslator>

#include <functional>

#include <gtest/gtest.h>

namespace fos::app::gui {
namespace {

void settle(int ms = 150) {
    QApplication::processEvents();
    QTest::qWait(ms);
}

/// Saves a one-cabinet project to `path` with a standalone session (outside the shell).
void writeProject(const QString& path, TemplateKind kind) {
    Session s;
    ASSERT_TRUE(s.newFromTemplate(kind));
    ASSERT_TRUE(s.saveAs(path.toStdString()));
}

/// Runs `trigger`; the message box it opens is answered with `button`. Returns whether one opened.
bool answering(QMessageBox::StandardButton button, const std::function<void()>& trigger) {
    bool seen = false;
    QTimer timer;
    timer.setInterval(30);
    QObject::connect(&timer, &QTimer::timeout, [&] {
        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (!box || seen) return;
        seen = true;
        if (QAbstractButton* b = box->button(button)) b->click();
    });
    timer.start();
    trigger();
    timer.stop();
    return seen;
}

QString tabText(const ShellWindow& shell, int index) { return shell.projectTabs()->tabText(index); }

TEST(ShellGui, TwoProjectsInTabsEditSwitchClose) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString a = dir.filePath(QStringLiteral("alpha.fosp"));
    const QString b = dir.filePath(QStringLiteral("beta.fosp"));
    writeProject(a, TemplateKind::BaseCabinet);
    writeProject(b, TemplateKind::WallCabinet);
    const QString oldVersion = QCoreApplication::applicationVersion();
    QCoreApplication::setApplicationVersion(QStringLiteral("0.1.0-beta.4"));

    ShellWindow shell;
    shell.show();
    shell.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&shell));
    settle();
    // Start: one untouched new project with an automatic name.
    ASSERT_EQ(shell.projectCount(), 1);
    EXPECT_TRUE(isAutomaticProjectName(shell.currentProject()->displayName()));
    EXPECT_TRUE(shell.currentProject()->isPristine());

    // Open two files: the first reuses the untouched tab, the second gets a tab of its own.
    ASSERT_TRUE(shell.openProjectFile(a));
    ASSERT_TRUE(shell.openProjectFile(b));
    settle();
    ASSERT_EQ(shell.projectCount(), 2);
    EXPECT_EQ(tabText(shell, 0), QStringLiteral("alpha"));
    EXPECT_EQ(tabText(shell, 1), QStringLiteral("beta"));
    EXPECT_EQ(shell.projectTabs()->currentIndex(), 1);
    EXPECT_EQ(shell.windowTitle(), QString::fromUtf8("beta — FurnitureOS 0.1.0-beta.4"));
    EXPECT_EQ(shell.header()->pillText(), QStringLiteral("FurnitureOS / beta  0.1.0-beta.4"));
    // The header shows the active tab's own menus.
    EXPECT_EQ(shell.header()->menuBar()->actions(), shell.currentProject()->menuActions());
    // Opening an already open file focuses its tab instead of opening it twice.
    ASSERT_TRUE(shell.openProjectFile(a));
    EXPECT_EQ(shell.projectCount(), 2);
    EXPECT_EQ(shell.projectTabs()->currentIndex(), 0);
    EXPECT_EQ(shell.header()->menuBar()->actions(), shell.project(0)->menuActions());

    // Edit the first project: only it becomes modified and gets an undo step.
    MainWindow* first = shell.project(0);
    MainWindow* second = shell.project(1);
    ASSERT_NE(first, second);
    EXPECT_NE(&first->session(), &second->session());
    ASSERT_TRUE(first->session().deleteItem("cab1"));
    settle();
    EXPECT_TRUE(first->session().isDirty());
    EXPECT_FALSE(second->session().isDirty());
    EXPECT_TRUE(first->session().document().undoLabel().has_value());
    EXPECT_FALSE(second->session().document().undoLabel().has_value());
    EXPECT_EQ(first->session().project().items.size(), 0u);
    EXPECT_EQ(second->session().project().items.size(), 1u);
    EXPECT_EQ(tabText(shell, 0), QString::fromUtf8("alpha •"));
    EXPECT_EQ(shell.windowTitle(), QString::fromUtf8("alpha* — FurnitureOS 0.1.0-beta.4"));
    EXPECT_EQ(shell.header()->pillText(), QString::fromUtf8("FurnitureOS / alpha •  0.1.0-beta.4"));

    // Ctrl+Tab switches to the next tab; the title and the header follow it.
    QTest::keyClick(&shell, Qt::Key_Tab, Qt::ControlModifier);
    settle();
    EXPECT_EQ(shell.currentProject(), second);
    EXPECT_EQ(shell.windowTitle(), QString::fromUtf8("beta — FurnitureOS 0.1.0-beta.4"));
    EXPECT_EQ(shell.header()->menuBar()->actions(), second->menuActions());
    // Ctrl+Shift+Tab back (wraps around from the first tab too).
    QTest::keyClick(&shell, Qt::Key_Backtab, Qt::ControlModifier | Qt::ShiftModifier);
    settle();
    EXPECT_EQ(shell.currentProject(), first);

    // File > New: a new tab with the next automatic name; closing it asks nothing (untouched).
    shell.newProjectTab();
    settle();
    ASSERT_EQ(shell.projectCount(), 3);
    const QString newName = shell.currentProject()->displayName();
    EXPECT_TRUE(isAutomaticProjectName(newName)) << newName.toStdString();
    EXPECT_EQ(tabText(shell, 2), newName);
    EXPECT_FALSE(answering(QMessageBox::Cancel, [&] { EXPECT_TRUE(shell.closeProjectTab(2)); }));
    EXPECT_EQ(shell.projectCount(), 2);

    // Command search: finds "Save As" of the active tab's File menu.
    shell.projectTabs()->setCurrentWidget(first);
    shell.showCommandSearch();
    settle(50);
    ASSERT_TRUE(shell.commandPalette()->isVisible());
    shell.commandPalette()->setQuery(QStringLiteral("save as"));
    ASSERT_FALSE(shell.commandPalette()->listedTexts().isEmpty());
    EXPECT_EQ(shell.commandPalette()->listedTexts().front(), QStringLiteral("Save As"));
    shell.commandPalette()->setQuery(QStringLiteral("next project tab"));
    ASSERT_FALSE(shell.commandPalette()->listedTexts().isEmpty());
    EXPECT_EQ(shell.commandPalette()->listedTexts().front(), QStringLiteral("Next project tab"));
    EXPECT_TRUE(shell.commandPalette()->runSelected()); // runs after the popup closed
    settle();
    EXPECT_FALSE(shell.commandPalette()->isVisible());
    EXPECT_EQ(shell.currentProject(), second);

    // Ctrl+W on the modified tab: the save question; Cancel keeps it, Discard closes it.
    shell.projectTabs()->setCurrentWidget(first);
    settle();
    EXPECT_TRUE(answering(QMessageBox::Cancel, [&] { EXPECT_FALSE(shell.closeProjectTab(0)); }));
    EXPECT_EQ(shell.projectCount(), 2);
    EXPECT_TRUE(answering(QMessageBox::Discard, [&] {
        shell.findChild<QAction*>(QStringLiteral("actionCloseProjectTab"))->trigger();
    }));
    settle();
    ASSERT_EQ(shell.projectCount(), 1);
    EXPECT_EQ(tabText(shell, 0), QStringLiteral("beta"));
    EXPECT_EQ(shell.header()->menuBar()->actions(), shell.currentProject()->menuActions());

    // Closing the window asks for every modified tab: Cancel keeps the window open.
    ASSERT_TRUE(shell.currentProject()->session().deleteItem("cab1"));
    settle();
    EXPECT_TRUE(answering(QMessageBox::Cancel, [&] { EXPECT_FALSE(shell.close()); }));
    EXPECT_TRUE(shell.isVisible());
    EXPECT_TRUE(answering(QMessageBox::Discard, [&] { EXPECT_TRUE(shell.close()); }));
    QCoreApplication::setApplicationVersion(oldVersion);
}

TEST(ShellGui, TemplatesReuseTheUntouchedTabAndSaveProposesTheName) {
    ShellWindow shell;
    shell.show();
    settle();
    MainWindow* start = shell.currentProject();
    const QString startName = start->displayName();
    // Untouched start tab: a template goes into it and keeps its automatic name.
    EXPECT_EQ(shell.documentTarget(), start);
    ASSERT_TRUE(start->newFromTemplate(TemplateKind::BaseCabinet, std::nullopt));
    EXPECT_EQ(start->displayName(), startName);
    // Now it has an item: the next document goes into a new tab.
    MainWindow* next = shell.documentTarget();
    EXPECT_NE(next, start);
    EXPECT_EQ(shell.projectCount(), 2);
    EXPECT_NE(next->displayName(), startName);
    EXPECT_EQ(suggestedFileName(next->displayName()), next->displayName() + QStringLiteral(".fosp"));
    // Saved: the tab shows the file's base name.
    QTemporaryDir dir;
    ASSERT_TRUE(next->saveToFile(dir.filePath(QStringLiteral("kitchen left.fosp"))));
    settle();
    EXPECT_EQ(shell.projectTabs()->tabText(1), QStringLiteral("kitchen left"));
    // Keys of every tab for the start-up recovery list.
    EXPECT_EQ(shell.openRecoveryKeys().size(), 2u);
    // Nothing modified (a template is a new document, the other tab is saved): no question.
    EXPECT_FALSE(answering(QMessageBox::Cancel, [&] { EXPECT_TRUE(shell.close()); }));
}

TEST(ShellGui, Screenshots) {
    const QString shotDir = qEnvironmentVariable("FOS_APP_SHELL_SHOT_DIR");
    if (shotDir.isEmpty()) GTEST_SKIP() << "FOS_APP_SHELL_SHOT_DIR not set";
    QDir().mkpath(shotDir);
    const QString oldVersion = QCoreApplication::applicationVersion();
    QCoreApplication::setApplicationVersion(QStringLiteral("0.1.0-beta.4"));
    QTemporaryDir dir;
    const QString a = dir.filePath(QStringLiteral("Kitchen left wall.fosp"));
    writeProject(a, TemplateKind::BaseCabinet);
    ShellWindow shell;
    shell.resize(1440, 900);
    shell.show();
    ASSERT_TRUE(shell.openProjectFile(a));
    shell.newProjectTab();
    ASSERT_TRUE(shell.currentProject()->newFromTemplate(TemplateKind::WallCabinet, std::nullopt));
    ASSERT_TRUE(shell.currentProject()->session().addFromTemplate(TemplateKind::WallCabinet)); // modified
    for (const auto& [mode, name] : {std::pair{ThemeMode::Light, "light"}, std::pair{ThemeMode::Dark, "dark"}}) {
        ThemeManager::instance().apply(mode);
        settle(600);
        EXPECT_TRUE(shell.grab().save(QDir(shotDir).filePath(QStringLiteral("shell_%1.png").arg(QLatin1String(name)))));
        shell.showCommandSearch();
        shell.commandPalette()->setQuery(QStringLiteral("export"));
        settle(300);
        QPixmap full = shell.grab();
        {
            QPainter p(&full);
            p.drawPixmap(shell.commandPalette()->mapToGlobal(QPoint()) - shell.mapToGlobal(QPoint()),
                         shell.commandPalette()->grab());
        }
        EXPECT_TRUE(full.save(QDir(shotDir).filePath(QStringLiteral("shell_%1_search.png").arg(QLatin1String(name)))));
        shell.commandPalette()->hide();
    }
    answering(QMessageBox::Discard, [&] { shell.close(); });

    // Ukrainian: the header, the tabs and the menus with the longer texts (dark theme).
    QTranslator translator;
    ASSERT_TRUE(translator.load(QStringLiteral("furnitureos_uk"), QStringLiteral(FOS_APP_QM_DIR)));
    QCoreApplication::installTranslator(&translator);
    {
        ShellWindow uk;
        uk.resize(1440, 900);
        uk.show();
        ASSERT_TRUE(uk.openProjectFile(a));
        uk.newProjectTab();
        ASSERT_TRUE(uk.currentProject()->session().addFromTemplate(TemplateKind::BaseCabinet));
        EXPECT_TRUE(uk.currentProject()->displayName().startsWith(QString::fromUtf8("Проєкт ")));
        settle(600);
        EXPECT_TRUE(uk.grab().save(QDir(shotDir).filePath(QStringLiteral("shell_uk_dark.png"))));
        answering(QMessageBox::Discard, [&] { uk.close(); });
    }
    QCoreApplication::removeTranslator(&translator);
    ThemeManager::instance().apply(ThemeMode::System);
    QCoreApplication::setApplicationVersion(oldVersion);
}

} // namespace
} // namespace fos::app::gui
