// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// 2D preview of one face (A or B) of a panel with its operations (view-model
/// fos/app/panel_ops_rows.hpp panelPreview). User operations are drawn in the highlight colour,
/// generated ones in the text colour, operations on the opposite face dashed. A click reports the
/// face position (mm, face coordinates) under the cursor.
#include "fos/app/panel_ops_rows.hpp"

#include <QWidget>

namespace fos::app::gui {

class PanelFacePreview : public QWidget {
    Q_OBJECT
public:
    explicit PanelFacePreview(QWidget* parent = nullptr);

    void setPreview(PanelPreview preview);
    /// Operation drawn emphasised (domain operation id prefix, e.g. "<part>/op.user.u1"); empty = none.
    void setSelectedPrefix(std::string prefix);
    QSize sizeHint() const override { return {520, 320}; }

signals:
    /// Left click at face position `u`, `v` (mm; may lie outside the panel).
    void clickedAt(double u, double v);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;

private:
    PreviewMapping mapping() const;

    PanelPreview preview_;
    std::string selected_;
    QString cursorText_;
};

} // namespace fos::app::gui
