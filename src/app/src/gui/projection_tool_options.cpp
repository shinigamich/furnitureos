// SPDX-License-Identifier: AGPL-3.0-only
#include "projection_tool_options.hpp"

#include "icons.hpp"
#include "projection_controller.hpp"

#include <QAction>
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
    row->setContentsMargins(6, 0, 6, 0);
    row->setSpacing(4);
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
        s->setSuffix(tr(" mm"));
        s->setToolTip(tip);
        s->setAccelerated(true);
        row->addWidget(s);
        connect(s, &QDoubleSpinBox::valueChanged, this, &ProjectionFillOptionsBar::store);
        return s;
    };

    label(tr("Fill:"));
    orientation_ = new QComboBox(this);
    orientation_->setObjectName(QStringLiteral("projectionFillOrientation"));
    orientation_->addItem(fosIcon(QStringLiteral("panel-horizontal")), tr("Shelves"),
                          static_cast<int>(FillOrientation::Horizontal));
    orientation_->addItem(fosIcon(QStringLiteral("panel-vertical")), tr("Partitions"),
                          static_cast<int>(FillOrientation::Vertical));
    orientation_->addItem(fosIcon(QStringLiteral("panel-frontal")), tr("Frontal (back / front)"),
                          static_cast<int>(FillOrientation::Frontal));
    orientation_->setToolTip(tr("Orientation of the new panels: horizontal shelves, vertical partitions or frontal "
                                "panels (backs, fronts)"));
    row->addWidget(orientation_);
    connect(orientation_, &QComboBox::currentIndexChanged, this, &ProjectionFillOptionsBar::store);

    label(tr("×"));
    count_ = new QSpinBox(this);
    count_->setObjectName(QStringLiteral("projectionFillCount"));
    count_->setRange(1, 200);
    count_->setToolTip(tr("Number of panels: n panels split the opening into n + 1 equal gaps"));
    row->addWidget(count_);
    connect(count_, &QSpinBox::valueChanged, this, &ProjectionFillOptionsBar::store);

    label(tr("front"));
    front_ = length("projectionFillFront", tr("Front setback: the panel starts this far behind the front of the opening"));
    label(tr("back"));
    back_ = length("projectionFillBack", tr("Back setback: the panel ends this far before the back of the opening"));
    label(tr("sides"));
    side_ = length("projectionFillSide", tr("Side clearance: shortens both ends of the panel"));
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
