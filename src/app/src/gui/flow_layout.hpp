// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Flow layout for workspace control bars: items are laid out left to right and wrap onto the
/// next row when the width runs out, so a bar of controls (long translated captions included)
/// never forces the main window wider than the screen.
#include <QLayout>
#include <QList>

#include <initializer_list>

class QLabel;

namespace fos::app::gui {

class FlowLayout : public QLayout {
public:
    explicit FlowLayout(QWidget* parent = nullptr, int spacing = 6);
    ~FlowLayout() override;

    void addItem(QLayoutItem* item) override;
    int count() const override;
    QLayoutItem* itemAt(int index) const override;
    QLayoutItem* takeAt(int index) override;
    Qt::Orientations expandingDirections() const override;
    bool hasHeightForWidth() const override;
    int heightForWidth(int width) const override;
    QSize minimumSize() const override;
    QSize sizeHint() const override;
    void setGeometry(const QRect& rect) override;

private:
    /// Lays the items out in `rect` (only measures when `apply` is false); returns the height.
    int doLayout(const QRect& rect, bool apply) const;
    QList<QLayoutItem*> items_;
};

/// A group kept together in a flow: the widgets side by side, an optional leading caption.
QWidget* flowGroup(QWidget* parent, const QString& caption, std::initializer_list<QWidget*> widgets);

} // namespace fos::app::gui
