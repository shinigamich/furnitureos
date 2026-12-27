// SPDX-License-Identifier: AGPL-3.0-only
#include "panel_ops_properties.hpp"

#include "enum_text.hpp"
#include "form_widgets.hpp"
#include "fos/app/engine_text.hpp"
#include "fos/app/generated_text.hpp"
#include "fos/app/panel_ops_rows.hpp"
#include "fos/app/session.hpp"
#include "inspector_panel.hpp"
#include "panel_ops_dialog.hpp"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

#include <functional>

namespace fos::app::gui {
namespace {

constexpr domain::PartRole kRoles[] = {
    domain::PartRole::Generic, domain::PartRole::Side,        domain::PartRole::Top,        domain::PartRole::Bottom,
    domain::PartRole::Shelf,   domain::PartRole::Partition,   domain::PartRole::Back,       domain::PartRole::Door,
    domain::PartRole::DrawerFront, domain::PartRole::DrawerSide, domain::PartRole::DrawerBack,
    domain::PartRole::DrawerBottom, domain::PartRole::Plinth, domain::PartRole::Worktop,    domain::PartRole::Rail};

constexpr int kGrainAuto = -1;

} // namespace

PanelPropertiesBox::PanelPropertiesBox(Session& session, std::string itemId, QWidget* parent)
    : QGroupBox(tr("Material & edges"), parent), session_(session), itemId_(std::move(itemId)) {
    setObjectName(QStringLiteral("panelProperties"));
    auto* form = new QFormLayout(this);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    machiningBox_ = new QGroupBox(tr("Machining"), parent);
    machiningBox_->setObjectName(QStringLiteral("panelMachining"));
    auto* machiningForm = new QFormLayout(machiningBox_);
    error_ = makeErrorLabel(this);
    const project::Project& project = session_.project();
    const project::Item* item = project.findItem(itemId_);
    if (item == nullptr || item->panel() == nullptr) return;
    const project::PanelProperties props = project::panelProperties(*item->panel());

    auto apply = [this](const std::function<void(project::PanelProperties&)>& change) {
        const project::Item* current = session_.project().findItem(itemId_);
        if (current == nullptr || current->panel() == nullptr) return;
        project::PanelProperties p = project::panelProperties(*current->panel());
        change(p);
        if (p == project::panelProperties(*current->panel())) return;
        if (auto r = session_.execute(project::commands::setPanelProperties(itemId_, p)); !r)
            showError(error_, engineText(r.error().message));
    };

    auto* role = narrowCombo(this);
    role->setObjectName(QStringLiteral("panelRole"));
    for (const auto r : kRoles) {
        role->addItem(roleText(r), static_cast<int>(r));
        if (r == props.role) role->setCurrentIndex(role->count() - 1);
    }
    connect(role, &QComboBox::activated, this, [role, apply] {
        apply([&](project::PanelProperties& p) { p.role = static_cast<domain::PartRole>(role->currentData().toInt()); });
    });
    form->addRow(tr("Role:"), role);

    auto* material = narrowCombo(this);
    material->setObjectName(QStringLiteral("panelMaterial"));
    for (const auto& m : project.libraries.materials) {
        material->addItem(tr("%1 (%2 mm)").arg(generatedText(m.name), QString::number(m.thickness)),
                          QString::fromStdString(m.id.str()));
        if (m.id == props.material) material->setCurrentIndex(material->count() - 1);
    }
    connect(material, &QComboBox::activated, this, [material, apply] {
        apply([&](project::PanelProperties& p) { p.material = domain::MaterialId(material->currentData().toString().toStdString()); });
    });
    form->addRow(tr("Material:"), material);

    for (const domain::EdgeSide side : domain::kAllEdges) {
        auto* edge = narrowCombo(this);
        edge->setObjectName(QStringLiteral("panelEdge%1").arg(QString::fromLatin1(domain::toString(side))));
        edge->addItem(tr("raw (no band)"), QString());
        const auto& current = props.edges[static_cast<std::size_t>(side)];
        for (const auto& band : project.libraries.edgeBands) {
            edge->addItem(tr("%1 (%2 mm)").arg(generatedText(band.name), QString::number(band.thickness)),
                          QString::fromStdString(band.id.str()));
            if (current && *current == band.id) edge->setCurrentIndex(edge->count() - 1);
        }
        connect(edge, &QComboBox::activated, this, [edge, side, apply] {
            const QString id = edge->currentData().toString();
            apply([&](project::PanelProperties& p) {
                p.edges[static_cast<std::size_t>(side)] =
                    id.isEmpty() ? std::nullopt : std::optional<domain::EdgeBandId>(domain::EdgeBandId(id.toStdString()));
            });
        });
        form->addRow(tr("Edge %1:").arg(QString::fromLatin1(domain::toString(side))), edge);
    }

    auto* grain = narrowCombo(this);
    grain->setObjectName(QStringLiteral("panelGrain"));
    grain->addItem(tr("automatic (from the material)"), kGrainAuto);
    for (const auto g : {domain::GrainDirection::None, domain::GrainDirection::AlongLength, domain::GrainDirection::AlongWidth}) {
        grain->addItem(grainText(g), static_cast<int>(g));
        if (props.grain && *props.grain == g) grain->setCurrentIndex(grain->count() - 1);
    }
    connect(grain, &QComboBox::activated, this, [grain, apply] {
        const int v = grain->currentData().toInt();
        apply([&](project::PanelProperties& p) {
            p.grain = v == kGrainAuto ? std::nullopt : std::optional<domain::GrainDirection>(static_cast<domain::GrainDirection>(v));
        });
    });
    form->addRow(tr("Grain:"), grain);

    const project::Resolved* resolved = session_.resolved();
    const domain::Part* part = resolved ? panelItemPart(project, *resolved, itemId_) : nullptr;
    if (part != nullptr) {
        const PanelSizeFacts facts = panelSizeFacts(*part, resolved->model);
        auto* finished = new QLabel(facts.finishedText, this);
        finished->setObjectName(QStringLiteral("panelFinishedSize"));
        auto* cut = new QLabel(facts.cutText, this);
        cut->setObjectName(QStringLiteral("panelCutSize"));
        form->addRow(tr("Finished size:"), finished);
        form->addRow(tr("Cut size:"), cut);
    }
    form->addRow(error_);

    const std::size_t count = item->panel()->operations.size();
    machiningForm->addRow(tr("User machining:"),
                          new QLabel(tr("%n operation(s)", nullptr, static_cast<int>(count)), machiningBox_));
    auto* buttons = new QHBoxLayout;
    auto* machining = new QPushButton(tr("Machining…"), machiningBox_);
    machining->setObjectName(QStringLiteral("panelMachiningButton"));
    auto* copy = new QPushButton(tr("Copy to panels…"), machiningBox_);
    copy->setEnabled(count > 0);
    connect(machining, &QPushButton::clicked, this, &PanelPropertiesBox::openMachining);
    connect(copy, &QPushButton::clicked, this, &PanelPropertiesBox::openCopy);
    buttons->addWidget(machining);
    buttons->addWidget(copy);
    buttons->addStretch(1);
    machiningForm->addRow(buttons);
}

void PanelPropertiesBox::openMachining() {
    // The inspector rebuilds on projectChanged: parent the dialog to the window, not to this box.
    PanelMachiningDialog dialog(session_, itemId_, window());
    dialog.exec();
}

void PanelPropertiesBox::openCopy() {
    const project::Resolved* resolved = session_.resolved();
    if (resolved == nullptr) return;
    const std::vector<std::string> targets = sameSizePanels(session_.project(), *resolved, itemId_);
    QDialog dialog(window());
    dialog.setWindowTitle(tr("Copy machining to panels"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* list = new QListWidget(&dialog);
    for (const auto& id : targets) {
        const project::Item* item = session_.project().findItem(id);
        auto* row = new QListWidgetItem(QStringLiteral("%1 (%2)").arg(QString::fromStdString(item->name()), QString::fromStdString(id)), list);
        row->setFlags(row->flags() | Qt::ItemIsUserCheckable);
        row->setCheckState(Qt::Unchecked);
        row->setData(Qt::UserRole, QString::fromStdString(id));
    }
    layout->addWidget(new QLabel(targets.empty() ? tr("No other panel has the same finished size.")
                                                 : tr("Panels of the same finished size:"),
                                 &dialog));
    layout->addWidget(list);
    auto* replace = new QRadioButton(tr("Replace their user machining"), &dialog);
    auto* append = new QRadioButton(tr("Add to their user machining"), &dialog);
    replace->setChecked(true);
    layout->addWidget(replace);
    layout->addWidget(append);
    auto* error = makeErrorLabel(&dialog);
    layout->addWidget(error);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(box);
    connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    Session& session = session_; // `this` may be rebuilt by the inspector while the dialog runs
    const std::string source = itemId_;
    connect(box, &QDialogButtonBox::accepted, &dialog, [&dialog, list, append, error, &session, source] {
        std::vector<std::string> chosen;
        for (int i = 0; i < list->count(); ++i)
            if (list->item(i)->checkState() == Qt::Checked) chosen.push_back(list->item(i)->data(Qt::UserRole).toString().toStdString());
        auto r = session.execute(project::commands::copyPanelOperations(
            source, chosen, append->isChecked() ? project::CopyMode::Append : project::CopyMode::Replace));
        if (!r) return showError(error, engineText(r.error().message));
        dialog.accept();
    });
    dialog.exec();
}

} // namespace fos::app::gui
