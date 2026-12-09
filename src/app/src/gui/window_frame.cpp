// SPDX-License-Identifier: AGPL-3.0-only
#include "window_frame.hpp"

namespace fos::app::gui {

FrameHit resizeBorderHit(QSize size, QPoint pos, int border, bool maximized) {
    if (maximized || border <= 0) return FrameHit::Client;
    const int x = pos.x(), y = pos.y(), w = size.width(), h = size.height();
    if (x < 0 || y < 0 || x >= w || y >= h) return FrameHit::Client;
    const bool left = x < border, right = x >= w - border;
    const bool top = y < border, bottom = y >= h - border;
    if (top && left) return FrameHit::TopLeft;
    if (top && right) return FrameHit::TopRight;
    if (bottom && left) return FrameHit::BottomLeft;
    if (bottom && right) return FrameHit::BottomRight;
    if (left) return FrameHit::Left;
    if (right) return FrameHit::Right;
    if (top) return FrameHit::Top;
    if (bottom) return FrameHit::Bottom;
    return FrameHit::Client;
}

bool customTitleBarAvailable() {
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

bool useCustomTitleBar(bool systemTitleBarChosen) { return customTitleBarAvailable() && !systemTitleBarChosen; }

} // namespace fos::app::gui
