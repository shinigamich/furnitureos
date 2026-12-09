// SPDX-License-Identifier: AGPL-3.0-only
#include "shell_window.hpp"

#include "command_palette.hpp"
#include "fos/app/project_name.hpp"
#include "fos/app/relaunch.hpp"
#include "fos/app/theme.hpp"
#include "header_bar.hpp"
#include "header_widgets.hpp"
#include "icons.hpp"
#include "main_window.hpp"
#include "project_tab_bar.hpp"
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
#include <QStackedWidget>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWindowStateChangeEvent>

namespace fos::app::gui {

namespace {

/// Absolute path of an existing file with links resolved (else absolute), for "already open?".
QString samePathKey(const QString& path) {
    const QFileInfo info(path);
    return info.exists() ? info.canonicalFilePath() : info.absoluteFilePath();
}

QString filePathOf(const MainWindow* w) { return QString::fromStdU16String(w->session().filePath().u16string()); }

MainWindow* windowOfTab(const ProjectTabBar* tabs, int index) {
    return qobject_cast<MainWindow*>(tabs->tabData(index).value<QObject*>());
}

} // namespace

ShellWindow::ShellWindow(QWidget* parent) : QMainWindow(parent) {
    setObjectName(QStringLiteral("shellWindow"));
    customFrame_ = useCustomTitleBar(Preferences::load().systemTitleBar);
    header_ = new HeaderBar(this);
    header_->setVersion(QCoreApplication::applicationVersion());
    header_->setWindowButtonsVisible(customFrame_);
    setMenuWidget(header_);
    connect(header_, &HeaderBar::minimizeRequested, this, &QWidget::showMinimized);
    connect(header_, &HeaderBar::maximizeToggleRequested, this, &ShellWindow::toggleMaximized);
    connect(header_, &HeaderBar::closeRequested, this, &QWidget::close);
    setWindowIcon(QApplication::windowIcon());  // set in main.cpp: every size of furnitureos.ico

    // The project tabs: the tab strip above a stack with one MainWindow per tab (the tab's
    // data points to its window, so the order of the stack does not matter).
    auto* central = new QWidget(this);
    central->setObjectName(QStringLiteral("projectArea"));
    strip_ = new ProjectTabStrip(central);
    tabs_ = strip_->tabBar();
    stack_ = new QStackedWidget(central);
    stack_->setObjectName(QStringLiteral("projectStack"));
    auto* column = new QVBoxLayout(central);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addWidget(strip_);
    column->addWidget(stack_, 1);
    connect(strip_, &ProjectTabStrip::newTabRequested, this, &ShellWindow::newProjectTab);
    setCentralWidget(central);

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

    connect(tabs_, &QTabBar::currentChanged, this, &ShellWindow::currentTabChanged);
    connect(tabs_, &QTabBar::tabCloseRequested, this, [this](int index) { closeProjectTab(index); });

    buildThemeMenu();
    restyle();
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, &ShellWindow::restyle);

    addProjectTab();
    resize(1440, 900);
#ifdef Q_OS_WIN
    if (customFrame_) {
        // Frameless for Qt (no frame margins of its own); NativeFrame gives the native
        // window back its resize border, snapping and shadow.
        setWindowFlag(Qt::FramelessWindowHint, true);
        frame_ = std::make_unique<NativeFrame>(this, header_->maximizeButton(),
                                               [this](QPoint pos) { return frameHitTest(pos); });
    }
#endif
}

ShellWindow::~ShellWindow() {
    // The header shows menus owned by the tabs: detach them before the tabs go.
    header_->setMenus({});
}

ProjectTabBar* ShellWindow::projectTabs() const noexcept { return tabs_; }

int ShellWindow::projectCount() const { return tabs_->count(); }

MainWindow* ShellWindow::project(int index) const {
    return index >= 0 && index < tabs_->count() ? windowOfTab(tabs_, index) : nullptr;
}

MainWindow* ShellWindow::currentProject() const { return project(tabs_->currentIndex()); }

int ShellWindow::indexOfProject(const MainWindow* window) const {
    for (int i = 0; i < tabs_->count(); ++i)
        if (window && windowOfTab(tabs_, i) == window) return i;
    return -1;
}

void ShellWindow::setCurrentProject(MainWindow* window) {
    if (const int index = indexOfProject(window); index >= 0) tabs_->setCurrentIndex(index);
}

MainWindow* ShellWindow::addProjectTab() {
    auto* w = new MainWindow(stack_, this);
    connect(w, &MainWindow::titleChanged, this, [this, w] { refreshTab(w); });
    stack_->addWidget(w);
    {
        // The first tab of an empty bar becomes current at once: before its data is set.
        const QSignalBlocker block(tabs_);
        const int index = tabs_->addTab(w->displayName());
        tabs_->setTabData(index, QVariant::fromValue(static_cast<QObject*>(w)));
    }
    if (tabs_->currentIndex() == indexOfProject(w)) currentTabChanged();
    else tabs_->setCurrentIndex(indexOfProject(w));
    refreshTab(w);
    return w;
}

