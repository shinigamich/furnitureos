// SPDX-License-Identifier: AGPL-3.0-only
#include "interior_hardware_dialogs.hpp"

#include "enum_text.hpp"
#include "form_widgets.hpp"
#include "fos/app/interior_rows.hpp"
#include "fos/app/session.hpp"
#include "fos/core/units.hpp"
#include "fos/furniture/spacing.hpp"
#include "inspector_panel.hpp"
#include "theme_manager.hpp"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QRadioButton>
#include <QSpinBox>
#include <QStringList>
#include <QVBoxLayout>

#include <algorithm>
#include <initializer_list>

namespace fos::app::gui {
namespace {

QDoubleSpinBox* mmSpin(const char* name, double max, QWidget* parent) {
    auto* s = new QDoubleSpinBox(parent);
    s->setObjectName(QLatin1String(name));
    s->setRange(0, max);
    s->setDecimals(1);
    s->setSuffix(QCoreApplication::translate("fos::app::gui::PanelsBetweenDialog", " mm"));
    return s;
}

QDialogButtonBox* okCancel(QDialog* dialog) {
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
    QObject::connect(buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    return buttons;
}

QString mmText(double v) { return QString::fromStdString(core::formatLength(v, 1)); }

} // namespace

// ------------------------------------------------------------------ shelves / partitions between

PanelsBetweenDialog::PanelsBetweenDialog(Session& session, std::vector<std::string> references, QWidget* parent)
    : QDialog(parent), session_(session), references_(std::move(references)) {
    setWindowTitle(tr("Shelves / partitions between panels"));
    setObjectName(QStringLiteral("panelsBetweenDialog"));
    auto* layout = new QVBoxLayout(this);
    auto* form = new QFormLayout;
    orientation_ = narrowCombo(this);
    orientation_->setObjectName(QStringLiteral("boardOrientation"));
    orientation_->addItem(tr("Horizontal (shelves)"), static_cast<int>(furniture::PanelOrientation::Horizontal));
    orientation_->addItem(tr("Vertical, side to side (partitions)"),
                          static_cast<int>(furniture::PanelOrientation::VerticalSide));
    orientation_->addItem(tr("Vertical, parallel to the front"), static_cast<int>(furniture::PanelOrientation::VerticalFront));
    material_ = narrowCombo(this);
    material_->setObjectName(QStringLiteral("boardMaterial"));
    frontBand_ = narrowCombo(this);
    frontBand_->setObjectName(QStringLiteral("boardFrontBand"));
    frontBand_->addItem(tr("None (raw edge)"), QString());
    const auto& libs = session_.project().libraries;
    for (const auto& m : libs.materials)
        material_->addItem(tr("%1 (%2 mm)").arg(QString::fromStdString(m.name), mmText(m.thickness)),
                           QString::fromStdString(m.id.str()));
    for (const auto& b : libs.edgeBands)
        frontBand_->addItem(tr("%1 (%2 mm)").arg(QString::fromStdString(b.name), mmText(b.thickness)),
                            QString::fromStdString(b.id.str()));
    // Defaults: the material of the first reference panel, the suggested orientation.
    if (const project::Item* first = references_.empty() ? nullptr : session_.project().findItem(references_[0]))
        if (const auto* panel = first->panel()) selectData(material_, QString::fromStdString(panel->panel.material.str()));
    if (session_.resolved() != nullptr)
        if (auto o = suggestedBoardOrientation(session_.project(), *session_.resolved(), references_))
            selectData(orientation_, static_cast<int>(*o));
    mode_ = choiceBox(spacingModeChoices(), furniture::SpacingMode::Count, this);
    mode_->setObjectName(QStringLiteral("boardSpacingMode"));
    value_ = new QLineEdit(QStringLiteral("2"), this);
    value_->setObjectName(QStringLiteral("boardSpacingValue"));
    value_->setToolTip(tr("Count: number of boards. Step: pitch in mm from the start of the gap to the far face of "
                          "each board. Minimum gap: smallest clear gap in mm. Positions: distances in mm from the "
                          "start of the gap to the near face of each board, separated by “;”."));
    form->addRow(tr("Boards:"), orientation_);
    form->addRow(tr("Material:"), material_);
    form->addRow(tr("Front edge (L1):"), frontBand_);
    form->addRow(tr("Placement:"), mode_);
    form->addRow(tr("Value:"), value_);
    layout->addLayout(form);
    preview_ = new QLabel(this);
    preview_->setObjectName(QStringLiteral("boardPreview"));
    preview_->setWordWrap(true);
    layout->addWidget(preview_);
    auto* note = new QLabel(tr("The boards are ordinary free panels: they do not follow when the two panels move or "
                               "change size."),
                            this);
    note->setWordWrap(true);
    setTextRole(note, TextRole::Muted);
    layout->addWidget(note);
    error_ = makeErrorLabel(this);
    layout->addWidget(error_);
    layout->addWidget(okCancel(this));
    for (QComboBox* box : {orientation_, material_, mode_})
        connect(box, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { updatePreview(); });
    connect(value_, &QLineEdit::textChanged, this, [this] { updatePreview(); });
    updatePreview();
}

DistributePanelsRequest PanelsBetweenDialog::request() const {
    DistributePanelsRequest r;
    r.orientation = valueOf<furniture::PanelOrientation>(orientation_);
    r.materialId = material_->currentData().toString().toStdString();
    const QString band = frontBand_->currentData().toString();
    if (!band.isEmpty()) r.edges[static_cast<std::size_t>(domain::EdgeSide::L1)] = band.toStdString();
    r.referenceIds = references_;
    if (auto rule = parseSpacingRule(valueOf<furniture::SpacingMode>(mode_), value_->text())) r.rule = rule.value();
    return r;
}

void PanelsBetweenDialog::updatePreview() {
    auto rule = parseSpacingRule(valueOf<furniture::SpacingMode>(mode_), value_->text());
    if (!rule) {
        preview_->setText(QString::fromStdString(rule.error().message));
        return;
    }
    auto plan = planDistributePanels(session_.project(), session_.resolved(), request());
    if (!plan) {
        preview_->setText(QString::fromStdString(plan.error().message));
        return;
    }
    QStringList at;
    auto offsets = furniture::spacingOffsets(rule.value(), plan.value().span, plan.value().thickness, 100, "");
    if (offsets)
        for (double o : offsets.value()) at << mmText(o);
    const auto& first = plan.value().panels.front();
    preview_->setText(tr("%n board(s) of %1 × %2 mm in a gap of %3 mm, at %4 mm.", nullptr,
                         static_cast<int>(plan.value().panels.size()))
                          .arg(mmText(first.length), mmText(first.width), mmText(plan.value().span),
                               at.join(QStringLiteral("; "))));
}

void PanelsBetweenDialog::accept() {
    auto rule = parseSpacingRule(valueOf<furniture::SpacingMode>(mode_), value_->text());
    if (!rule) {
        showError(error_, QString::fromStdString(rule.error().message));
        return;
    }
    if (auto r = applyDistributePanels(session_, request()); !r) {
        showError(error_, QString::fromStdString(r.error().message));
        return;
    }
    QDialog::accept();
}

// ------------------------------------------------------------------ edit joint

JointPatternDialog::JointPatternDialog(Session& session, std::string jointId, QWidget* parent)
    : QDialog(parent), session_(session), jointId_(std::move(jointId)) {
    setWindowTitle(tr("Edit joint %1").arg(QString::fromStdString(jointId_)));
    setObjectName(QStringLiteral("jointPatternDialog"));
    const project::Project& project = session_.project();
    const auto it = std::find_if(project.joints.begin(), project.joints.end(),
                                 [this](const project::Joint& j) { return j.id == jointId_; });
    const project::Joint joint = it != project.joints.end() ? *it : project::Joint{};
    const JointPatternInput in = jointPatternInput(joint);
    auto* layout = new QVBoxLayout(this);
    auto* form = new QFormLayout;
    type_ = narrowCombo(this);
    type_->setObjectName(QStringLiteral("jointType"));
    for (auto t : connectorChoices(joint.kind))
        if (t != project::ConnectorType::None) type_->addItem(connectorTypeText(t), static_cast<int>(t));
    selectData(type_, static_cast<int>(in.type));
    count_ = new QSpinBox(this);
    count_->setObjectName(QStringLiteral("jointCount"));
    count_->setRange(0, 100);
    count_->setSpecialValueText(tr("Automatic"));
    count_->setValue(in.count);
    count_->setToolTip(tr("Number of connectors; Automatic = from the maximum spacing, or the usual rule of thumb."));
    edgeOffset_ = mmSpin("jointEdgeOffset", 10000, this);
    edgeOffset_->setValue(in.edgeOffset);
    edgeOffset_->setToolTip(tr("Distance of the first and last connector from the ends of the contact."));
    maxSpacing_ = mmSpin("jointMaxSpacing", 10000, this);
    maxSpacing_->setSpecialValueText(tr("Not limited"));
    maxSpacing_->setValue(in.maxSpacing);
    maxSpacing_->setToolTip(tr("Largest distance between neighbouring connectors when the count is automatic."));
    positions_ = new QLineEdit(in.positions, this);
    positions_->setObjectName(QStringLiteral("jointPositions"));
    positions_->setPlaceholderText(tr("from count and spacing"));
    positions_->setToolTip(tr("Explicit positions in mm from the start of the contact, separated by “;”; they "
                              "override the count, the edge distance and the spacing."));
    addDowels_ = new QCheckBox(tr("Dowel beside every cam lock"), this);
    addDowels_->setObjectName(QStringLiteral("jointAddDowels"));
    addDowels_->setChecked(in.addDowels);
    addDowels_->setToolTip(tr("Adds an 8 × 30 mm dowel (generic) next to each cam lock, towards the middle of the "
                              "contact."));
    dowelOffset_ = mmSpin("jointDowelOffset", 1000, this);
    dowelOffset_->setValue(in.dowelOffset);
    dowelOffset_->setToolTip(tr("Distance of each dowel from its cam lock."));
    form->addRow(tr("Connector:"), type_);
    form->addRow(tr("Count:"), count_);
    form->addRow(tr("Edge distance:"), edgeOffset_);
    form->addRow(tr("Maximum spacing:"), maxSpacing_);
    form->addRow(tr("Positions:"), positions_);
    form->addRow(addDowels_);
    form->addRow(tr("Dowel distance:"), dowelOffset_);
    layout->addLayout(form);
    preview_ = new QLabel(this);
    preview_->setObjectName(QStringLiteral("jointPatternPreview"));
    preview_->setWordWrap(true);
    layout->addWidget(preview_);
    error_ = makeErrorLabel(this);
    layout->addWidget(error_);
    layout->addWidget(okCancel(this));
    connect(type_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { updateFields(); });
    connect(addDowels_, &QCheckBox::toggled, this, [this] { updateFields(); });
    connect(count_, qOverload<int>(&QSpinBox::valueChanged), this, [this] { updateFields(); });
    connect(edgeOffset_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this] { updateFields(); });
    connect(maxSpacing_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this] { updateFields(); });
    connect(dowelOffset_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this] { updateFields(); });
    connect(positions_, &QLineEdit::textChanged, this, [this] { updateFields(); });
    updateFields();
}

