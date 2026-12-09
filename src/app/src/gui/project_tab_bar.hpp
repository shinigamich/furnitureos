// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// The project tabs of ShellWindow, painted in a modern editor / browser style: flat tabs on
/// the chrome colour, the active tab on the content surface colour and joined to the content
/// below, inactive tabs with muted text, a modified dot, a close "×" shown only on the active
/// and the hovered tab, middle-click closes, drag to reorder, elided names (the full name is
/// in the tooltip), scroll buttons only when the tabs overflow. ProjectTabStrip puts the bar
/// and the "+" (new project) button right after the last tab on one chrome-coloured row.
#include <QTabBar>
#include <QWidget>

class QAbstractButton;

namespace fos::app::gui {

class ProjectTabBar : public QTabBar {
    Q_OBJECT
public:
    explicit ProjectTabBar(QWidget* parent = nullptr);

    /// The tab shows a modified dot (and its close glyph only on hover).
    void setTabModified(int index, bool modified);
    bool isTabModified(int index) const;
    /// Rectangle of the close glyph of a tab (tab-bar coordinates); empty when it is not
    /// shown (inactive tab not under the mouse).
    QRect closeRect(int index) const;
    /// The tab currently being dragged to a new place, -1 when none.
    int draggedTab() const noexcept { return dragIndex_; }

    QSize tabSizeHint(int index) const override;
    QSize minimumTabSizeHint(int index) const override;
    /// Never wider than sizeHint() (QTabBar's minimum reserves room for the scroll buttons
    /// even when one short tab needs none).
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void tabInserted(int index) override;
    void tabRemoved(int index) override;

private:
    QRect closeRectFor(const QRect& tab) const;
    bool showsClose(int index) const;
    void paintTab(QPainter& p, int index, const QRect& rect) const;
    void setHover(int index, bool overClose);
    void dragTo(int x);

    int hoverIndex_ = -1;
    bool hoverClose_ = false;
    int pressClose_ = -1;  ///< tab whose close glyph got the press
    int pressIndex_ = -1;  ///< tab pressed with the left button (drag candidate)
    QPoint pressPos_;
    int grabDx_ = 0;       ///< press x minus the pressed tab's left edge
    int dragIndex_ = -1;
    int dragX_ = 0;        ///< left edge of the dragged tab while dragging
    QList<bool> modified_; ///< per tab, in tab order (kept in step by tabInserted / tabRemoved / tabMoved)
};

/// The row of project tabs: the tab bar, the "+" button right after the last tab and the
/// remaining empty chrome (with the custom title bar it is part of the window's drag area).
class ProjectTabStrip : public QWidget {
    Q_OBJECT
public:
    explicit ProjectTabStrip(QWidget* parent = nullptr);

    ProjectTabBar* tabBar() const noexcept { return bar_; }
    QAbstractButton* newTabButton() const noexcept { return plus_; }
    /// True when `pos` (strip coordinates) is empty chrome: not on a tab, a button or a
    /// scroll arrow.
    bool isEmptyArea(QPoint pos) const;

signals:
    void newTabRequested();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    ProjectTabBar* bar_ = nullptr;
    QAbstractButton* plus_ = nullptr;
};

} // namespace fos::app::gui
