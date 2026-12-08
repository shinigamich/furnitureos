// SPDX-License-Identifier: AGPL-3.0-only
#include "shell_window.hpp"

#include "command_palette.hpp"
#include "fos/app/project_name.hpp"
#include "fos/app/relaunch.hpp"
#include "fos/app/theme.hpp"
#include "header_bar.hpp"
#include "icons.hpp"
#include "main_window.hpp"
#include "settings.hpp"
#include "theme_manager.hpp"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QDir>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QTabBar>
#include <QTabWidget>
#include <QToolBar>
#include <QToolButton>

namespace fos::app::gui {

namespace {

/// Absolute path of an existing file with links resolved (else absolute), for "already open?".
QString samePathKey(const QString& path) {
    const QFileInfo info(path);
    return info.exists() ? info.canonicalFilePath() : info.absoluteFilePath();
}

QString filePathOf(const MainWindow* w) { return QString::fromStdU16String(w->session().filePath().u16string()); }

} // namespace

ShellWindow::ShellWindow(QWidget* parent) : QMainWindow(parent) {
    setObjectName(QStringLiteral("shellWindow"));
    header_ = new HeaderBar(this);
    header_->setVersion(QCoreApplication::applicationVersion());
    setMenuWidget(header_);

    tabs_ = new QTabWidget(this);
    tabs_->setObjectName(QStringLiteral("projectTabs"));
    tabs_->setDocumentMode(true);
    tabs_->setTabsClosable(true);
    tabs_->setMovable(true);
    tabs_->tabBar()->setObjectName(QStringLiteral("projectTabBar"));
    tabs_->tabBar()->setExpanding(false);
    tabs_->tabBar()->setElideMode(Qt::ElideRight);
    tabs_->tabBar()->setUsesScrollButtons(true);
    auto* plus = new QToolButton(tabs_);
    plus->setObjectName(QStringLiteral("newProjectTabButton"));
    plus->setIcon(fosIcon(QStringLiteral("tab-new")));
    plus->setAutoRaise(true);
    plus->setToolTip(tr("New project in a new tab (Ctrl+N)"));
    tabs_->setCornerWidget(plus, Qt::TopRightCorner);
    connect(plus, &QToolButton::clicked, this, &ShellWindow::newProjectTab);
    setCentralWidget(tabs_);

    auto make = [this](const QString& text, const QList<QKeySequence>& keys, const char* name) {
        auto* a = new QAction(text, this);
        a->setObjectName(QString::fromLatin1(name));
        a->setShortcuts(keys);
        addAction(a); // window-wide shortcuts
        return a;
    };
    closeTab_ = make(tr("&Close project tab"), {QKeySequence(Qt::CTRL | Qt::Key_W)}, "actionCloseProjectTab");
    closeTab_->setToolTip(tr("Close the current project tab (asks to save changes)"));
    nextTab_ = make(tr("&Next project tab"), {QKeySequence(Qt::CTRL | Qt::Key_Tab)}, "actionNextProjectTab");
    previousTab_ = make(tr("P&revious project tab"),
                        {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Backtab), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Tab)},
                        "actionPreviousProjectTab");
    search_ = make(tr("Search commands…"), {QKeySequence(Qt::CTRL | Qt::Key_K)}, "actionCommandSearch");
    connect(closeTab_, &QAction::triggered, this, [this] { closeProjectTab(tabs_->currentIndex()); });
    connect(nextTab_, &QAction::triggered, this, [this] {
        if (tabs_->count() > 1) tabs_->setCurrentIndex((tabs_->currentIndex() + 1) % tabs_->count());
    });
    connect(previousTab_, &QAction::triggered, this, [this] {
        if (tabs_->count() > 1) tabs_->setCurrentIndex((tabs_->currentIndex() + tabs_->count() - 1) % tabs_->count());
    });
    connect(search_, &QAction::triggered, this, &ShellWindow::showCommandSearch);
    connect(header_, &HeaderBar::searchRequested, this, &ShellWindow::showCommandSearch);
    palette_ = new CommandPalette(this);

    connect(tabs_, &QTabWidget::currentChanged, this, &ShellWindow::currentTabChanged);
    connect(tabs_, &QTabWidget::tabCloseRequested, this, [this](int index) { closeProjectTab(index); });

    buildThemeMenu();
    restyle();
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, &ShellWindow::restyle);

    addProjectTab();
    resize(1440, 900);
}

ShellWindow::~ShellWindow() {
    // The header shows menus owned by the tabs: detach them before the tabs go.
    header_->setMenus({});
}

int ShellWindow::projectCount() const { return tabs_->count(); }

MainWindow* ShellWindow::project(int index) const { return qobject_cast<MainWindow*>(tabs_->widget(index)); }

MainWindow* ShellWindow::currentProject() const { return qobject_cast<MainWindow*>(tabs_->currentWidget()); }

