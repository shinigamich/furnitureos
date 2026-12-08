// SPDX-License-Identifier: AGPL-3.0-only
#include "header_bar.hpp"

#include "fos/app/theme.hpp"
#include "icons.hpp"
#include "theme_manager.hpp"

#include <QEvent>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QMenuBar>
#include <QTimer>
#include <QToolButton>

#include <algorithm>

namespace fos::app::gui {

namespace {
constexpr int kMaxProjectNameWidth = 280; ///< px; longer names are elided in the pill
}

HeaderBar::HeaderBar(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("headerBar"));
    setAttribute(Qt::WA_StyledBackground);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

    menus_ = new QMenuBar(this);
    menus_->setObjectName(QStringLiteral("headerMenus"));
    menus_->setNativeMenuBar(false); // the menus belong in this row on every platform
    menus_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);

    search_ = new QToolButton(this);
    search_->setObjectName(QStringLiteral("commandSearchButton"));
    search_->setIcon(fosIcon(QStringLiteral("search")));
    search_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    search_->setText(tr("Search commands") + QStringLiteral("    ") +
                     QKeySequence(Qt::CTRL | Qt::Key_K).toString(QKeySequence::NativeText));
    search_->setToolTip(tr("Find any command by name and run it (Ctrl+K)"));
    search_->setCursor(Qt::PointingHandCursor);
    search_->setMinimumWidth(210);
    connect(search_, &QToolButton::clicked, this, &HeaderBar::searchRequested);

    theme_ = new QToolButton(this);
    theme_->setObjectName(QStringLiteral("themeQuickSwitch"));
    theme_->setIcon(fosIcon(QStringLiteral("theme")));
    theme_->setToolTip(tr("Switch between the light and the dark theme (the arrow offers every theme)"));
    theme_->setPopupMode(QToolButton::MenuButtonPopup);
    theme_->setAutoRaise(true);

    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(6, 3, 8, 3);
    row->setSpacing(6);
    row->addWidget(menus_, 0, Qt::AlignVCenter);
    row->addStretch(1);
    row->addWidget(search_, 0, Qt::AlignVCenter);
    row->addWidget(theme_, 0, Qt::AlignVCenter);

    // The centre pill floats above the row, centred on the window (placePill).
    pill_ = new QWidget(this);
    pill_->setObjectName(QStringLiteral("headerPill"));
    pill_->setAttribute(Qt::WA_StyledBackground);
    app_ = new QLabel(QStringLiteral("FurnitureOS"), pill_);
    app_->setObjectName(QStringLiteral("headerAppName"));
    auto* slash = new QLabel(QStringLiteral("/"), pill_);
    slash->setObjectName(QStringLiteral("headerSlash"));
    project_ = new QLabel(pill_);
    project_->setObjectName(QStringLiteral("headerProjectName"));
    dirty_ = new QLabel(QString::fromUtf8("•"), pill_);
    dirty_->setObjectName(QStringLiteral("headerModified"));
    dirty_->setToolTip(tr("Unsaved changes"));
    dirty_->setVisible(false);
    version_ = new QLabel(pill_);
    version_->setObjectName(QStringLiteral("headerVersion"));
    auto* pillRow = new QHBoxLayout(pill_);
    pillRow->setContentsMargins(14, 2, 6, 2);
    pillRow->setSpacing(6);
    pillRow->addWidget(app_);
    pillRow->addWidget(slash);
    pillRow->addWidget(project_);
    pillRow->addWidget(dirty_);
    pillRow->addSpacing(4);
    pillRow->addWidget(version_);

    restyle();
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, &HeaderBar::restyle);
}

void HeaderBar::setMenus(const QList<QAction*>& menuActions) {
    for (QAction* a : menus_->actions()) menus_->removeAction(a);
    menus_->addActions(menuActions);
    menus_->updateGeometry();
    QTimer::singleShot(0, this, &HeaderBar::placePill);
}

void HeaderBar::setProject(const QString& name, bool dirty) {
    projectName_ = name;
    project_->setText(project_->fontMetrics().elidedText(name, Qt::ElideMiddle, kMaxProjectNameWidth));
    project_->setToolTip(name);
    dirty_->setVisible(dirty);
    placePill();
}

