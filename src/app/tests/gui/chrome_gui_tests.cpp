// SPDX-License-Identifier: AGPL-3.0-only
// The window chrome: frame hit tests of the custom title bar (window_frame.hpp, header_bar.hpp),
// the custom-painted project tabs (project_tab_bar.hpp) and the command palette overlay.
// The Win32 side (NativeFrame) is not run here; its hit-test rules are.
#include "command_palette.hpp"
#include "header_bar.hpp"
#include "header_widgets.hpp"
#include "main_window.hpp"
#include "project_tab_bar.hpp"
#include "shell_window.hpp"
#include "window_frame.hpp"

#include <QApplication>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QSignalSpy>
#include <QTest>
#include <QToolButton>

#include <cstdlib>

#include <gtest/gtest.h>

namespace fos::app::gui {
namespace {

void settle(int ms = 100) {
    QApplication::processEvents();
    QTest::qWait(ms);
}

/// Sends one mouse event with an explicit button state (QTest::mouseMove carries none).
void sendMouse(QWidget* w, QEvent::Type type, QPoint pos, Qt::MouseButton button, Qt::MouseButtons buttons) {
    QMouseEvent e(type, QPointF(pos), QPointF(w->mapToGlobal(pos)), button, buttons, Qt::NoModifier);
    QApplication::sendEvent(w, &e);
}

TEST(WindowFrame, ResizeBorderHit) {
    const QSize size(1000, 700);
    const int b = 8; // borders: x < 8 or x >= 992, y < 8 or y >= 692
    EXPECT_EQ(resizeBorderHit(size, {0, 0}, b, false), FrameHit::TopLeft);
    EXPECT_EQ(resizeBorderHit(size, {999, 0}, b, false), FrameHit::TopRight);
    EXPECT_EQ(resizeBorderHit(size, {0, 699}, b, false), FrameHit::BottomLeft);
    EXPECT_EQ(resizeBorderHit(size, {999, 699}, b, false), FrameHit::BottomRight);
    EXPECT_EQ(resizeBorderHit(size, {500, 7}, b, false), FrameHit::Top);
    EXPECT_EQ(resizeBorderHit(size, {500, 692}, b, false), FrameHit::Bottom);
    EXPECT_EQ(resizeBorderHit(size, {7, 350}, b, false), FrameHit::Left);
    EXPECT_EQ(resizeBorderHit(size, {992, 350}, b, false), FrameHit::Right);
    EXPECT_EQ(resizeBorderHit(size, {8, 8}, b, false), FrameHit::Client);     // first pixel inside
    EXPECT_EQ(resizeBorderHit(size, {991, 691}, b, false), FrameHit::Client); // last pixel inside
    EXPECT_EQ(resizeBorderHit(size, {0, 0}, b, true), FrameHit::Client);      // maximised: no border
    EXPECT_EQ(resizeBorderHit(size, {-1, 5}, b, false), FrameHit::Client);    // outside
    EXPECT_EQ(resizeBorderHit(size, {0, 0}, 0, false), FrameHit::Client);
    // The custom title bar exists on Windows only; the system title bar choice always wins.
    EXPECT_FALSE(useCustomTitleBar(true));
    EXPECT_EQ(useCustomTitleBar(false), customTitleBarAvailable());
#ifndef Q_OS_WIN
    EXPECT_FALSE(customTitleBarAvailable());
#endif
}

TEST(WindowChrome, HeaderAndTabStripHitTests) {
    ShellWindow shell;
    shell.resize(1300, 800);
    shell.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&shell));
    settle();
    HeaderBar* header = shell.header();
    EXPECT_EQ(shell.usesCustomTitleBar(), customTitleBarAvailable());
    EXPECT_EQ(header->windowButtonsVisible(), shell.usesCustomTitleBar());
    EXPECT_EQ(header->height(), 38);
    // Show the window buttons as on Windows (the hit test rules are the same everywhere).
    header->setWindowButtonsVisible(true);
    settle();
    ASSERT_TRUE(header->maximizeButton()->isVisible());
    auto at = [&](QWidget* w, QPoint p) { return w->mapTo(&shell, p); };
    auto centre = [&](QWidget* w) { return at(w, w->rect().center()); };
    EXPECT_EQ(shell.frameHitTest(centre(header->maximizeButton())), FrameHit::MaximizeButton);
    EXPECT_EQ(shell.frameHitTest(centre(header->minimizeButton())), FrameHit::Client);
    EXPECT_EQ(shell.frameHitTest(centre(header->closeButton())), FrameHit::Client);
    EXPECT_EQ(shell.frameHitTest(centre(header->searchButton())), FrameHit::Client);
    EXPECT_EQ(shell.frameHitTest(centre(header->themeButton())), FrameHit::Client);
    // The close button is the last thing in the row, flush with the right edge.
    EXPECT_EQ(header->closeButton()->mapTo(header, QPoint(header->closeButton()->width(), 0)).x(), header->width());
    // A menu title is interactive; the empty header between the menus and the search is caption.
    QMenuBar* menus = header->menuBar();
    ASSERT_FALSE(menus->actions().isEmpty());
    EXPECT_EQ(shell.frameHitTest(at(menus, menus->actionGeometry(menus->actions().front()).center())), FrameHit::Client);
    EXPECT_EQ(shell.frameHitTest(at(header->searchButton(), QPoint(-6, 10))), FrameHit::Caption);
    EXPECT_EQ(shell.frameHitTest(at(header, QPoint(header->width() / 2, header->height() / 2))), FrameHit::Caption);
    EXPECT_EQ(shell.frameHitTest(at(header, QPoint(12, header->height() / 2))), FrameHit::Caption); // logo
    // Tab strip: tabs and "+" are client; the empty chrome after them is caption.
    ProjectTabStrip* strip = shell.projectTabStrip();
    ProjectTabBar* tabs = shell.projectTabs();
    EXPECT_EQ(shell.frameHitTest(at(tabs, tabs->tabRect(0).center())), FrameHit::Client);
    EXPECT_EQ(shell.frameHitTest(centre(strip->newTabButton())), FrameHit::Client);
    EXPECT_EQ(shell.frameHitTest(at(strip, QPoint(strip->width() - 20, strip->height() / 2))), FrameHit::Caption);
    // Content below the chrome.
    EXPECT_EQ(shell.frameHitTest(QPoint(shell.width() / 2, shell.height() / 2)), FrameHit::Client);

