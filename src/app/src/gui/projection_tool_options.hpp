// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Small option widgets of the Projections toolbar: the options bar of the Fill opening tool
/// (orientation, number of panels, front / back setback, side clearance; remembered for the
/// application session through ProjectionController::fillOptions) and the object snap menu
/// (master switch, F3, and one check per snap kind).
#include <QWidget>

class QAction;
class QComboBox;
class QDoubleSpinBox;
class QMenu;
class QSpinBox;

namespace fos::app::gui {

class ProjectionController;

/// Options of the Fill opening tool, written to the controller on every change.
class ProjectionFillOptionsBar : public QWidget {
    Q_OBJECT
public:
    explicit ProjectionFillOptionsBar(ProjectionController& controller, QWidget* parent = nullptr);
    /// Shows the controller's options (after another tab changed them).
    void reload();

    QComboBox* orientation() const noexcept { return orientation_; }
    QSpinBox* count() const noexcept { return count_; }
    QDoubleSpinBox* frontSetback() const noexcept { return front_; }
    QDoubleSpinBox* backSetback() const noexcept { return back_; }
    QDoubleSpinBox* sideClearance() const noexcept { return side_; }

private:
    void store();

    ProjectionController& controller_;
    QComboBox* orientation_ = nullptr;
    QSpinBox* count_ = nullptr;
    QDoubleSpinBox* front_ = nullptr;
    QDoubleSpinBox* back_ = nullptr;
    QDoubleSpinBox* side_ = nullptr;
    bool loading_ = false;
};

/// The object snap menu: `toggle` (checkable, F3) first, then a checkable action per snap kind
/// (object names "actionOsnap_<Kind>"), kept in sync with the controller.
QMenu* makeOsnapMenu(ProjectionController& controller, QAction* toggle, QWidget* parent);

} // namespace fos::app::gui
