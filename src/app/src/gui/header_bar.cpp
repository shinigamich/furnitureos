// SPDX-License-Identifier: AGPL-3.0-only
#include "header_bar.hpp"

#include "fos/app/theme.hpp"
#include "header_widgets.hpp"
#include "icons.hpp"
#include "theme_manager.hpp"

#include <QEvent>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QMenuBar>
#include <QPainter>
#include <QTimer>

#include <algorithm>

namespace fos::app::gui {

namespace {
constexpr int kHeight = 38;               ///< px, the whole row
constexpr int kMaxProjectNameWidth = 280; ///< px; longer names are elided in the breadcrumb
} // namespace

HeaderBar::HeaderBar(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("headerBar"));
    setFixedHeight(kHeight);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

    logo_ = new QLabel(this);
    logo_->setObjectName(QStringLiteral("headerLogo"));
    logo_->setFixedSize(20, 20);
    logo_->setToolTip(QStringLiteral("FurnitureOS"));

    menus_ = new QMenuBar(this);
    menus_->setObjectName(QStringLiteral("headerMenus"));
    menus_->setNativeMenuBar(false); // the menus belong in this row on every platform
    menus_->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);

    auto* search = new SearchBox(this);
    search->setObjectName(QStringLiteral("commandSearchButton"));
    search->setText(tr("Search commands"));
    search->setShortcutHint(QKeySequence(Qt::CTRL | Qt::Key_K).toString(QKeySequence::NativeText));
    search->setToolTip(tr("Find any command by name and run it (Ctrl+K)"));
    connect(search, &QAbstractButton::clicked, this, &HeaderBar::searchRequested);
    search_ = search;

    theme_ = new ChromeIconButton(QStringLiteral("theme"), this);
    theme_->setObjectName(QStringLiteral("themeQuickSwitch"));
    theme_->setToolTip(tr("Switch between the light and the dark theme (right-click for every theme)"));

    buttonBox_ = new QWidget(this);
    buttonBox_->setObjectName(QStringLiteral("windowButtons"));
    minimize_ = new WindowButton(WindowButton::Kind::Minimize, buttonBox_);
    minimize_->setObjectName(QStringLiteral("windowMinimizeButton"));
    minimize_->setToolTip(tr("Minimize"));
    maximize_ = new WindowButton(WindowButton::Kind::Maximize, buttonBox_);
    maximize_->setObjectName(QStringLiteral("windowMaximizeButton"));
    maximize_->setToolTip(tr("Maximize"));
    close_ = new WindowButton(WindowButton::Kind::Close, buttonBox_);
    close_->setObjectName(QStringLiteral("windowCloseButton"));
    close_->setToolTip(tr("Close"));
    auto* buttons = new QHBoxLayout(buttonBox_);
    buttons->setContentsMargins(0, 0, 0, 0);
    buttons->setSpacing(0);
    buttons->addWidget(minimize_);
    buttons->addWidget(maximize_);
    buttons->addWidget(close_);
    buttonBox_->setVisible(false);
    connect(minimize_, &QAbstractButton::clicked, this, &HeaderBar::minimizeRequested);
    connect(maximize_, &QAbstractButton::clicked, this, &HeaderBar::maximizeToggleRequested);
    connect(close_, &QAbstractButton::clicked, this, &HeaderBar::closeRequested);

    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(10, 0, 8, 0);
    row->setSpacing(4);
    row->addWidget(logo_, 0, Qt::AlignVCenter);
    row->addSpacing(4);
    row->addWidget(menus_, 0, Qt::AlignVCenter);
    row->addStretch(1);
    row->addWidget(search_, 0, Qt::AlignVCenter);
    row->addWidget(theme_, 0, Qt::AlignVCenter);
    row->addWidget(buttonBox_);

    // The breadcrumb floats above the row, centred on the window (placeBreadcrumb).
    crumb_ = new QWidget(this);
    crumb_->setObjectName(QStringLiteral("headerBreadcrumb"));
    app_ = new QLabel(QStringLiteral("FurnitureOS"), crumb_);
    app_->setObjectName(QStringLiteral("headerAppName"));
    slash_ = new QLabel(QStringLiteral("/"), crumb_);
    slash_->setObjectName(QStringLiteral("headerSlash"));
    project_ = new QLabel(crumb_);
    project_->setObjectName(QStringLiteral("headerProjectName"));
    dirty_ = new QLabel(QString::fromUtf8("•"), crumb_);
    dirty_->setObjectName(QStringLiteral("headerModified"));
    dirty_->setToolTip(tr("Unsaved changes"));
    dirty_->setVisible(false);
    version_ = new QLabel(crumb_);
    version_->setObjectName(QStringLiteral("headerVersion"));
    auto* crumbRow = new QHBoxLayout(crumb_);
    crumbRow->setContentsMargins(0, 0, 0, 0);
    crumbRow->setSpacing(6);
    crumbRow->addWidget(app_);
    crumbRow->addWidget(slash_);
    crumbRow->addWidget(project_);
    crumbRow->addWidget(dirty_);
    crumbRow->addSpacing(2);
    crumbRow->addWidget(version_);
    // Mouse presses on the breadcrumb reach the header (caption drag area on Windows).
    for (QWidget* w : {static_cast<QWidget*>(logo_), crumb_}) w->setAttribute(Qt::WA_TransparentForMouseEvents);

    restyle();
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, &HeaderBar::restyle);
}

