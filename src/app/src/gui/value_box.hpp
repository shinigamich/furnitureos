// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// On-canvas value box of the 3D tools (SketchUp-style measurements box): a small floating
/// input painted next to the cursor in the 3D view, showing every field of the tool's
/// fos::app::ValueFields ("Size  X [600.0]  Y [400.0] mm"). The live value is shown greyed while
/// nothing is typed; the active field is framed and shows the typed text with a caret.
/// Keys are routed by the tool (ModelingTool::feedEntry): characters, Backspace, Tab /
/// Shift+Tab between fields, Enter commits, Esc cancels. Painting only; no focus is taken, so
/// the tool keys (axis letters, Esc) keep working.
#include "fos/app/tools3d_entry.hpp"

#include <QPointF>
#include <QRectF>
#include <QString>

class QPainter;
class QPalette;

namespace fos::app::gui {

/// Text of field `index` as shown: the typed text, else the live value with one decimal.
QString valueFieldText(const ValueField& field);
/// One line summary ("Size: X 600.0, Y 400.0 mm") for the status bar / accessibility.
QString valueBoxSummary(const QString& caption, const ValueFields& fields);

/// Paints the box with its top-left near `anchor` (logical pixels; offset below-right of the
/// cursor and kept inside `bounds`). Colours come from `palette` (theme). Returns the box rect.
QRectF paintValueBox(QPainter& p, const QPalette& palette, QRectF bounds, QPointF anchor, const QString& caption,
                     const ValueFields& fields);

} // namespace fos::app::gui