JointPatternInput JointPatternDialog::input() const {
    JointPatternInput in;
    in.type = valueOf<project::ConnectorType>(type_);
    in.count = count_->value();
    in.edgeOffset = edgeOffset_->value();
    in.maxSpacing = maxSpacing_->value();
    in.positions = positions_->text();
    in.addDowels = addDowels_->isChecked();
    in.dowelOffset = dowelOffset_->value();
    return in;
}

void JointPatternDialog::updateFields() {
    const bool cam = valueOf<project::ConnectorType>(type_) == project::ConnectorType::CamLock;
    const bool explicitPositions = !positions_->text().trimmed().isEmpty();
    addDowels_->setEnabled(cam);
    dowelOffset_->setEnabled(cam && addDowels_->isChecked());
    count_->setEnabled(!explicitPositions);
    edgeOffset_->setEnabled(!explicitPositions);
    maxSpacing_->setEnabled(!explicitPositions && count_->value() == 0);
    const project::Project& project = session_.project();
    const auto it = std::find_if(project.joints.begin(), project.joints.end(),
                                 [this](const project::Joint& j) { return j.id == jointId_; });
    if (it == project.joints.end() || session_.resolved() == nullptr) {
        preview_->clear();
        return;
    }
    auto joint = editedJoint(*it, input());
    preview_->setText(joint ? previewText(previewJoint(*session_.resolved(), joint.value()))
                            : QString::fromStdString(joint.error().message));
}

