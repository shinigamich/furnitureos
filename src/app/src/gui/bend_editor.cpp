// SPDX-License-Identifier: AGPL-3.0-only
#include "bend_editor.hpp"

#include "form_widgets.hpp"
#include "fos/app/engine_text.hpp"
#include "fos/app/session.hpp"
#include "fos/furniture/panel.hpp"
#include "inspector_panel.hpp"

#include <QCheckBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include <initializer_list>

namespace fos::app::gui {

namespace {

QComboBox* surfaceBox(QWidget* parent, const char* name) {
    auto* box = narrowCombo(parent);
    box->setObjectName(QString::fromLatin1(name));
    for (const auto s : {domain::BendSurface::Inner, domain::BendSurface::Neutral, domain::BendSurface::Outer})
        box->addItem(bendSurfaceText(s), static_cast<int>(s));
    return box;
}

QLineEdit* field(QWidget* parent, const char* name) {
    auto* e = new QLineEdit(parent);
    e->setObjectName(QString::fromLatin1(name));
    return e;
}

} // namespace

BendEditor::BendEditor(Session& session, std::string itemId, QWidget* parent)
    : QGroupBox(tr("Bend"), parent), session_(session), itemId_(std::move(itemId)) {
    setObjectName(QStringLiteral("bendEditor"));
    auto* layout = new QVBoxLayout(this);
    bent_ = new QCheckBox(tr("Bent panel"), this);
    bent_->setObjectName(QStringLiteral("bendEnabled"));
    bent_->setToolTip(tr("Bend the panel along its length: a straight lead-in, one arc and a straight lead-out. "
                         "The panel's length is the flat blank (developed) length."));
    layout->addWidget(bent_);

    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    radius_ = field(this, "bendRadius");
    radiusOn_ = surfaceBox(this, "bendRadiusOn");
    angle_ = field(this, "bendAngle");
    direction_ = narrowCombo(this);
    direction_->setObjectName(QStringLiteral("bendDirection"));
    for (const auto d : {domain::BendDirection::TowardA, domain::BendDirection::TowardB})
        direction_->addItem(bendDirectionText(d), static_cast<int>(d));
    before_ = field(this, "bendStraightBefore");
    after_ = field(this, "bendStraightAfter");
    developedOn_ = surfaceBox(this, "bendDevelopedOn");
    developedOn_->setToolTip(tr("The layer whose length equals the flat blank length. The neutral layer is the "
                                "usual choice; workshops with their own bending tables may use another."));
    form->addRow(tr("Radius (mm):"), radius_);
    form->addRow(tr("Radius measured on:"), radiusOn_);
    form->addRow(tr("Angle (°):"), angle_);
    form->addRow(tr("Inside of the bend:"), direction_);
    form->addRow(tr("Straight before (mm):"), before_);
    form->addRow(tr("Straight after (mm):"), after_);
    form->addRow(tr("Flat blank measured on:"), developedOn_);
    layout->addLayout(form);

    summary_ = new QLabel(this);
    summary_->setObjectName(QStringLiteral("bendSummary"));
    summary_->setWordWrap(true);
    layout->addWidget(summary_);
    error_ = makeErrorLabel(this);
    error_->setObjectName(QStringLiteral("bendError"));
    layout->addWidget(error_);
    auto* actions = new QHBoxLayout;
    auto* applyButton = new QPushButton(tr("Apply"), this);
    applyButton->setObjectName(QStringLiteral("bendApply"));
    auto* reset = new QPushButton(tr("Reset"), this);
    reset->setObjectName(QStringLiteral("bendReset"));
    reset->setToolTip(tr("Discard the changes in this section and show the stored bend."));
    actions->addWidget(applyButton);
    actions->addWidget(reset);
    actions->addStretch();
    layout->addLayout(actions);

    connect(bent_, &QCheckBox::toggled, this, &BendEditor::updateEnabled);
    connect(applyButton, &QPushButton::clicked, this, &BendEditor::apply);
    connect(reset, &QPushButton::clicked, this, [this] {
        showError(error_, {});
        load();
    });
    load();
}

void BendEditor::load() {
    const auto info = project::panelBend(session_.project(), itemId_);
    const std::optional<project::PanelBendInfo> stored = info ? info.value() : std::nullopt;
    lengthIsExpression_ = stored ? stored->lengthIsExpression : false;
    if (!stored) {
        // A flat panel: an expression length cannot be changed to fit a lead-out.
        if (const project::Item* item = session_.project().findItem(itemId_); item && item->panel()) {
            const auto* p = item->panel()->panel.parameters.find(furniture::panel_param::kLength);
            lengthIsExpression_ = p != nullptr && p->isExpression();
        }
    }
    BendInput in = bendInput(stored);
    if (lengthIsExpression_) in.straightAfter.clear();
    setInput(in);
    summary_->setText(info ? bendSummary(stored) : engineText(info.error().message));
    summary_->setVisible(!summary_->text().isEmpty());
}

void BendEditor::updateEnabled() {
    const bool on = bent_->isChecked();
    for (QWidget* w : std::initializer_list<QWidget*>{radius_, radiusOn_, angle_, direction_, before_, developedOn_})
        w->setEnabled(on);
    after_->setEnabled(on && !lengthIsExpression_);
    after_->setPlaceholderText(lengthIsExpression_ ? tr("from the length expression") : QString());
}

BendInput BendEditor::input() const {
    BendInput in;
    in.bent = bent_->isChecked();
    in.radius = radius_->text();
    in.angle = angle_->text();
    in.straightBefore = before_->text();
    in.straightAfter = after_->text();
    in.direction = valueOf<domain::BendDirection>(direction_);
    in.radiusOn = valueOf<domain::BendSurface>(radiusOn_);
    in.developedOn = valueOf<domain::BendSurface>(developedOn_);
    return in;
}

void BendEditor::setInput(const BendInput& in) {
    bent_->setChecked(in.bent);
    radius_->setText(in.radius);
    angle_->setText(in.angle);
    before_->setText(in.straightBefore);
    after_->setText(in.straightAfter);
    selectData(direction_, static_cast<int>(in.direction));
    selectData(radiusOn_, static_cast<int>(in.radiusOn));
    selectData(developedOn_, static_cast<int>(in.developedOn));
    updateEnabled();
}

bool BendEditor::apply() {
    if (auto r = applyBend(session_, itemId_, input()); !r) {
        showError(error_, engineText(r.error().message));
        return false;
    }
    showError(error_, {});
    return true;
}

QString BendEditor::errorText() const { return error_->isHidden() ? QString() : error_->text(); }

} // namespace fos::app::gui
