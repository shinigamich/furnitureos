// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Custom title bar support: the header row of ShellWindow replaces the system title bar on
/// Windows (unless Preferences ▸ Appearance ▸ "Use the system title bar" is set). The window
/// keeps its native behaviour there: resize borders, Aero Snap and Snap Layouts, the DWM
/// shadow, minimise / maximise animations and the system menu. Linux and macOS keep the
/// native frame; the same header row is shown below it, without window buttons.
///
/// The hit-test rules (which part of the window a point is over) are platform independent and
/// tested on every platform; only NativeFrame (Win32 messages) is Windows-only.
#include <QMargins>
#include <QPoint>
#include <QSize>

#include <functional>

class QWidget;

namespace fos::app::gui {

class WindowButton;

/// The part of a window under a point, as the window manager needs it.
enum class FrameHit {
    Client,         ///< ordinary content: the widget there gets the mouse
    Caption,        ///< drag area of the title bar (move, double-click maximises, system menu)
    MaximizeButton, ///< the maximise button (Windows 11 shows Snap Layouts while hovering it)
    Left,
    Right,
    Top,
    Bottom,
    TopLeft,
    TopRight,
    BottomLeft,
    BottomRight,
};

/// Resize-border part of a window of `size` at `pos` (window coordinates, same units as
/// `size`), with borders `border` thick inside the window; Client inside the borders and for a
/// maximised window (which has no resize border). Corners take precedence over edges; points
/// outside the window give Client.
FrameHit resizeBorderHit(QSize size, QPoint pos, int border, bool maximized);

/// True on platforms where the custom title bar is implemented (Windows).
bool customTitleBarAvailable();
/// Whether the window uses the custom title bar: available and the system title bar was not
/// chosen in Preferences.
bool useCustomTitleBar(bool systemTitleBarChosen);

#ifdef Q_OS_WIN
/// Win32 side of the custom title bar for one top-level window: removes the caption and the
/// visible frame (WM_NCCALCSIZE) while keeping WS_THICKFRAME / WS_CAPTION styles so Windows
/// keeps snapping, animations and the shadow (DwmExtendFrameIntoClientArea), answers
/// WM_NCHITTEST with resize borders, caption and the maximise button, and feeds the
/// maximise button the non-client mouse messages Windows sends while it reports
/// HTMAXBUTTON. Call apply() after every (re)creation of the native window and forward
/// nativeEvent() messages to handle().
class NativeFrame {
public:
    /// Hit test of a point in logical window coordinates (inside the resize borders).
    using HitTest = std::function<FrameHit(QPoint)>;
    NativeFrame(QWidget* window, WindowButton* maximizeButton, HitTest hitTest);

    /// Styles and DWM frame of the current native window.
    void apply();
    /// One native message; true when it was handled (then `*result` is the answer).
    bool handle(void* message, qintptr* result);
    /// Contents margins a maximised window needs (logical px): Windows places a maximised
    /// window's frame outside the monitor, and the frame is client area here.
    QMargins maximizedMargins() const;

private:
    void setMaximizeState(bool hovered, bool pressed);

    QWidget* window_;
    WindowButton* maximize_;
    HitTest hitTest_;
    bool maxPressed_ = false;
    bool trackingLeave_ = false;
};
#endif

} // namespace fos::app::gui