void JointPatternDialog::accept() {
    auto command = jointPatternCommand(session_.project(), jointId_, input());
    core::Result<void> r = command ? session_.execute(command.value()) : core::Result<void>(command.error());
    if (!r) {
        showError(error_, QString::fromStdString(r.error().message));
        return;
    }
    QDialog::accept();
}

// ------------------------------------------------------------------ replace connectors

ReplaceConnectorsDialog::ReplaceConnectorsDialog(Session& session, std::vector<std::string> selection, QWidget* parent)
    : QDialog(parent), session_(session), selection_(std::move(selection)) {
    setWindowTitle(tr("Replace connectors"));
    setObjectName(QStringLiteral("replaceConnectorsDialog"));
    auto* layout = new QVBoxLayout(this);
    auto* form = new QFormLayout;
    from_ = narrowCombo(this);
    from_->setObjectName(QStringLiteral("replaceFrom"));
    to_ = narrowCombo(this);
    to_->setObjectName(QStringLiteral("replaceTo"));
    for (auto t : replaceableConnectors()) {
        from_->addItem(connectorTypeText(t), static_cast<int>(t));
        to_->addItem(connectorTypeText(t), static_cast<int>(t));
    }
    selectData(from_, static_cast<int>(project::ConnectorType::Confirmat));
    selectData(to_, static_cast<int>(project::ConnectorType::CamLock));
    addDowels_ = new QCheckBox(tr("Dowel beside every cam lock"), this);
    addDowels_->setObjectName(QStringLiteral("replaceAddDowels"));
    addDowels_->setChecked(true);
    inSelection_ = new QRadioButton(tr("Selected items"), this);
    inSelection_->setObjectName(QStringLiteral("replaceInSelection"));
    inProject_ = new QRadioButton(tr("Whole project"), this);
    inProject_->setObjectName(QStringLiteral("replaceInProject"));
    inSelection_->setEnabled(!selection_.empty());
    (selection_.empty() ? inProject_ : inSelection_)->setChecked(true);
    form->addRow(tr("Replace:"), from_);
    form->addRow(tr("With:"), to_);
    form->addRow(addDowels_);
    form->addRow(tr("In:"), inSelection_);
    form->addRow(QString(), inProject_);
    layout->addLayout(form);
    usage_ = new QLabel(this);
    usage_->setObjectName(QStringLiteral("replaceUsage"));
    usage_->setWordWrap(true);
    layout->addWidget(usage_);
    auto* note = new QLabel(tr("Joints keep their count, spacing and positions; the drilling is regenerated. Cabinets "
                               "change their confirmat / dowel construction (cabinets have no cam lock construction)."),
                            this);
    note->setWordWrap(true);
    setTextRole(note, TextRole::Muted);
    layout->addWidget(note);
    error_ = makeErrorLabel(this);
    layout->addWidget(error_);
    layout->addWidget(okCancel(this));
    for (QComboBox* box : {from_, to_})
        connect(box, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { updateFields(); });
    connect(inSelection_, &QRadioButton::toggled, this, [this] { updateFields(); });
    updateFields();
}

