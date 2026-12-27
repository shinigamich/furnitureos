// SPDX-License-Identifier: AGPL-3.0-only
#include "add_profile_dialog.hpp"
#include "theme_manager.hpp"

#include "form_widgets.hpp"
#include "fos/app/edit_tools.hpp"
#include "fos/app/engine_text.hpp"
#include "fos/app/session.hpp"
#include "fos/core/units.hpp"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace fos::app::gui {
namespace {
QString mmText(double v) { return QString::fromStdString(core::formatLength(v)); }

QDoubleSpinBox* mmSpin(QWidget* parent, double min, double value, const char* name) {
    auto* spin = new QDoubleSpinBox(parent);
    spin->setObjectName(QString::fromLatin1(name));
    spin->setRange(min, 100000.0);
    spin->setDecimals(1);
    spin->setSuffix(AddProfileDialog::tr(" mm"));
    spin->setValue(value);
    return spin;
}

QDoubleSpinBox* angleSpin(QWidget* parent, const char* name) {
    auto* spin = new QDoubleSpinBox(parent);
    spin->setObjectName(QString::fromLatin1(name));
    spin->setRange(-domain::kMaxMitreAngle, domain::kMaxMitreAngle);
    spin->setDecimals(2);
    spin->setSuffix(QStringLiteral("°"));
    spin->setToolTip(AddProfileDialog::tr("0 = square cut; 45° for a corner mitre. The sign chooses the side of the "
                                          "long point."));
    return spin;
}

QComboBox* planeCombo(QWidget* parent, const char* name) {
    auto* box = narrowCombo(parent);
    box->setObjectName(QString::fromLatin1(name));
    for (const auto p : {domain::MitrePlane::Width, domain::MitrePlane::Height})
        box->addItem(ProfileText::plane(p), static_cast<int>(p));
    return box;
}
} // namespace

AddProfileDialog::AddProfileDialog(const Session& session, std::vector<std::string> selection, QWidget* parent)
    : QDialog(parent), session_(session) {
    setObjectName(QStringLiteral("addProfileDialog"));
    setWindowTitle(tr("Add profile"));
    auto* form = new QFormLayout;
    name_ = new QLineEdit(this);
    name_->setObjectName(QStringLiteral("profileName"));
    name_->setPlaceholderText(ProfileText::defaultItemName());
    form->addRow(tr("Name"), name_);
    section_ = narrowCombo(this, 20);
    section_->setObjectName(QStringLiteral("profileSection"));
    for (const auto& c : profileSectionChoices(session_.project())) {
        const QString name = QString::fromStdString(c.name);
        section_->addItem(c.inLibrary ? name : tr("%1 (built-in)").arg(name), QString::fromStdString(c.id));
    }
    section_->setToolTip(tr("Built-in sections are generic shapes without price; the chosen one is copied into the "
                            "project library, where its price and stock length can be entered."));
    form->addRow(tr("Section"), section_);
    length_ = mmSpin(this, 0.1, 1000.0, "profileLength");
    length_->setToolTip(tr("Long-point length: measured between the long points of mitred ends."));
    form->addRow(tr("Length"), length_);
    run_ = choiceBox(ProfileText::runs(), ProfileRun::AlongX, this);
    run_->setObjectName(QStringLiteral("profileRun"));
    form->addRow(tr("Runs"), run_);
    startAngle_ = angleSpin(this, "profileStartAngle");
    startPlane_ = planeCombo(this, "profileStartPlane");
    endAngle_ = angleSpin(this, "profileEndAngle");
    endPlane_ = planeCombo(this, "profileEndPlane");
    auto pair = [this](QWidget* a, QWidget* b) {
        auto* w = new QWidget(this);
        auto* h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        h->addWidget(a);
        h->addWidget(b, 1);
        return w;
    };
    form->addRow(tr("Start cut"), pair(startAngle_, startPlane_));
    form->addRow(tr("End cut"), pair(endAngle_, endPlane_));

    // Default position: on top of the selection's box (a cornice on a cabinet), else right of the model.
    geometry::Vec3 at{session_.rightEdge(), 0, 0};
    if (!selection.empty() && session_.resolved())
        if (auto box = itemsBounds(*session_.resolved(), selection)) at = {box.value().min.x, box.value().min.y, box.value().max.z};
    const char* names[3] = {"profileX", "profileY", "profileZ"};
    const QString captions[3] = {tr("X (left)"), tr("Y (front)"), tr("Z (bottom)")};
    const double values[3] = {at.x, at.y, at.z};
    for (int i = 0; i < 3; ++i) {
        position_[i] = mmSpin(this, -100000.0, values[i], names[i]);
        position_[i]->setToolTip(tr("Minimum corner of the new profile's box in the project frame."));
        form->addRow(captions[i], position_[i]);
    }

    preview_ = new QLabel(this);
    preview_->setObjectName(QStringLiteral("profilePreview"));
    preview_->setWordWrap(true);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    okButton_ = buttons->button(QDialogButtonBox::Ok);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(preview_);
    layout->addWidget(buttons);

    for (QDoubleSpinBox* spin : {length_, startAngle_, endAngle_, position_[0], position_[1], position_[2]})
        connect(spin, &QDoubleSpinBox::valueChanged, this, &AddProfileDialog::updatePreview);
    for (QComboBox* box : {section_, run_, startPlane_, endPlane_})
        connect(box, &QComboBox::currentIndexChanged, this, &AddProfileDialog::updatePreview);
    updatePreview();
}

AddProfileRequest AddProfileDialog::request() const {
    AddProfileRequest r;
    r.name = name_->text().trimmed().toStdString();
    r.sectionId = section_->currentData().toString().toStdString();
    r.length = length_->value();
    r.run = valueOf<ProfileRun>(run_);
    r.startCut = {startAngle_->value(), valueOf<domain::MitrePlane>(startPlane_)};
    r.endCut = {endAngle_->value(), valueOf<domain::MitrePlane>(endPlane_)};
    r.position = {position_[0]->value(), position_[1]->value(), position_[2]->value()};
    return r;
}

void AddProfileDialog::updatePreview() {
    const auto plan = planAddProfile(session_.project(), request());
    okButton_->setEnabled(plan.ok());
    if (!plan) {
        preview_->setText(engineText(plan.error().message));
        setTextRole(preview_, TextRole::Error);
        return;
    }
    const auto& box = plan.value().box;
    const auto size = box.size();
    setTextRole(preview_, TextRole::Normal);
    QString text = tr("Profile box %1 × %2 × %3 mm, minimum corner at (%4, %5, %6) mm.")
                       .arg(mmText(size.x), mmText(size.y), mmText(size.z), mmText(box.min.x), mmText(box.min.y),
                            mmText(box.min.z));
    if (plan.value().addedSection)
        text += QLatin1Char(' ') + tr("The built-in section is added to the project library.");
    preview_->setText(text);
}

} // namespace fos::app::gui