    // The window buttons ask the window; the maximise glyph follows the state.
    QSignalSpy min(header, &HeaderBar::minimizeRequested);
    QSignalSpy max(header, &HeaderBar::maximizeToggleRequested);
    QTest::mouseClick(header->minimizeButton(), Qt::LeftButton);
    QTest::mouseClick(header->maximizeButton(), Qt::LeftButton);
    EXPECT_EQ(min.count(), 1);
    EXPECT_EQ(max.count(), 1);
    header->setMaximized(true);
    EXPECT_TRUE(header->maximizeButton()->restoreGlyph());
    header->setMaximized(false);
    EXPECT_FALSE(header->maximizeButton()->restoreGlyph());
    header->setWindowButtonsVisible(false);
    EXPECT_FALSE(header->maximizeButton()->isVisible());
    EXPECT_EQ(header->hitTest(header->maximizeButton()->mapTo(header, QPoint(5, 5))), FrameHit::Caption);
    shell.close();
}

TEST(WindowChrome, ProjectTabsCloseGlyphMiddleClickDragAndPlus) {
    ShellWindow shell;
    shell.resize(1300, 800);
    shell.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&shell));
    shell.newProjectTab();
    shell.newProjectTab();
    settle();
    ProjectTabBar* tabs = shell.projectTabs();
    ASSERT_EQ(tabs->count(), 3);
    ASSERT_EQ(tabs->currentIndex(), 2);
    // Close glyph: on the active tab; on an inactive one only under the mouse.
    EXPECT_FALSE(tabs->closeRect(2).isEmpty());
    EXPECT_TRUE(tabs->closeRect(0).isEmpty());
    sendMouse(tabs, QEvent::MouseMove, tabs->tabRect(0).center(), Qt::NoButton, Qt::NoButton);
    EXPECT_FALSE(tabs->closeRect(0).isEmpty());
    EXPECT_TRUE(tabs->tabRect(0).contains(tabs->closeRect(0)));
    // The tooltip names the project.
    EXPECT_TRUE(tabs->tabToolTip(0).contains(shell.project(0)->displayName()));

    // Drag tab 0 to the right past the centre of tab 1: the order changes, the tab stays current.
    MainWindow* a = shell.project(0);
    MainWindow* b = shell.project(1);
    const QPoint start = tabs->tabRect(0).center() - QPoint(20, 0);
    sendMouse(tabs, QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    EXPECT_EQ(shell.currentProject(), a);
    const QPoint target(tabs->tabRect(1).center().x() + 30, start.y());
    for (int x = start.x(); x <= target.x(); x += 10)
        sendMouse(tabs, QEvent::MouseMove, QPoint(x, start.y()), Qt::NoButton, Qt::LeftButton);
    EXPECT_EQ(tabs->draggedTab(), 1);
    sendMouse(tabs, QEvent::MouseButtonRelease, target, Qt::LeftButton, Qt::NoButton);
    settle();
    EXPECT_EQ(tabs->draggedTab(), -1);
    EXPECT_EQ(shell.project(0), b);
    EXPECT_EQ(shell.project(1), a);
    EXPECT_EQ(shell.currentProject(), a);
    EXPECT_EQ(tabs->tabText(1), a->displayName());

    // Middle-click closes a tab (untouched project: no question).
    sendMouse(tabs, QEvent::MouseButtonPress, tabs->tabRect(2).center(), Qt::MiddleButton, Qt::MiddleButton);
    sendMouse(tabs, QEvent::MouseButtonRelease, tabs->tabRect(2).center(), Qt::MiddleButton, Qt::NoButton);
    settle();
    ASSERT_EQ(tabs->count(), 2);
    // A click on the close glyph of the active tab closes it.
    const QPoint close = tabs->closeRect(tabs->currentIndex()).center();
    sendMouse(tabs, QEvent::MouseButtonPress, close, Qt::LeftButton, Qt::LeftButton);
    sendMouse(tabs, QEvent::MouseButtonRelease, close, Qt::LeftButton, Qt::NoButton);
    settle();
    ASSERT_EQ(tabs->count(), 1);
    EXPECT_EQ(shell.currentProject(), b);
    // "+" sits right after the last tab and opens a new project.
    QAbstractButton* plus = shell.projectTabStrip()->newTabButton();
    const int plusLeft = plus->mapTo(shell.projectTabStrip(), QPoint()).x();
    const int lastRight = tabs->mapTo(shell.projectTabStrip(), tabs->tabRect(0).topRight()).x();
    EXPECT_GT(plusLeft, lastRight);
    EXPECT_LT(plusLeft, lastRight + 16);
    QTest::mouseClick(plus, Qt::LeftButton);
    settle();
    EXPECT_EQ(tabs->count(), 2);
    EXPECT_EQ(tabs->currentIndex(), 1);
    shell.close();
}

