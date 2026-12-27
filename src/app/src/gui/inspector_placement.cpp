// SPDX-License-Identifier: AGPL-3.0-only
// Inspector "Placement" group (fos/app/placement_fields.hpp): X / Y / Z of the item's box
// minimum corner, rotation, and length / width / thickness of a free panel. Each field accepts
// a number or an expression ("600-18"); Enter executes ONE command (one undo step).
#include "inspector_panel.hpp"
#include "theme_manager.hpp"
#include "collapsible_section.hpp"

#include "fos/app/engine_text.hpp"
#include "fos/app/placement_fields.hpp"
#include "fos/app/session.hpp"

#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>

namespace fos::app::gui {

namespace {

QString number(double v) {
    QString t = QString::number(v, 'f', 3);
    while (t.contains(QLatin1Char('.')) && (t.endsWith(QLatin1Char('0')) || t.endsWith(QLatin1Char('.')))) t.chop(1);
    return t == QStringLiteral("-0") ? QStringLiteral("0") : t;
}

} // namespace

void InspectorPanel::buildPlacement(QVBoxLayout* layout, const std::string& itemId) {
    const project::Resolved* resolved = session_.resolved();
    if (!resolved) return;
    const auto view = placementView(session_.project(), *resolved, itemId);
    if (!view) return;
    auto* box = new QGroupBox(tr("Placement"), layout->parentWidget());
    box->setObjectName(QStringLiteral("placement"));
    auto* form = new QFormLayout(box);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto* error = makeErrorLabel(box);
    error->setObjectName(QStringLiteral("placementError"));

    const QString mmUnitText = tr("mm");
    auto addField = [&](const QString& key, const QString& caption, const QString& tip, double value,
                        const QString& unit, PlacementField field) {
        auto* row = new QWidget(box);
        auto* h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        auto* edit = new QLineEdit(number(value), row);
        edit->setObjectName(QStringLiteral("placement:") + key);
        edit->setToolTip(tip);
        h->addWidget(edit, 1);
        auto* u = new QLabel(unit, row);
        setTextRole(u, TextRole::Muted);
        // Same width for "mm" and "°" so that the fields line up.
        u->setMinimumWidth(u->fontMetrics().horizontalAdvance(mmUnitText) + 2);
        h->addWidget(u);
        form->addRow(caption, row);
        connect(edit, &QLineEdit::returnPressed, this, [this, itemId, field, edit, error] {
            const auto r = applyPlacementInput(session_, itemId, field, edit->text());
            // On success the project change rebuilds the inspector with the new values.
            if (!r) showError(error, engineText(r.error().message));
        });
    };
    const QString& mmUnit = mmUnitText;
    const QString minTip = tr("Minimum corner of the item's bounding box in the project frame. "
                              "Type a number or an expression (e.g. 600-18) and press Enter.");
    addField(QStringLiteral("x"), tr("X (left):"), minTip, view->min.x, mmUnit, PlacementField::X);
    addField(QStringLiteral("y"), tr("Y (front):"), minTip, view->min.y, mmUnit, PlacementField::Y);
    addField(QStringLiteral("z"), tr("Z (bottom):"), minTip, view->min.z, mmUnit, PlacementField::Z);
    const QString rotTip = tr("Rotation about the project axis; the item turns about the centre of its box.");
    const QString deg = QStringLiteral("°");
    if (view->freePanel || view->profile) {
        addField(QStringLiteral("rx"), tr("Rotation X:"), rotTip, view->rotation.x, deg, PlacementField::RotateX);
        addField(QStringLiteral("ry"), tr("Rotation Y:"), rotTip, view->rotation.y, deg, PlacementField::RotateY);
    }
    addField(QStringLiteral("rz"), tr("Rotation Z:"), rotTip, view->rotation.z, deg, PlacementField::RotateZ);
    if (view->freePanel) {
        const QString sizeTip = tr("Panel size (the length and width parameters).");
        addField(QStringLiteral("length"), tr("Length (L):"), sizeTip, view->length, mmUnit, PlacementField::Length);
        addField(QStringLiteral("width"), tr("Width (W):"), sizeTip, view->width, mmUnit, PlacementField::Width);
        auto* t = new QLabel(tr("%1 mm (from the material)").arg(number(view->thickness)), box);
        t->setObjectName(QStringLiteral("placement:thickness"));
        setTextRole(t, TextRole::Muted);
        form->addRow(tr("Thickness (T):"), t);
    } else {
        auto* size = new QLabel(tr("%1 × %2 × %3 mm (box)").arg(number(view->size.x), number(view->size.y),
                                                                 number(view->size.z)),
                                box);
        setTextRole(size, TextRole::Muted);
        form->addRow(tr("Size:"), size);
    }
    form->addRow(error);
    layout->addWidget(collapsibleSection(box, QStringLiteral("placement")));
}

} // namespace fos::app::gui