QAbstractButton* HeaderBar::searchButton() const noexcept { return search_; }

QAbstractButton* HeaderBar::themeButton() const noexcept { return theme_; }

void HeaderBar::setMenus(const QList<QAction*>& menuActions) {
    for (QAction* a : menus_->actions()) menus_->removeAction(a);
    menus_->addActions(menuActions);
    menus_->updateGeometry();
    QTimer::singleShot(0, this, &HeaderBar::placeBreadcrumb);
}

void HeaderBar::setProject(const QString& name, bool dirty) {
    projectName_ = name;
    project_->setText(project_->fontMetrics().elidedText(name, Qt::ElideMiddle, kMaxProjectNameWidth));
    project_->setToolTip(name);
    dirty_->setVisible(dirty);
    placeBreadcrumb();
}

void HeaderBar::setVersion(const QString& version) {
    version_->setText(version);
    version_->setVisible(!version.isEmpty());
    placeBreadcrumb();
}

void HeaderBar::setWindowButtonsVisible(bool visible) {
    windowButtons_ = visible;
    buttonBox_->setVisible(visible);
    // The buttons sit flush with the window's right edge.
    layout()->setContentsMargins(10, 0, visible ? 0 : 8, 0);
    placeBreadcrumb();
}

void HeaderBar::setMaximized(bool maximized) {
    maximize_->setRestoreGlyph(maximized);
    maximize_->setToolTip(maximized ? tr("Restore Down") : tr("Maximize"));
}

QString HeaderBar::pillText() const {
    QString text = QStringLiteral("FurnitureOS / ") + projectName_;
    if (dirty_->isVisibleTo(crumb_)) text += QString::fromUtf8(" •");
    if (!version_->text().isEmpty()) text += QStringLiteral("  ") + version_->text();
    return text;
}

FrameHit HeaderBar::hitTest(QPoint pos) const {
    if (!rect().contains(pos)) return FrameHit::Client;
    if (windowButtons_ && maximize_->isVisibleTo(this) && maximize_->rect().contains(maximize_->mapFrom(this, pos)))
        return FrameHit::MaximizeButton;
    QWidget* child = childAt(pos);
    if (!child || child == logo_ || child == crumb_ || crumb_->isAncestorOf(child)) return FrameHit::Caption;
    if (child == menus_) return menus_->actionAt(menus_->mapFrom(this, pos)) ? FrameHit::Client : FrameHit::Caption;
    return FrameHit::Client;
}

void HeaderBar::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), chromeColors().chrome);
}

void HeaderBar::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    placeBreadcrumb();
}

void HeaderBar::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    placeBreadcrumb();
}

bool HeaderBar::event(QEvent* event) {
    const bool done = QWidget::event(event);
    if (event->type() == QEvent::LayoutRequest) placeBreadcrumb();
    return done;
}

void HeaderBar::placeBreadcrumb() {
    crumb_->adjustSize();
    const QSize hint = crumb_->sizeHint();
    // Between the menus and the search box; centred on the window when there is room.
    const int left = menus_->geometry().left() + menus_->sizeHint().width() + 16;
    const int right = search_->geometry().left() - 16;
    const int w = std::min(hint.width(), std::max(0, right - left));
    const int x = std::clamp((width() - w) / 2, left, std::max(left, right - w));
    crumb_->setGeometry(x, (height() - hint.height()) / 2, w, hint.height());
    crumb_->setVisible(w >= 120);
    crumb_->raise();
}

void HeaderBar::restyle() {
    const ChromeColors k = chromeColors();
    logo_->setPixmap(fosIcon(QStringLiteral("logo")).pixmap(QSize(20, 20), devicePixelRatioF()));
    setStyleSheet(QStringLiteral(
                      "#headerMenus { background: transparent; border: none; color: %1; spacing: 0px; }"
                      "#headerMenus::item { background: transparent; color: %1; padding: 4px 8px; border-radius: %5px; }"
                      "#headerMenus::item:selected { background: %3; }"
                      "#headerMenus::item:pressed { background: %4; }"
                      "#headerAppName, #headerSlash { color: %2; }"
                      "#headerProjectName { color: %1; font-weight: 600; }"
                      "#headerModified { color: %2; font-weight: bold; }"
                      "#headerVersion { background: %6; color: %2; border-radius: 4px; padding: 0px 5px; }")
                      .arg(k.text.name(), k.muted.name(), k.hover.name(), k.pressed.name())
                      .arg(k.radius - 1)
                      .arg(k.tag.name()));
    // A smaller font for the version tag.
    if (font().pointSizeF() > 0) {
        QFont small = font();
        small.setPointSizeF(std::max(6.0, font().pointSizeF() * 0.82));
        version_->setFont(small);
    }
    update();
    placeBreadcrumb();
}

} // namespace fos::app::gui
