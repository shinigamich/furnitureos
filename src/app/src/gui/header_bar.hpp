// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// The application's single top row (ShellWindow), 38 px, flat: the app logo and the menus of
/// the active project on the left, a quiet centred breadcrumb "FurnitureOS / <project> •" with
/// the version in a small muted tag, the command search box (Ctrl+K) and the theme switch on
/// the right, and — when the window uses the custom title bar (window_frame.hpp) — the
/// minimise, maximise / restore and close buttons at the far right. The empty parts of the
/// row are the window's caption (drag area) then. Colours follow ThemeManager.
#include "window_frame.hpp"

#include <QWidget>

class QAbstractButton;
class QLabel;
class QMenuBar;

namespace fos::app::gui {

class WindowButton;

class HeaderBar : public QWidget {
    Q_OBJECT
public:
    explicit HeaderBar(QWidget* parent = nullptr);

    /// Shows these menus (top-level menu actions of the active project tab), replacing the
    /// previous ones; the actions stay owned by their menus.
    void setMenus(const QList<QAction*>& menuActions);
    /// Project name and modified state in the centre breadcrumb.
    void setProject(const QString& name, bool dirty);
    /// Version text of the tag (QCoreApplication::applicationVersion); hidden when empty.
    void setVersion(const QString& version);
    /// Shows the window buttons (custom title bar); hidden by default.
    void setWindowButtonsVisible(bool visible);
    bool windowButtonsVisible() const noexcept { return windowButtons_; }
    /// The maximise button shows "restore" while the window is maximised.
    void setMaximized(bool maximized);

    QMenuBar* menuBar() const noexcept { return menus_; }
    QAbstractButton* searchButton() const noexcept;
    QAbstractButton* themeButton() const noexcept;
    WindowButton* minimizeButton() const noexcept { return minimize_; }
    WindowButton* maximizeButton() const noexcept { return maximize_; }
    WindowButton* closeButton() const noexcept { return close_; }
    /// The breadcrumb's texts, for tests: "FurnitureOS / <name>", " •" when modified, the version.
    QString pillText() const;

    /// What a point of this row (header coordinates) is for the window frame: the maximise
    /// button, an interactive widget (Client: menus' items, search, buttons) or the caption
    /// (empty space, the logo, the breadcrumb).
    FrameHit hitTest(QPoint pos) const;

signals:
    /// The search box was clicked (the shell opens the command search).
    void searchRequested();
    void minimizeRequested();
    void maximizeToggleRequested();
    void closeRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    bool event(QEvent* event) override;

private:
    void restyle();
    void placeBreadcrumb();

    QLabel* logo_ = nullptr;
    QMenuBar* menus_ = nullptr;
    QWidget* crumb_ = nullptr;
    QLabel* app_ = nullptr;
    QLabel* slash_ = nullptr;
    QLabel* project_ = nullptr;
    QLabel* dirty_ = nullptr;
    QLabel* version_ = nullptr;
    QAbstractButton* search_ = nullptr;
    QAbstractButton* theme_ = nullptr;
    QWidget* buttonBox_ = nullptr;
    WindowButton* minimize_ = nullptr;
    WindowButton* maximize_ = nullptr;
    WindowButton* close_ = nullptr;
    QString projectName_;
    bool windowButtons_ = false;
};

} // namespace fos::app::gui