TEST(WindowChrome, TabWidthsElisionAndScrollButtons) {
    ProjectTabStrip strip;
    strip.resize(900, 34);
    ProjectTabBar* tabs = strip.tabBar();
    tabs->addTab(QStringLiteral("A"));
    tabs->addTab(QString(80, QLatin1Char('x')));
    tabs->setTabModified(1, true);
    strip.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&strip));
    settle();
    EXPECT_EQ(tabs->tabSizeHint(0).width(), 96);  // a short name gets the minimum width
    EXPECT_EQ(tabs->tabSizeHint(1).width(), 220); // a long name is elided at the maximum width
    EXPECT_TRUE(tabs->isTabModified(1));
    EXPECT_FALSE(tabs->isTabModified(0));
    // Moving a tab keeps its modified flag with it.
    tabs->moveTab(1, 0);
    EXPECT_TRUE(tabs->isTabModified(0));
    EXPECT_FALSE(tabs->isTabModified(1));
    auto scrollButtonsVisible = [&] {
        for (QToolButton* b : tabs->findChildren<QToolButton*>())
            if (b->isVisible()) return true;
        return false;
    };
    EXPECT_FALSE(scrollButtonsVisible());
    // Sixteen long names do not fit in 900 px (16 x 72 px shrunk tabs = 1152 px).
    for (int i = 0; i < 14; ++i) tabs->addTab(QStringLiteral("A rather long project name %1").arg(i));
    settle();
    EXPECT_TRUE(scrollButtonsVisible());
    // Middle-click asks to close the tab under the mouse.
    QSignalSpy close(tabs, &QTabBar::tabCloseRequested);
    tabs->setCurrentIndex(0);
    const QPoint p = tabs->tabRect(0).center();
    sendMouse(tabs, QEvent::MouseButtonPress, p, Qt::MiddleButton, Qt::MiddleButton);
    sendMouse(tabs, QEvent::MouseButtonRelease, p, Qt::MiddleButton, Qt::NoButton);
    ASSERT_EQ(close.count(), 1);
    EXPECT_EQ(close.front().front().toInt(), 0);
}