project::ConnectorReplacement ReplaceConnectorsDialog::replacement() const {
    project::ConnectorReplacement r;
    r.from = valueOf<project::ConnectorType>(from_);
    r.to = valueOf<project::ConnectorType>(to_);
    r.addDowels = r.to == project::ConnectorType::CamLock && addDowels_->isChecked();
    if (inSelection_->isChecked()) r.itemIds = selection_;
    return r;
}

void ReplaceConnectorsDialog::updateFields() {
    addDowels_->setEnabled(valueOf<project::ConnectorType>(to_) == project::ConnectorType::CamLock);
    const auto r = replacement();
    usage_->setText(tr("Uses %1: %2")
                        .arg(connectorTypeText(r.from),
                             connectorUsageText(session_.project(), r.from, r.itemIds)));
}

void ReplaceConnectorsDialog::accept() {
    if (auto r = session_.execute(project::commands::replaceConnectors(replacement())); !r) {
        showError(error_, QString::fromStdString(r.error().message));
        return;
    }
    QDialog::accept();
}

QAction* addReplaceConnectorsAction(QMenu* menu, Session& session, QWidget* window) {
    auto* action = new QAction(ReplaceConnectorsDialog::tr("Replace connectors…"), window);
    action->setObjectName(QStringLiteral("replaceConnectors"));
    action->setToolTip(ReplaceConnectorsDialog::tr("Replace one connector type by another (e.g. confirmats by cam "
                                                   "locks and dowels) in the selection or the whole project"));
    QObject::connect(action, &QAction::triggered, window, [&session, window] {
        ReplaceConnectorsDialog dialog(session, session.selection().allItems(), window);
        dialog.exec();
    });
    menu->addAction(action);
    return action;
}

} // namespace fos::app::gui
