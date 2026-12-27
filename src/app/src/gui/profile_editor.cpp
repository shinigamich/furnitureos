// SPDX-License-Identifier: AGPL-3.0-only
#include "profile_editor.hpp"

#include "form_widgets.hpp"
#include "fos/app/engine_text.hpp"
#include "fos/app/profile_tools.hpp"
#include "fos/app/session.hpp"
#include "fos/core/units.hpp"
#include "fos/project/profile_item.hpp"
#include "inspector_panel.hpp"

#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace fos::app::gui {

namespace {

QDoubleSpinBox* angleBox(QWidget* parent, const char* name) {
    auto* box = new QDoubleSpinBox(parent);
    box->setObjectName(QString::fromLatin1(name));
    box->setRange(-domain::kMaxMitreAngle, domain::kMaxMitreAngle);
    box->setDecimals(2);
    box->setSuffix(QStringLiteral("°"));
    box->setToolTip(ProfileEditor::tr("0 = square cut. A positive angle puts the long point on the minimum side of "
                                      "the section, a negative angle on the maximum side; 45° for a corner mitre."));
    return box;
}

QComboBox* planeBox(QWidget* parent, const char* name) {
    auto* box = narrowCombo(parent);
    box->setObjectName(QString::fromLatin1(name));
    for (const auto p : {domain::MitrePlane::Width, domain::MitrePlane::Height})
        box->addItem(ProfileText::plane(p), static_cast<int>(p));
    return box;
}

QString mm(double v) { return QString::fromStdString(core::formatLength(v)); }

} // namespace

ProfileEditor::ProfileEditor(Session& session, std::string itemId, QWidget* parent)
    : QGroupBox(tr("Profile"), parent), session_(session), itemId_(std::move(itemId)) {
    setObjectName(QStringLiteral("profileEditor"));
    auto* layout = new QVBoxLayout(this);
    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    section_ = narrowCombo(this, 16);
    section_->setObjectName(QStringLiteral("profileSection"));
    section_->setToolTip(tr("Sections of the project library, then the generic built-in sections (a built-in is "
                            "copied into the project library when it is first used)."));
    length_ = new QDoubleSpinBox(this);
    length_->setObjectName(QStringLiteral("profileLength"));
    length_->setRange(0.1, 100000.0);
    length_->setDecimals(1);
    length_->setSuffix(tr(" mm"));
    length_->setToolTip(tr("Long-point length: measured between the long points of mitred ends."));
    startAngle_ = angleBox(this, "profileStartAngle");
    startPlane_ = planeBox(this, "profileStartPlane");
    endAngle_ = angleBox(this, "profileEndAngle");
    endPlane_ = planeBox(this, "profileEndPlane");
    auto row = [this](QWidget* a, QWidget* b) {
        auto* w = new QWidget(this);
        auto* h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        h->addWidget(a);
        h->addWidget(b, 1);
        return w;
    };
    form->addRow(tr("Section:"), section_);
    form->addRow(tr("Length:"), length_);
    form->addRow(tr("Start cut:"), row(startAngle_, startPlane_));
    form->addRow(tr("End cut:"), row(endAngle_, endPlane_));
    layout->addLayout(form);
    summary_ = new QLabel(this);
    summary_->setObjectName(QStringLiteral("profileSummary"));
    summary_->setWordWrap(true);
    summary_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(summary_);
    error_ = makeErrorLabel(this);
    error_->setObjectName(QStringLiteral("profileError"));
    layout->addWidget(error_);
    auto* actions = new QHBoxLayout;
    auto* applyButton = new QPushButton(tr("Apply"), this);
    applyButton->setObjectName(QStringLiteral("profileApply"));
    auto* reset = new QPushButton(tr("Reset"), this);
    reset->setObjectName(QStringLiteral("profileReset"));
    actions->addStretch(1);
    actions->addWidget(reset);
    actions->addWidget(applyButton);
    layout->addLayout(actions);
    connect(applyButton, &QPushButton::clicked, this, [this] { apply(); });
    connect(reset, &QPushButton::clicked, this, [this] {
        showError(error_, {});
        load();
    });
    load();
}

void ProfileEditor::load() {
    const project::Item* item = session_.project().findItem(itemId_);
    if (item == nullptr || item->profile() == nullptr) return;
    {
        const QSignalBlocker block(section_);
        section_->clear();
        for (const auto& c : profileSectionChoices(session_.project())) {
            const QString name = QString::fromStdString(c.name);
            section_->addItem(c.inLibrary ? name : tr("%1 (built-in)").arg(name), QString::fromStdString(c.id));
        }
    }
    setValues(*item->profile());
}

void ProfileEditor::setValues(const project::ProfileItem& p) {
    const QString id = QString::fromStdString(p.section.str());
    if (section_->findData(id) < 0) section_->addItem(tr("%1 (missing)").arg(id), id);
    selectData(section_, id);
    length_->setValue(p.length);
    startAngle_->setValue(p.startCut.angle);
    selectData(startPlane_, static_cast<int>(p.startCut.plane));
    endAngle_->setValue(p.endCut.angle);
    selectData(endPlane_, static_cast<int>(p.endCut.plane));
    updateSummary();
}

project::ProfileItem ProfileEditor::edited() const {
    project::ProfileItem p;
    if (const project::Item* item = session_.project().findItem(itemId_); item && item->profile()) p = *item->profile();
    p.section = domain::ProfileSectionId(section_->currentData().toString().toStdString());
    p.length = length_->value();
    p.startCut = {startAngle_->value(), valueOf<domain::MitrePlane>(startPlane_)};
    p.endCut = {endAngle_->value(), valueOf<domain::MitrePlane>(endPlane_)};
    return p;
}

void ProfileEditor::updateSummary() {
    const project::Item* item = session_.project().findItem(itemId_);
    if (item == nullptr || item->profile() == nullptr) return;
    const project::ProfileItem& p = *item->profile();
    const domain::ProfileSection* section = session_.project().libraries.findProfileSection(p.section);
    if (section == nullptr) {
        summary_->setText(tr("The section \"%1\" is not in the project library.")
                              .arg(QString::fromStdString(p.section.str())));
        return;
    }
    QStringList lines;
    lines << ProfileText::sectionSummary(section->outline);
    if (auto part = project::profilePartOf(p, session_.project().libraries))
        lines << tr("Short length: %1 mm").arg(mm(domain::profileShortLength(part.value())));
    const QString currency = QString::fromStdString(session_.project().metadata.currency);
    lines << (section->pricePerMetre > 0
                  ? tr("Price: %1 %2 per metre").arg(QString::number(section->pricePerMetre, 'f', 2), currency)
                  : tr("Price per metre: unknown (not in quotes until entered in the library)"));
    lines << (section->stockLength > 0 ? tr("Stock bars: %1 mm").arg(mm(section->stockLength))
                                       : tr("Stock length: unknown (no cutting plan)"));
    summary_->setText(lines.join(QLatin1Char('\n')));
}

bool ProfileEditor::apply() {
    auto command = editProfileCommand(session_.project(), itemId_, edited());
    if (!command) {
        showError(error_, engineText(command.error().message));
        return false;
    }
    if (auto r = session_.execute(command.value()); !r) {
        showError(error_, engineText(r.error().message));
        return false;
    }
    showError(error_, {});
    return true;
}

QString ProfileEditor::errorText() const { return error_->isHidden() ? QString() : error_->text(); }

} // namespace fos::app::gui