MainWindow* ShellWindow::addProjectTab() {
    auto* w = new MainWindow(tabs_, this);
    connect(w, &MainWindow::titleChanged, this, [this, w] { refreshTab(w); });
    const int index = tabs_->addTab(w, w->displayName());
    tabs_->setCurrentIndex(index);
    refreshTab(w);
    return w;
}

bool ShellWindow::closeProjectTab(int index) {
    MainWindow* w = project(index);
    if (!w) return false;
    if (w->session().isDirty()) tabs_->setCurrentIndex(index); // show which project is asked about
    if (!w->prepareToClose()) return false;
    if (tabs_->currentWidget() == w) header_->setMenus({});
    tabs_->removeTab(tabs_->indexOf(w));
    w->deleteLater();
    if (tabs_->count() == 0 && !closing_) addProjectTab();
    return true;
}

void ShellWindow::openFiles(const QStringList& paths) {
    for (const QString& path : paths) openProjectFile(path);
}

void ShellWindow::offerStartupRecovery() {
    if (MainWindow* w = currentProject()) w->offerStartupRecovery();
}

void ShellWindow::startupUpdateCheck() {
    if (MainWindow* w = currentProject()) w->startupUpdateCheck();
}

void ShellWindow::showCommandSearch() {
    MainWindow* w = currentProject();
    QList<QToolBar*> bars;
    if (w)
        for (QToolBar* bar : w->findChildren<QToolBar*>(Qt::FindDirectChildrenOnly))
            if (bar->isVisible()) bars << bar;
    palette_->open(collectCommands(header_->menuBar(), bars, {search_, nextTab_, previousTab_}), header_);
}

void ShellWindow::newProjectTab() { addProjectTab(); }

MainWindow* ShellWindow::documentTarget() {
    MainWindow* current = currentProject();
    return current && current->isPristine() ? current : addProjectTab();
}

bool ShellWindow::openProjectFile(const QString& path) {
    const QString key = samePathKey(path);
    for (int i = 0; i < tabs_->count(); ++i) {
        const MainWindow* w = project(i);
        if (!w || w->session().filePath().empty()) continue;
        if (samePathKey(filePathOf(w)) == key) {
            tabs_->setCurrentIndex(i);
            return true;
        }
    }
    MainWindow* current = currentProject();
    const bool reuse = current && current->isPristine();
    MainWindow* target = reuse ? current : addProjectTab();
    if (target->openFile(path)) {
        refreshTab(target);
        return true;
    }
    if (!reuse) {
        // The new tab is not needed after all; back to the tab that was current.
        tabs_->removeTab(tabs_->indexOf(target));
        target->deleteLater();
        if (current) tabs_->setCurrentWidget(current);
    }
    return false;
}

bool ShellWindow::restartApplication() {
    // The normal close flow (every modified tab: Save / Discard / Cancel). Closing the last
    // window must not end the event loop yet: the restart may still fail.
    const bool quitOnLast = QApplication::quitOnLastWindowClosed();
    QApplication::setQuitOnLastWindowClosed(false);
    const bool closed = close();
    QApplication::setQuitOnLastWindowClosed(quitOnLast);
    if (!closed) return false;

    // Every tab with a file, as it is on disk now, in tab order.
    QStringList documents;
    for (int i = 0; i < tabs_->count(); ++i)
        if (const MainWindow* w = project(i); w && !w->session().filePath().empty())
            documents << QFileInfo(filePathOf(w)).absoluteFilePath();
    const QString program = relaunchProgram(QCoreApplication::applicationFilePath(), qEnvironmentVariable("APPIMAGE"));
    const QStringList arguments = relaunchArguments(QCoreApplication::arguments(), documents);
    if (!QProcess::startDetached(program, arguments, QDir::currentPath())) {
        closing_ = false;
        show();
        QMessageBox::warning(this, tr("Restart"),
                             tr("FurnitureOS could not be started again (%1). Your settings are saved; close the "
                                "application and start it again to use them.")
                                 .arg(QDir::toNativeSeparators(program)));
        return false;
    }
    // exit(), not quit(): the tabs were already asked; no second round of close events.
    QCoreApplication::exit(0);
    return true;
}

void ShellWindow::preferencesChanged(MainWindow* source) {
    for (int i = 0; i < tabs_->count(); ++i)
        if (MainWindow* w = project(i); w && w != source) w->reloadPreferences();
}

std::vector<std::string> ShellWindow::openRecoveryKeys() const {
    std::vector<std::string> keys;
    for (int i = 0; i < tabs_->count(); ++i)
        if (const MainWindow* w = project(i)) keys.push_back(w->session().recoveryKey());
    return keys;
}

QList<QAction*> ShellWindow::tabActions() const { return {closeTab_, nextTab_, previousTab_}; }

void ShellWindow::closeEvent(QCloseEvent* event) {
    // Every tab in order; the modified ones are shown while they are asked about.
    for (int i = 0; i < tabs_->count(); ++i) {
        MainWindow* w = project(i);
        if (!w) continue;
        if (w->session().isDirty()) tabs_->setCurrentIndex(i);
        if (!w->prepareToClose()) {
            event->ignore();
            return;
        }
    }
    closing_ = true;
    event->accept();
}

