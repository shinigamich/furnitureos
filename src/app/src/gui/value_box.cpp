// SPDX-License-Identifier: AGPL-3.0-only
#include "value_box.hpp"

#include <QCoreApplication>
#include <QFontMetricsF>
#include <QPainter>
#include <QPalette>

#include <algorithm>

namespace fos::app::gui {

namespace {

QString unitOf(const ValueField& f) {
    if (f.kind == ValueKind::Count) return {};
    return f.kind == ValueKind::Angle ? QStringLiteral("°")
                                      : QCoreApplication::translate("fos::app::gui::ValueBox", "mm");
}

} // namespace

QString valueFieldText(const ValueField& field) {
    if (!field.typed.isEmpty()) return field.typed;
    return QString::number(field.live, 'f', field.kind == ValueKind::Count ? 0 : 1);
}

QString valueBoxSummary(const QString& caption, const ValueFields& fields) {
    QStringList parts;
    for (const auto& f : fields.fields())
        parts << (f.label.isEmpty() ? QString() : f.label + QLatin1Char(' ')) + valueFieldText(f) +
                     (unitOf(f).isEmpty() ? QString() : QLatin1Char(' ') + unitOf(f));
    return caption + QStringLiteral(": ") + parts.join(QStringLiteral(", "));
}

QRectF paintValueBox(QPainter& p, const QPalette& palette, QRectF bounds, QPointF anchor, const QString& caption,
                     const ValueFields& fields) {
    if (fields.size() == 0) return {};
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    QFont bold = p.font();
    bold.setBold(true);
    const QFontMetricsF fm(p.font());
    const QFontMetricsF fmBold(bold);
    const double pad = 6, gap = 8, cellPad = 4;
    const double h = fm.height() + 2 * cellPad;

    // Layout: caption, then per field "label [value] unit".
    struct Cell {
        QString label, value, unit;
        double labelW, valueW, unitW;
    };
    std::vector<Cell> cells;
    double width = pad + fmBold.horizontalAdvance(caption) + gap;
    for (std::size_t i = 0; i < fields.size(); ++i) {
        const ValueField& f = fields.field(i);
        Cell c{f.label, valueFieldText(f), unitOf(f), 0, 0, 0};
        if (i == fields.active() && !f.typed.isEmpty()) c.value += QLatin1Char('_');
        c.labelW = c.label.isEmpty() ? 0 : fm.horizontalAdvance(c.label) + 3;
        c.valueW = std::max(fm.horizontalAdvance(c.value), fm.horizontalAdvance(QStringLiteral("0000.0"))) + 2 * cellPad;
        c.unitW = fm.horizontalAdvance(c.unit) + 2;
        width += c.labelW + c.valueW + c.unitW + gap;
        cells.push_back(c);
    }
    width += pad - gap;
    QRectF box(anchor + QPointF(18, 22), QSizeF(width, h + 2 * 3));
    if (box.right() > bounds.right() - 4) box.moveRight(std::max(bounds.left() + 4, anchor.x() - 18));
    if (box.bottom() > bounds.bottom() - 4) box.moveBottom(anchor.y() - 12);
    if (box.top() < bounds.top() + 4) box.moveTop(bounds.top() + 4);
    if (box.left() < bounds.left() + 4) box.moveLeft(bounds.left() + 4);

    QColor bg = palette.color(QPalette::Base);
    bg.setAlpha(240);
    p.setPen(QPen(palette.color(QPalette::Highlight), 1));
    p.setBrush(bg);
    p.drawRoundedRect(box, 4, 4);

    const QColor text = palette.color(QPalette::Text);
    const QColor muted = palette.color(QPalette::Disabled, QPalette::Text);
    double x = box.left() + pad;
    const double top = box.top() + 3;
    p.setFont(bold);
    p.setPen(text);
    p.drawText(QRectF(x, top, fmBold.horizontalAdvance(caption), h), Qt::AlignVCenter, caption);
    x += fmBold.horizontalAdvance(caption) + gap;
    QFont normal = bold;
    normal.setBold(false);
    p.setFont(normal);
    for (std::size_t i = 0; i < cells.size(); ++i) {
        const Cell& c = cells[i];
        const bool active = i == fields.active();
        const bool typed = !fields.field(i).typed.isEmpty();
        if (c.labelW > 0) {
            p.setPen(text);
            p.drawText(QRectF(x, top, c.labelW, h), Qt::AlignVCenter, c.label);
            x += c.labelW;
        }
        const QRectF cell(x, top, c.valueW, h);
        p.setPen(QPen(active ? palette.color(QPalette::Highlight) : palette.color(QPalette::Mid), active ? 1.5 : 1));
        p.setBrush(palette.color(QPalette::Base));
        p.drawRoundedRect(cell, 2, 2);
        p.setPen(typed ? text : muted);
        p.drawText(cell.adjusted(cellPad, 0, -cellPad, 0), Qt::AlignVCenter | Qt::AlignRight, c.value);
        x += c.valueW;
        p.setPen(muted);
        p.drawText(QRectF(x + 2, top, c.unitW, h), Qt::AlignVCenter, c.unit);
        x += c.unitW + gap;
    }
    p.restore();
    return box;
}

} // namespace fos::app::gui
