// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Project > Room…: numbers of the project's room (project::RoomSettings): size, wall thickness,
/// optional polygon outline (one "x, y" corner per line), ceiling, skirting, floor and wall
/// finishes, hidden walls and the list of windows / doors. OK is enabled while
/// project::checkRoomSettings accepts the values; the refusal is shown otherwise.
/// OpeningDialog is the form of one window or door with typed numbers (offset along the wall,
/// width, height, sill).
#include "fos/project/project.hpp"

#include <QDialog>

#include <optional>

class QCheckBox;
class QDialogButtonBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;

namespace fos::app::gui {

/// Colour picker button: shows the colour (or "Default"), click chooses, a second button resets.
class ColorField : public QWidget {
    Q_OBJECT
public:
    explicit ColorField(QWidget* parent = nullptr);
    void setColor(std::optional<domain::Color> color);
    std::optional<domain::Color> color() const noexcept { return color_; }
signals:
    void changed();

private:
    void refresh();
    std::optional<domain::Color> color_;
    QPushButton *pick_, *reset_;
};

class OpeningDialog : public QDialog {
    Q_OBJECT
public:
    /// `opening` is the starting value (kind and id are fixed; the wall can be changed).
    OpeningDialog(const project::RoomOpening& opening, const project::RoomSettings& room, QWidget* parent = nullptr);
    project::RoomOpening opening() const;

private:
    project::RoomOpening base_;
    QDoubleSpinBox *offset_, *width_, *height_, *sill_;
    QSpinBox* wall_;
};

class RoomDialog : public QDialog {
    Q_OBJECT
public:
    /// `room` = the project's room, or nullopt for a project without one (defaults 4000 x 3000 x 2500).
    explicit RoomDialog(const std::optional<project::RoomSettings>& room, QWidget* parent = nullptr);

    /// The room built from the form (outline text parsed; unparsable text keeps the last valid one).
    project::RoomSettings room() const;
    /// True when "Remove room" was pressed (the dialog was accepted to remove the room).
    bool removeRequested() const noexcept { return remove_; }
    /// Message of the current refusal, empty when the values are valid (tests).
    QString problem() const;

private:
    void revalidate();
    void rebuildWalls();
    void rebuildOpenings();
    void addOpening(project::RoomOpening::Kind kind);
    void editOpening();
    std::optional<std::vector<geometry::Vec2>> parseOutline(QString* error = nullptr) const;

    project::RoomSettings state_;  ///< Openings and ids live here; the other fields are read from the widgets.
    bool remove_ = false;
    QDoubleSpinBox *width_, *depth_, *height_, *wall_, *x_, *y_, *skirting_;
    QPlainTextEdit* outline_;
    QCheckBox* ceiling_;
    ColorField *floorColor_, *wallColor_;
    QLineEdit *floorName_, *wallName_;
    QListWidget *walls_, *openings_;
    QPushButton *editOpening_, *removeOpening_;
    QLabel* error_;
    QDialogButtonBox* buttons_;
};

} // namespace fos::app::gui