void ShellWindow::currentTabChanged() {
    MainWindow* w = currentProject();
    header_->setMenus(w ? w->menuActions() : QList<QAction*>{});
    if (w) refreshTab(w);
    else header_->setProject(QString(), false);
}

void ShellWindow::refreshTab(MainWindow* w) {
    const int index = tabs_->indexOf(w);
    if (index < 0) return;
    const QString name = w->displayName();
    const bool dirty = w->session().isDirty();
    QString text = name + modifiedMarker(dirty);
    tabs_->setTabText(index, text.replace(QLatin1Char('&'), QStringLiteral("&&")));
    const QString path = filePathOf(w);
    tabs_->setTabToolTip(index, path.isEmpty() ? tr("%1 — not saved yet").arg(name) : QDir::toNativeSeparators(path));
    if (w != currentProject()) return;
    header_->setProject(name, dirty);
    setWindowTitle(w->windowTitle());
}

void ShellWindow::buildThemeMenu() {
    QToolButton* button = header_->themeButton();
    auto* menu = new QMenu(button);
    button->setMenu(menu);
    // Click: light <-> dark; the arrow: every theme, the current one checked.
    connect(button, &QToolButton::clicked, this, [this] {
        applyThemeMode(static_cast<int>(ThemeManager::instance().isDark() ? ThemeMode::Light : ThemeMode::Dark));
    });
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->clear();
        auto* group = new QActionGroup(menu);
        ThemeManager& themes = ThemeManager::instance();
        auto add = [&](const QString& text, ThemeMode mode, const QString& custom) {
            QAction* a = menu->addAction(text);
            a->setCheckable(true);
            a->setChecked(themes.mode() == mode && (mode != ThemeMode::Custom || themes.customThemeName() == custom));
            group->addAction(a);
            connect(a, &QAction::triggered, this, [this, mode, custom] {
                Preferences p = Preferences::load();
                p.customTheme = mode == ThemeMode::Custom ? custom : p.customTheme;
                p.theme = mode;
                p.save();
                ThemeManager::instance().apply(mode, p.customTheme);
                preferencesChanged(nullptr);
            });
        };
        add(tr("System"), ThemeMode::System, {});
        add(tr("Light"), ThemeMode::Light, {});
        add(tr("Dark"), ThemeMode::Dark, {});
        const auto custom = themes.customThemes();
        if (!custom.empty()) menu->addSeparator();
        for (const Theme& t : custom) add(t.name, ThemeMode::Custom, t.name);
    });
}

void ShellWindow::applyThemeMode(int mode) {
    Preferences p = Preferences::load();
    p.theme = static_cast<ThemeMode>(mode);
    p.save();
    ThemeManager::instance().apply(p.theme, p.customTheme);
    preferencesChanged(nullptr); // every tab's copy of the preferences
}

void ShellWindow::restyle() {
    const ThemeColors& c = ThemeManager::instance().colors();
    const bool dark = isDarkTheme(c);
    const QColor strip = dark ? mixColors(c.window, QColor(0, 0, 0), 0.18) : mixColors(c.window, QColor(0, 0, 0), 0.04);
    const QColor line = mixColors(strip, c.text, dark ? 0.16 : 0.13);
    const QColor hover = mixColors(strip, c.text, 0.08);
    const QColor muted = mutedTextColor(c);
    tabs_->tabBar()->setStyleSheet(
        QStringLiteral("QTabBar#projectTabBar { background: %1; }"
                       "QTabBar#projectTabBar::tab { background: %1; color: %2; border: none;"
                       " border-right: 1px solid %3; border-top: 2px solid transparent;"
                       " padding: 4px 6px 4px 12px; min-width: 90px; max-width: 260px; }"
                       "QTabBar#projectTabBar::tab:selected { background: %4; color: %5; border-top: 2px solid %6; }"
                       "QTabBar#projectTabBar::tab:hover:!selected { background: %7; }")
            .arg(strip.name(), muted.name(), line.name(), c.window.name(), c.text.name(), c.highlight.name(),
                 hover.name()));
    tabs_->setStyleSheet(QStringLiteral("QTabWidget#projectTabs::pane { border: none; }"
                                        "QTabWidget#projectTabs > QToolButton#newProjectTabButton,"
                                        " QToolButton#newProjectTabButton { border-radius: 5px; margin: 1px 4px; }"
                                        "QToolButton#newProjectTabButton:hover { background: %1; }")
                             .arg(hover.name()));
    // The toolbars of the project tabs: one flat row with a hairline below the header and tabs.
    setStyleSheet(QStringLiteral("QMainWindow#mainWindow > QToolBar { border: none; border-bottom: 1px solid %1;"
                                 " spacing: 2px; padding: 1px 4px; }")
                      .arg(line.name()));
}

} // namespace fos::app::gui
