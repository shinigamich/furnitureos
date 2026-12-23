// SPDX-License-Identifier: AGPL-3.0-only
#include "projection_tool_options.hpp"

#include "icons.hpp"
#include "projection_controller.hpp"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QSpinBox>

namespace fos::app::gui {

ProjectionFillOptionsBar::ProjectionFillOptionsBar(ProjectionController& controller, QWidget* parent)
    : QWidget(parent), controller_(controller) {
    setObjectName(QStringLiteral("projectionFillOptions"));
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(2, 0, 2, 0);
    row->setSpacing(3);
    auto label = [this, row](const QString& text) {
        auto* l = new QLabel(text, this);
        row->addWidget(l);
        return l;
    };
    auto length = [this, row](const char* name, const QString& tip) {
        auto* s = new QDoubleSpinBox(this);
        s->setObjectName(QString::fromLatin1(name));
        s->setRange(0, 2000);
        s->setDecimals(1);
        s->setSingleStep(1);
        s->setButtonSymbols(QAbstractSpinBox::NoButtons); // the bar must fit a 1366 px wide window
        s->setToolTip(tip);
        s->setAccelerated(true);
        row->addWidget(s);
        connect(s, &QDoubleSpinBox::valueChanged, this, &ProjectionFillOptionsBar::store);
        return s;
    };

    orientation_ = new QComboBox(this);
    orientation_->setObjectName(QStringLiteral("projectionFillOrientation"));
    orientation_->addItem(fosIcon(QStringLiteral("panel-horizontal")), tr("Shelves"),
                          static_cast<int>(FillOrientation::Horizontal));
    orientation_->addItem(fosIcon(QStringLiteral("panel-vertical")), tr("Partitions"),
                          static_cast<int>(FillOrientation::Vertical));
    orientation_->addItem(fosIcon(QStringLiteral("panel-frontal")), tr("Frontal (back / front)"),
                          static_cast<int>(FillOrientation::Frontal));
    orientation_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    orientation_->setMinimumContentsLength(5); // the longest name is cut in the bar, whole in the list
    orientation_->setToolTip(tr("Orientation of the new panels: horizontal shelves, vertical partitions or frontal "
                                "panels (backs, fronts)"));
    row->addWidget(orientation_);
    connect(orientation_, &QComboBox::currentIndexChanged, this, &ProjectionFillOptionsBar::store);

    label(tr("×"));
    count_ = new QSpinBox(this);
    count_->setObjectName(QStringLiteral("projectionFillCount"));
    count_->setRange(1, 200);
    count_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    count_->setToolTip(tr("Number of panels: n panels split the opening into n + 1 equal gaps"));
    row->addWidget(count_);
    connect(count_, &QSpinBox::valueChanged, this, &ProjectionFillOptionsBar::store);

    label(tr("front"));
    front_ = length("projectionFillFront", tr("Front setback: the panel starts this far behind the front of the opening"));
    label(tr("back"));
    back_ = length("projectionFillBack", tr("Back setback: the panel ends this far before the back of the opening"));
    label(tr("sides"));
    side_ = length("projectionFillSide", tr("Side clearance: shortens both ends of the panel"));
    label(tr("mm"));
    reload();
}

void ProjectionFillOptionsBar::reload() {
    loading_ = true;
    const FillOptions o = controller_.fillOptions();
    orientation_->setCurrentIndex(orientation_->findData(static_cast<int>(o.orientation)));
    count_->setValue(o.count);
    front_->setValue(o.frontSetback);
    back_->setValue(o.backSetback);
    side_->setValue(o.sideClearance);
    loading_ = false;
}

void ProjectionFillOptionsBar::store() {
    if (loading_) return;
    FillOptions o = controller_.fillOptions();
    o.orientation = static_cast<FillOrientation>(orientation_->currentData().toInt());
    o.count = count_->value();
    o.frontSetback = front_->value();
    o.backSetback = back_->value();
    o.sideClearance = side_->value();
    controller_.setFillOptions(o);
}

ProjectionMachiningOptionsBar::ProjectionMachiningOptionsBar(ProjectionController& controller, QWidget* parent)
    : QWidget(parent), controller_(controller) {
    setObjectName(QStringLiteral("projectionMachiningOptions"));
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(2, 0, 2, 0);
    row->setSpacing(3);
    auto label = [this, row](const QString& text) {
        auto* l = new QLabel(text, this);
        row->addWidget(l);
        return l;
    };
    auto length = [this, row](const char* name, double min, double max, const QString& tip) {
        auto* s = new QDoubleSpinBox(this);
        s->setObjectName(QString::fromLatin1(name));
        s->setRange(min, max);
        s->setDecimals(1);
        s->setSingleStep(1);
        s->setButtonSymbols(QAbstractSpinBox::NoButtons); // the bar must fit a 1366 px wide window
        s->setToolTip(tip);
        s->setAccelerated(true);
        row->addWidget(s);
        connect(s, &QDoubleSpinBox::valueChanged, this, &ProjectionMachiningOptionsBar::store);
        return s;
    };
    auto check = [this, row](const char* name, const QString& text, const QString& tip) {
        auto* b = new QCheckBox(text, this);
        b->setObjectName(QString::fromLatin1(name));
        b->setToolTip(tip);
        row->addWidget(b);
        connect(b, &QCheckBox::toggled, this, &ProjectionMachiningOptionsBar::store);
        return b;
    };
    diameterLabel_ = label(tr("Ø"));
    diameter_ = length("projectionHoleDiameter", 0.5, 200, tr("Hole diameter"));
    widthLabel_ = label(tr("width"));
    width_ = length("projectionGrooveWidth", 0.5, 200, tr("Groove width"));
    countLabel_ = label(tr("×"));
    count_ = new QSpinBox(this);
    count_->setObjectName(QStringLiteral("projectionHoleCount"));
    count_->setRange(1, 1000);
    count_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    count_->setToolTip(tr("Number of holes in the row"));
    row->addWidget(count_);
    connect(count_, &QSpinBox::valueChanged, this, &ProjectionMachiningOptionsBar::store);
    pitchLabel_ = label(tr("pitch"));
    pitch_ = length("projectionHolePitch", 0.5, 999, tr("Distance between the hole centres (32 mm system)"));
    radiusLabel_ = label(tr("radius"));
    radius_ = length("projectionCornerRadius", 0, 999, tr("Radius of the four corners (0 = square)"));
    depthLabel_ = label(tr("depth"));
    depth_ = length("projectionMachiningDepth", 0.1, 999, tr("Depth into the face or edge you look at"));
    unitLabel_ = label(tr("mm"));
    through_ = check("projectionMachiningThrough", tr("through"), tr("Through the whole material (the depth is not used)"));
    centred_ = check("projectionHoleCentred", tr("centred"),
                     tr("Drilling into a board edge: put the hole in the middle of the thickness"));
    fullLength_ = check("projectionGrooveFullLength", tr("full length"),
                        tr("The groove runs over the whole panel; the two points only give its line"));
    copyMirrored_ = check("projectionCopyMirrored", tr("mirrored"),
                          tr("The two panels are a mirrored pair, such as the left and the right side of a cabinet: the "
                             "machining of an inner face goes into the other inner face. Off: the same face and the same "
                             "distances from the lower left corner"));
    reload();
}

bool ProjectionMachiningOptionsBar::hasOptions(ProjectionTool tool) {
    return isMachiningTool(tool) || tool == ProjectionTool::OpeningRect || tool == ProjectionTool::CopyMachining;
}

void ProjectionMachiningOptionsBar::reload() {
    loading_ = true;
    const ProjectionTool t = controller_.tool();
    const ProjectionToolValues& v = controller_.toolValues();
    const bool row = t == ProjectionTool::HoleRow, hole = row || t == ProjectionTool::Hole;
    const bool groove = t == ProjectionTool::Groove, pocket = t == ProjectionTool::Pocket;
    const bool opening = t == ProjectionTool::OpeningRect, copy = t == ProjectionTool::CopyMachining;
    for (QWidget* w : {static_cast<QWidget*>(diameterLabel_), static_cast<QWidget*>(diameter_),
                       static_cast<QWidget*>(centred_)})
        w->setVisible(hole);
    for (QWidget* w : {static_cast<QWidget*>(countLabel_), static_cast<QWidget*>(count_),
                       static_cast<QWidget*>(pitchLabel_), static_cast<QWidget*>(pitch_)})
        w->setVisible(row);
    for (QWidget* w : {static_cast<QWidget*>(widthLabel_), static_cast<QWidget*>(width_),
                       static_cast<QWidget*>(fullLength_)})
        w->setVisible(groove);
    for (QWidget* w : {static_cast<QWidget*>(depthLabel_), static_cast<QWidget*>(depth_)}) w->setVisible(!opening && !copy);
    unitLabel_->setVisible(!copy);
    copyMirrored_->setVisible(copy);
    copyMirrored_->setChecked(v.copyMirrored);
    through_->setVisible(hole || pocket);
    for (QWidget* w : {static_cast<QWidget*>(radiusLabel_), static_cast<QWidget*>(radius_)})
        w->setVisible(pocket || opening);
    diameter_->setValue(v.hole.diameter);
    centred_->setChecked(v.hole.centreInThickness);
    count_->setValue(v.count);
    pitch_->setValue(v.pitch);
    width_->setValue(v.groove.width);
    fullLength_->setChecked(v.groove.fullLength);
    depth_->setValue(groove ? v.groove.depth : pocket ? v.pocket.depth : v.hole.depth);
    through_->setChecked(pocket ? v.pocket.through : v.hole.through);
    radius_->setValue(pocket ? v.pocket.cornerRadius : v.openingRadius);
    depth_->setEnabled(groove || !through_->isChecked());
    loading_ = false;
    updateGeometry();
}

void ProjectionMachiningOptionsBar::store() {
    if (loading_) return;
    ProjectionToolValues v = controller_.toolValues();
    const ProjectionTool t = controller_.tool();
    if (t == ProjectionTool::Hole || t == ProjectionTool::HoleRow) {
        v.hole = {diameter_->value(), depth_->value(), through_->isChecked(), centred_->isChecked()};
        v.count = count_->value();
        v.pitch = pitch_->value();
    } else if (t == ProjectionTool::Groove) {
        v.groove = {width_->value(), depth_->value(), fullLength_->isChecked()};
    } else if (t == ProjectionTool::Pocket) {
        v.pocket = {depth_->value(), through_->isChecked(), radius_->value()};
    } else if (t == ProjectionTool::OpeningRect) {
        v.openingRadius = radius_->value();
    } else if (t == ProjectionTool::CopyMachining) {
        v.copyMirrored = copyMirrored_->isChecked();
    }
    depth_->setEnabled(t == ProjectionTool::Groove || !through_->isChecked());
    controller_.setToolValues(v);
}

QMenu* makeOsnapMenu(ProjectionController& controller, QAction* toggle, QWidget* parent) {
    auto* menu = new QMenu(parent);
    menu->setObjectName(QStringLiteral("projectionOsnapMenu"));
    menu->addAction(toggle);
    menu->addSeparator();
    const struct {
        OsnapMode mode;
        const char* name;
        QString text;
    } kinds[] = {
        {OsnapMode::Corner, "Corner", ProjectionController::tr("Corner (endpoint)")},
        {OsnapMode::Intersection, "Intersection", ProjectionController::tr("Intersection")},
        {OsnapMode::Midpoint, "Midpoint", ProjectionController::tr("Midpoint")},
        {OsnapMode::Centre, "Centre", ProjectionController::tr("Centre")},
        {OsnapMode::Perpendicular, "Perpendicular", ProjectionController::tr("Perpendicular")},
        {OsnapMode::Nearest, "Nearest", ProjectionController::tr("Nearest")},
        {OsnapMode::Tracking, "Tracking", ProjectionController::tr("Tracking (horizontal / vertical from the last point)")},
    };
    std::vector<std::pair<QAction*, OsnapMode>> actions;
    for (const auto& m : kinds) {
        auto* a = menu->addAction(m.text);
        a->setObjectName(QStringLiteral("actionOsnap_%1").arg(QString::fromLatin1(m.name)));
        a->setCheckable(true);
        const OsnapMode mode = m.mode;
        QObject::connect(a, &QAction::toggled, menu, [&controller, mode](bool on) {
            OsnapModes modes = controller.osnapModes();
            modes.set(mode, on);
            controller.setOsnapModes(modes);
        });
        actions.emplace_back(a, mode);
    }
    auto sync = [&controller, actions, toggle] {
        const OsnapModes modes = controller.osnapModes();
        for (const auto& [a, mode] : actions) {
            const QSignalBlocker block(a);
            a->setChecked(modes.has(mode));
            a->setEnabled(controller.osnapEnabled());
        }
        const QSignalBlocker block(toggle);
        toggle->setChecked(controller.osnapEnabled());
    };
    sync();
    QObject::connect(&controller, &ProjectionController::osnapChanged, menu, sync);
    return menu;
}

} // namespace fos::app::gui
