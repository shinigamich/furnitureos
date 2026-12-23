// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Small option widgets of the Projections toolbar: the options bar of the Fill opening tool
/// (orientation, number of panels, front / back setback, side clearance; remembered for the
/// application session through ProjectionController::fillOptions), the options bar of the machining
/// tools and Opening rectangle (ProjectionController::toolValues) and the object snap menu
/// (master switch, F3, and one check per snap kind).
#include <QWidget>

class QAction;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QMenu;
class QSpinBox;

namespace fos::app::gui {

class ProjectionController;
enum class ProjectionTool;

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

/// Values of the Hole, Hole row, Groove, Pocket, Opening rectangle and Copy machining to tools: only the fields of
/// the active tool are shown. Written to the controller on every change.
class ProjectionMachiningOptionsBar : public QWidget {
    Q_OBJECT
public:
    explicit ProjectionMachiningOptionsBar(ProjectionController& controller, QWidget* parent = nullptr);
    /// True for the tools that have values here.
    static bool hasOptions(ProjectionTool tool);
    /// Shows the fields and the controller's values of its active tool.
    void reload();

    QDoubleSpinBox* diameter() const noexcept { return diameter_; }
    QDoubleSpinBox* width() const noexcept { return width_; }
    QDoubleSpinBox* depth() const noexcept { return depth_; }
    QCheckBox* through() const noexcept { return through_; }
    QCheckBox* centred() const noexcept { return centred_; }
    QSpinBox* count() const noexcept { return count_; }
    QDoubleSpinBox* pitch() const noexcept { return pitch_; }
    QCheckBox* fullLength() const noexcept { return fullLength_; }
    QDoubleSpinBox* cornerRadius() const noexcept { return radius_; }
    QCheckBox* copyMirrored() const noexcept { return copyMirrored_; }

private:
    void store();

    ProjectionController& controller_;
    QLabel *diameterLabel_ = nullptr, *widthLabel_ = nullptr, *depthLabel_ = nullptr, *countLabel_ = nullptr,
           *pitchLabel_ = nullptr, *radiusLabel_ = nullptr, *unitLabel_ = nullptr;
    QDoubleSpinBox *diameter_ = nullptr, *width_ = nullptr, *depth_ = nullptr, *pitch_ = nullptr, *radius_ = nullptr;
    QCheckBox *through_ = nullptr, *centred_ = nullptr, *fullLength_ = nullptr, *copyMirrored_ = nullptr;
    QSpinBox* count_ = nullptr;
    bool loading_ = false;
};

/// The object snap menu: `toggle` (checkable, F3) first, then a checkable action per snap kind
/// (object names "actionOsnap_<Kind>"), kept in sync with the controller.
QMenu* makeOsnapMenu(ProjectionController& controller, QAction* toggle, QWidget* parent);

} // namespace fos::app::gui