bool ShellWindow::closeProjectTab(int index) {
    MainWindow* w = project(index);
    if (!w) return false;
    if (w->session().isDirty()) tabs_->setCurrentIndex(index); // show which project is asked about
    if (!w->prepareToClose()) return false;
    if (currentProject() == w) header_->setMenus({});
    tabs_->removeTab(indexOfProject(w));
    stack_->removeWidget(w);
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
    palette_->open(collectCommands(header_->menuBar(), bars, {search_, nextTab_, previousTab_}));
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
        tabs_->removeTab(indexOfProject(target));
        stack_->removeWidget(target);
        target->deleteLater();
        if (current) setCurrentProject(current);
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
    if (w) stack_->setCurrentWidget(w);
    header_->setMenus(w ? w->menuActions() : QList<QAction*>{});
    if (w) refreshTab(w);
    else header_->setProject(QString(), false);
}

void ShellWindow::refreshTab(MainWindow* w) {
    const int index = indexOfProject(w);
    if (index < 0) return;
    const QString name = w->displayName();
    const bool dirty = w->session().isDirty();
    tabs_->setTabText(index, name); // painted as is (no mnemonics); the dot shows `dirty`
    tabs_->setTabModified(index, dirty);
    const QString path = filePathOf(w);
    QString tip = path.isEmpty() ? tr("%1 — not saved yet").arg(name)
                                 : name + QLatin1Char('\n') + QDir::toNativeSeparators(path);
    if (dirty) tip += QLatin1Char('\n') + tr("Unsaved changes");
    tabs_->setTabToolTip(index, tip);
    if (w != currentProject()) return;
    header_->setProject(name, dirty);
    setWindowTitle(w->windowTitle());
}

void ShellWindow::buildThemeMenu() {
    QAbstractButton* button = header_->themeButton();
    auto* menu = new QMenu(button);
    menu->setObjectName(QStringLiteral("themeMenu"));
    // Click: light <-> dark; right-click: every theme, the current one checked.
    button->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(button, &QWidget::customContextMenuRequested, this, [button, menu] {
        menu->popup(button->mapToGlobal(QPoint(0, button->height() + 2)));
    });
    connect(button, &QAbstractButton::clicked, this, [this] {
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
    // The toolbars of the project tabs: one flat row with a hairline below; the active tab
    // above joins them.
    setStyleSheet(QStringLiteral("QMainWindow#mainWindow > QToolBar { border: none; border-bottom: 1px solid %1;"
                                 " spacing: 2px; padding: 1px 4px; }")
                      .arg(ThemeManager::instance().tokens().border.name()));
}

void ShellWindow::toggleMaximized() {
    if (isMaximized()) showNormal();
    else showMaximized();
}

void ShellWindow::updateWindowState() {
    header_->setMaximized(isMaximized());
#ifdef Q_OS_WIN
    // A maximised window's frame lies outside the monitor; with the custom frame it is client
    // area, so the contents keep clear of it.
    if (frame_) setContentsMargins(isMaximized() && !isFullScreen() ? frame_->maximizedMargins() : QMargins());
#endif
}

FrameHit ShellWindow::frameHitTest(QPoint pos) const {
    if (header_->geometry().contains(pos)) return header_->hitTest(header_->mapFrom(this, pos));
    if (strip_->isVisible() && strip_->rect().contains(strip_->mapFrom(this, pos)))
        return strip_->isEmptyArea(strip_->mapFrom(this, pos)) ? FrameHit::Caption : FrameHit::Client;
    return FrameHit::Client;
}

void ShellWindow::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange) updateWindowState();
    if (event->type() == QEvent::ActivationChange) header_->update(); // window button glyphs
}

bool ShellWindow::event(QEvent* event) {
#ifdef Q_OS_WIN
    // The native window can be recreated (e.g. for OpenGL): styles and DWM frame again.
    if (frame_ && (event->type() == QEvent::WinIdChange || event->type() == QEvent::Show)) {
        const bool done = QMainWindow::event(event);
        frame_->apply();
        updateWindowState();
        return done;
    }
#endif
    return QMainWindow::event(event);
}

bool ShellWindow::nativeEvent(const QByteArray& eventType, void* message, qintptr* result) {
#ifdef Q_OS_WIN
    if (frame_ && eventType == "windows_generic_MSG" && frame_->handle(message, result)) return true;
#endif
    return QMainWindow::nativeEvent(eventType, message, result);
}

} // namespace fos::app::gui