TEST(WindowChrome, CommandPaletteOverlayKeyboardAndDismiss) {
    ShellWindow shell;
    shell.resize(1300, 800);
    shell.show();
    shell.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&shell));
    settle();
    CommandPalette* palette = shell.commandPalette();
    shell.showCommandSearch();
    settle(50);
    ASSERT_TRUE(palette->isVisible());
    // An overlay over the whole window with the card centred horizontally near the top.
    EXPECT_EQ(palette->geometry(), shell.rect());
    const QRect card = palette->card()->geometry();
    EXPECT_LE(std::abs(card.center().x() - shell.width() / 2), 1);
    EXPECT_LE(card.width(), 640);
    EXPECT_TRUE(palette->searchField()->hasFocus());
    // Keyboard: Down moves to the next listed command, Up back, Esc closes.
    QTest::keyClicks(palette->searchField(), QStringLiteral("project tab"));
    const QStringList listed = palette->listedTexts();
    ASSERT_GE(listed.size(), 2);
    EXPECT_EQ(palette->selectedText(), listed.at(0));
    QTest::keyClick(palette->searchField(), Qt::Key_Down);
    EXPECT_EQ(palette->selectedText(), listed.at(1));
    QTest::keyClick(palette->searchField(), Qt::Key_Up);
    EXPECT_EQ(palette->selectedText(), listed.at(0));
    QTest::keyClick(palette->searchField(), Qt::Key_Up); // wraps to the last enabled command
    EXPECT_NE(palette->selectedText(), listed.at(0));
    QTest::keyClick(palette->searchField(), Qt::Key_Escape);
    EXPECT_FALSE(palette->isVisible());
    // A click outside the card closes it too; inside it stays open.
    shell.showCommandSearch();
    settle(50);
    QTest::mouseClick(palette, Qt::LeftButton, Qt::NoModifier, card.center());
    EXPECT_TRUE(palette->isVisible());
    QTest::mouseClick(palette, Qt::LeftButton, Qt::NoModifier, QPoint(10, shell.height() - 10));
    EXPECT_FALSE(palette->isVisible());
    // No match: an empty list and a message instead of rows.
    shell.showCommandSearch();
    palette->setQuery(QStringLiteral("zzqqxx"));
    EXPECT_TRUE(palette->listedTexts().isEmpty());
    EXPECT_FALSE(palette->runSelected());
    palette->dismiss();
    shell.close();
}

} // namespace
} // namespace fos::app::gui
