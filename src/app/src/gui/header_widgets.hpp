// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Small custom-painted widgets of the window chrome (the header row of header_bar.hpp and
/// the project tab strip of project_tab_bar.hpp) and the colours they share. They paint
/// themselves from ThemeManager's tokens instead of the application style sheet, so the
/// chrome looks the same with every style and follows live theme changes.
#include <QAbstractButton>
#include <QColor>
#include <QIcon>

namespace fos::app::gui {

/// Colours of the window chrome, derived from themeTokens() of the current theme.
struct ChromeColors {
    QColor chrome;   ///< header row and tab strip (the lowest surface)
    QColor surface;  ///< content below the chrome (toolbars); the active tab joins it
    QColor line;     ///< 1 px separators on the chrome
    QColor hover;    ///< hover background of flat buttons and tabs on the chrome
    QColor pressed;  ///< pressed background of flat buttons on the chrome
    QColor text;     ///< primary text
    QColor muted;    ///< secondary text (inactive tabs, breadcrumb, hints)
    QColor accent;   ///< accent (focus, active marks)
    QColor field;    ///< the search box
    QColor fieldBorder;
    QColor tag;      ///< background of the small version tag and key hints
    int radius = 6;  ///< corner radius of buttons and fields on the chrome (px)
};

/// The chrome colours of the theme ThemeManager currently shows.
ChromeColors chromeColors();

/// A flat square icon button of the chrome (theme switch, "+" new tab): no frame, a rounded
/// hover background.
class ChromeIconButton : public QAbstractButton {
    Q_OBJECT
public:
    explicit ChromeIconButton(const QString& iconName, QWidget* parent = nullptr);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    QString iconName_;
    bool hovered_ = false;
};

/// The command search box of the header: a rounded subtle field showing a search icon, the
/// placeholder text and the shortcut hint ("Ctrl+K") on the right. Clicking it opens the
/// command palette (it is a button, not a text field).
class SearchBox : public QAbstractButton {
    Q_OBJECT
public:
    explicit SearchBox(QWidget* parent = nullptr);
    /// The shortcut shown in the hint box (native text, e.g. "Ctrl+K").
    void setShortcutHint(const QString& hint);
    QString shortcutHint() const { return hint_; }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    QString hint_;
    bool hovered_ = false;
};

/// One of the window buttons of the custom title bar (minimise, maximise / restore, close),
/// 46 px wide and as tall as the header, drawn as thin glyphs. Close turns red only under
/// the mouse. The native frame helper (window_frame.hpp) reports hover and press of the
/// maximise button itself, because Windows sends those as non-client messages while the
/// pointer is over it (Snap Layouts).
class WindowButton : public QAbstractButton {
    Q_OBJECT
public:
    enum class Kind { Minimize, Maximize, Close };
    WindowButton(Kind kind, QWidget* parent = nullptr);

    Kind kind() const noexcept { return kind_; }
    /// Maximise button: shows the "restore" glyph while the window is maximised.
    void setRestoreGlyph(bool restore);
    bool restoreGlyph() const noexcept { return restore_; }
    /// Hover / pressed state reported by the native frame (non-client mouse messages).
    void setExternalState(bool hovered, bool pressed);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    Kind kind_;
    bool restore_ = false;
    bool hovered_ = false;
    bool externalHover_ = false;
    bool externalDown_ = false;
};

} // namespace fos::app::gui
