// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// The application's single header row above the project tabs (ShellWindow): the menus of
/// the active project on the left, a centred pill "FurnitureOS / <project> •" with the version
/// in a small tag, and on the right the command search (Ctrl+K) and the theme quick switch.
/// Colours follow ThemeManager (light, dark and custom themes, live changes).
#include <QWidget>

class QLabel;
class QMenuBar;
class QToolButton;

namespace fos::app::gui {

class HeaderBar : public QWidget {
    Q_OBJECT
public:
    explicit HeaderBar(QWidget* parent = nullptr);

    /// Shows these menus (top-level menu actions of the active project tab), replacing the
    /// previous ones; the actions stay owned by their menus.
    void setMenus(const QList<QAction*>& menuActions);
    /// Project name and modified state in the centre pill.
    void setProject(const QString& name, bool dirty);
    /// Version text of the tag (QCoreApplication::applicationVersion); hidden when empty.
    void setVersion(const QString& version);

    QMenuBar* menuBar() const noexcept { return menus_; }
    QToolButton* searchButton() const noexcept { return search_; }
    QToolButton* themeButton() const noexcept { return theme_; }
    /// The centre pill's texts, for tests: "FurnitureOS / <name>", the version, the marker.
    QString pillText() const;

signals:
    /// The search box was clicked (the shell opens the command search).
    void searchRequested();

protected:
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    bool event(QEvent* event) override;

private:
    void restyle();
    void placePill();

    QMenuBar* menus_ = nullptr;
    QWidget* pill_ = nullptr;
    QLabel* app_ = nullptr;
    QLabel* project_ = nullptr;
    QLabel* dirty_ = nullptr;
    QLabel* version_ = nullptr;
    QToolButton* search_ = nullptr;
    QToolButton* theme_ = nullptr;
    QString projectName_;
};

} // namespace fos::app::gui
