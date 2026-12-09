// SPDX-License-Identifier: AGPL-3.0-only
// Win32 side of the custom title bar (window_frame.hpp). Compiled on Windows only.
#include <QtGlobal>

#ifdef Q_OS_WIN

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>

#include "header_widgets.hpp"
#include "window_frame.hpp"

#include <QWidget>

#include <cmath>

namespace fos::app::gui {

namespace {

constexpr WPARAM kMaxButton = HTMAXBUTTON;

HWND hwndOf(const QWidget* w) { return reinterpret_cast<HWND>(w->winId()); }

/// Thickness of the invisible resize border (device px) at the window's DPI.
int frameThickness(HWND hwnd, bool vertical) {
    const UINT dpi = GetDpiForWindow(hwnd);
    return GetSystemMetricsForDpi(vertical ? SM_CYSIZEFRAME : SM_CXSIZEFRAME, dpi) +
           GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
}

LRESULT toHitTestCode(FrameHit hit) {
    switch (hit) {
    case FrameHit::Client: return HTCLIENT;
    case FrameHit::Caption: return HTCAPTION;
    case FrameHit::MaximizeButton: return HTMAXBUTTON;
    case FrameHit::Left: return HTLEFT;
    case FrameHit::Right: return HTRIGHT;
    case FrameHit::Top: return HTTOP;
    case FrameHit::Bottom: return HTBOTTOM;
    case FrameHit::TopLeft: return HTTOPLEFT;
    case FrameHit::TopRight: return HTTOPRIGHT;
    case FrameHit::BottomLeft: return HTBOTTOMLEFT;
    case FrameHit::BottomRight: return HTBOTTOMRIGHT;
    }
    return HTCLIENT;
}

} // namespace

NativeFrame::NativeFrame(QWidget* window, WindowButton* maximizeButton, HitTest hitTest)
    : window_(window), maximize_(maximizeButton), hitTest_(std::move(hitTest)) {}

void NativeFrame::apply() {
    const HWND hwnd = hwndOf(window_);
    // Qt::FramelessWindowHint removed these; they give back snapping, the shadow, the
    // minimise / maximise animations and the system menu. WM_NCCALCSIZE hides their frame.
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    SetWindowLongPtrW(hwnd, GWL_STYLE, style | WS_THICKFRAME | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
    // One pixel of DWM frame inside the client area keeps the system shadow and the rounded
    // corners of Windows 11.
    const MARGINS shadow{0, 0, 1, 0};
    DwmExtendFrameIntoClientArea(hwnd, &shadow);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE);
}

QMargins NativeFrame::maximizedMargins() const {
    const HWND hwnd = hwndOf(window_);
    const qreal dpr = window_->devicePixelRatioF();
    const int x = static_cast<int>(std::lround(frameThickness(hwnd, false) / dpr));
    const int y = static_cast<int>(std::lround(frameThickness(hwnd, true) / dpr));
    return {x, y, x, y};
}

void NativeFrame::setMaximizeState(bool hovered, bool pressed) {
    if (maximize_) maximize_->setExternalState(hovered, pressed);
}

bool NativeFrame::handle(void* message, qintptr* result) {
    const MSG* msg = static_cast<const MSG*>(message);
    const HWND hwnd = msg->hwnd;
    switch (msg->message) {
    case WM_NCCALCSIZE:
        // The whole window is client area: no caption, no visible border. (A maximised
        // window's overhang is compensated by contents margins, see maximizedMargins.)
        *result = 0;
        return true;
    case WM_NCHITTEST: {
        POINT pt{GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam)};
        ScreenToClient(hwnd, &pt);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        FrameHit hit = resizeBorderHit(QSize(rc.right - rc.left, rc.bottom - rc.top), QPoint(pt.x, pt.y),
                                       frameThickness(hwnd, false), IsZoomed(hwnd) != FALSE);
        if (hit == FrameHit::Client) {
            const qreal dpr = window_->devicePixelRatioF();
            hit = hitTest_(QPoint(static_cast<int>(std::floor(pt.x / dpr)), static_cast<int>(std::floor(pt.y / dpr))));
        }
        *result = toHitTestCode(hit);
        return true;
    }
    // While the pointer is over the maximise button Windows reports it in non-client
    // messages; the button gets its hover / pressed look and the click from here.
    case WM_NCMOUSEMOVE:
        if (msg->wParam == kMaxButton) {
            if (!trackingLeave_) {
                TRACKMOUSEEVENT track{};
                track.cbSize = static_cast<DWORD>(sizeof(TRACKMOUSEEVENT));
                track.dwFlags = TME_LEAVE | TME_NONCLIENT;
                track.hwndTrack = hwnd;
                trackingLeave_ = TrackMouseEvent(&track) != FALSE;
            }
            setMaximizeState(true, maxPressed_);
        } else {
            maxPressed_ = false;
            setMaximizeState(false, false);
        }
        return false;
    case WM_NCMOUSELEAVE:
        trackingLeave_ = false;
        maxPressed_ = false;
        setMaximizeState(false, false);
        return false;
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONDBLCLK:
        if (msg->wParam != kMaxButton) return false;
        maxPressed_ = true;
        setMaximizeState(true, true);
        *result = 0; // not DefWindowProc: it would draw and track a classic caption button
        return true;
    case WM_NCLBUTTONUP:
        if (msg->wParam != kMaxButton) return false;
        if (maxPressed_ && maximize_) maximize_->click();
        maxPressed_ = false;
        setMaximizeState(true, false);
        *result = 0;
        return true;
    default: return false;
    }
}

} // namespace fos::app::gui

#endif // Q_OS_WIN