void HeaderBar::setVersion(const QString& version) {
    version_->setText(version);
    version_->setVisible(!version.isEmpty());
    placePill();
}

QString HeaderBar::pillText() const {
    QString text = QStringLiteral("FurnitureOS / ") + projectName_;
    if (dirty_->isVisibleTo(pill_)) text += QString::fromUtf8(" •");
    if (!version_->text().isEmpty()) text += QStringLiteral("  ") + version_->text();
    return text;
}

void HeaderBar::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    placePill();
}

void HeaderBar::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    placePill();
}

bool HeaderBar::event(QEvent* event) {
    const bool done = QWidget::event(event);
    if (event->type() == QEvent::LayoutRequest) placePill();
    return done;
}

void HeaderBar::placePill() {
    pill_->adjustSize();
    const QSize hint = pill_->sizeHint();
    // Between the menus and the search box; centred on the window when there is room.
    const int left = menus_->geometry().left() + menus_->sizeHint().width() + 16;
    const int right = search_->geometry().left() - 16;
    const int w = std::min(hint.width(), std::max(0, right - left));
    const int x = std::clamp((width() - w) / 2, left, std::max(left, right - w));
    pill_->setGeometry(x, (height() - hint.height()) / 2, w, hint.height());
    pill_->setVisible(w >= 120);
    pill_->raise();
}

void HeaderBar::restyle() {
    const ThemeColors& c = ThemeManager::instance().colors();
    const bool dark = isDarkTheme(c);
    const QColor bar = dark ? mixColors(c.window, QColor(0, 0, 0), 0.28) : mixColors(c.window, QColor(255, 255, 255), 0.6);
    const QColor line = mixColors(bar, c.text, dark ? 0.16 : 0.13);
    const QColor hover = mixColors(bar, c.text, 0.1);
    const QColor pill = mixColors(bar, c.text, dark ? 0.08 : 0.05);
    const QColor field = dark ? mixColors(c.base, QColor(0, 0, 0), 0.1) : c.base;
    const QColor muted = mutedTextColor(c);
    const QColor tag = mixColors(c.highlight, bar, dark ? 0.62 : 0.82);
    const QColor tagText = dark ? mixColors(c.text, c.highlight, 0.15) : mixColors(c.highlight, c.text, 0.35);
    const QColor modified = warningTextColor(c);
    setStyleSheet(QStringLiteral(
                      "#headerBar { background: %1; border-bottom: 1px solid %2; }"
                      "#headerMenus { background: transparent; border: none; color: %3; }"
                      "#headerMenus::item { background: transparent; padding: 4px 9px; border-radius: 5px; }"
                      "#headerMenus::item:selected, #headerMenus::item:pressed { background: %4; }"
                      "#headerPill { background: %5; border: 1px solid %2; border-radius: 13px; }"
                      "#headerAppName { color: %3; font-weight: 600; }"
                      "#headerSlash { color: %6; }"
                      "#headerProjectName { color: %3; }"
                      "#headerModified { color: %9; font-weight: bold; }"
                      "#headerVersion { background: %7; color: %8; border-radius: 7px; padding: 1px 7px; }"
                      "#commandSearchButton { background: %10; color: %6; border: 1px solid %2; border-radius: 6px;"
                      " padding: 3px 10px 3px 6px; text-align: left; }"
                      "#commandSearchButton:hover { border-color: %11; }"
                      "#themeQuickSwitch { border: none; border-radius: 5px; padding: 2px 16px 2px 4px; }"
                      "#themeQuickSwitch:hover { background: %4; }"
                      "#themeQuickSwitch::menu-button { border: none; width: 14px; }")
                      .arg(bar.name(), line.name(), c.text.name(), hover.name(), pill.name(), muted.name(), tag.name(),
                           tagText.name(), modified.name())
                      .arg(field.name(), c.highlight.name()));
    // A smaller font for the version tag.
    if (font().pointSizeF() > 0) {
        QFont small = font();
        small.setPointSizeF(std::max(6.0, font().pointSizeF() * 0.82));
        version_->setFont(small);
    }
    placePill();
}

} // namespace fos::app::gui
