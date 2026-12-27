// SPDX-License-Identifier: AGPL-3.0-only
#include "joint_dialog.hpp"

#include "fos/app/engine_text.hpp"
#include "fos/app/session.hpp"

#include <QAction>
#include <QComboBox>
#include <QMenu>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace fos::app::gui {
namespace {
enum Column { ColA, ColB, ColContact, ColConnector, ColPreview, ColCount };
constexpr project::ConnectorType kAllTypes[] = {project::ConnectorType::None,     project::ConnectorType::Confirmat,
                                                project::ConnectorType::Dowel,    project::ConnectorType::CamLock,
                                                project::ConnectorType::ShelfPin, project::ConnectorType::Screw};
} // namespace

ConnectPanelsDialog::ConnectPanelsDialog(Session& session, std::vector<std::string> items, QWidget* parent)
    : QDialog(parent), session_(session), items_(std::move(items)) {
    setWindowTitle(tr("Connect panels"));
    setObjectName(QStringLiteral("connectPanelsDialog"));
    auto* layout = new QVBoxLayout(this);
    auto* top = new QHBoxLayout;
    top->addWidget(new QLabel(tr("Contact tolerance:"), this));
    tolerance_ = new QDoubleSpinBox(this);
    tolerance_->setRange(0.05, 50);
    tolerance_->setDecimals(2);
    tolerance_->setSuffix(tr(" mm"));
    tolerance_->setValue(project::kDefaultContactTolerance);
    tolerance_->setToolTip(tr("Largest gap or overlap between two surfaces that still counts as contact"));
    top->addWidget(tolerance_);
    auto* detectButton = new QPushButton(tr("Detect again"), this);
    top->addWidget(detectButton);
    top->addStretch();
    top->addWidget(new QLabel(tr("Apply to all:"), this));
    all_ = new QComboBox(this);
    for (auto t : kAllTypes) all_->addItem(connectorTypeText(t), static_cast<int>(t));
    top->addWidget(all_);
    auto* allButton = new QPushButton(tr("Apply"), this);
    allButton->setObjectName(QStringLiteral("applyToAll"));
    top->addWidget(allButton);
    layout->addLayout(top);

    table_ = new QTableWidget(0, ColCount, this);
    table_->setHorizontalHeaderLabels({tr("Panel A"), tr("Panel B"), tr("Contact"), tr("Connector"), tr("Preview")});
    table_->horizontalHeader()->setSectionResizeMode(ColContact, QHeaderView::Stretch);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(table_);
    total_ = new QLabel(this);
    layout->addWidget(total_);
    auto* note = new QLabel(tr("Connector counts follow a rule of thumb (2 up to 400 mm, one more per started "
                               "300 mm, 50 mm from the ends). Fittings are generic; check the data of the "
                               "fittings you use."),
                            this);
    note->setWordWrap(true);
    layout->addWidget(note);
    error_ = new QLabel(this);
    error_->setWordWrap(true);
    error_->setStyleSheet(QStringLiteral("color: #c0392b;"));
    error_->hide();
    layout->addWidget(error_);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    layout->addWidget(buttons);
    resize(900, 480);

    connect(buttons, &QDialogButtonBox::accepted, this, &ConnectPanelsDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(detectButton, &QPushButton::clicked, this, &ConnectPanelsDialog::detect);
    connect(allButton, &QPushButton::clicked, this, &ConnectPanelsDialog::applyToAll);
    connect(table_, &QTableWidget::itemSelectionChanged, this, &ConnectPanelsDialog::highlightRow);
    detect();
}

void ConnectPanelsDialog::detect() {
    rows_.clear();
    table_->setRowCount(0);
    if (const project::Resolved* r = session_.resolved())
        rows_ = jointRows(session_.project(), *r, items_, tolerance_->value());
    table_->setRowCount(static_cast<int>(rows_.size()));
    for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
        const JointRow& row = rows_[static_cast<std::size_t>(i)];
        table_->setItem(i, ColA, new QTableWidgetItem(row.panelA));
        table_->setItem(i, ColB, new QTableWidgetItem(row.panelB));
        table_->setItem(i, ColContact, new QTableWidgetItem(row.description));
        table_->setItem(i, ColPreview, new QTableWidgetItem);
        auto* combo = new QComboBox(table_);
        for (auto t : connectorChoices(row.contact.kind)) combo->addItem(connectorTypeText(t), static_cast<int>(t));
        combo->setCurrentIndex(std::max(0, combo->findData(static_cast<int>(row.settings.type))));
        connect(combo, &QComboBox::currentIndexChanged, this, &ConnectPanelsDialog::updatePreview);
        table_->setCellWidget(i, ColConnector, combo);
    }
    if (rows_.empty())
        total_->setText(items_.empty() ? tr("No touching panels found in the project.")
                                       : tr("No touching panels found among the selected items."));
    updatePreview();
}

std::vector<project::ConnectorType> ConnectPanelsDialog::chosenTypes() const {
    std::vector<project::ConnectorType> out;
    for (int i = 0; i < table_->rowCount(); ++i) {
        const auto* combo = qobject_cast<QComboBox*>(table_->cellWidget(i, ColConnector));
        out.push_back(static_cast<project::ConnectorType>(combo ? combo->currentData().toInt() : 0));
    }
    return out;
}

void ConnectPanelsDialog::updatePreview() {
    const project::Resolved* r = session_.resolved();
    if (r == nullptr || rows_.empty()) return;
    const auto types = chosenTypes();
    int connectors = 0, holes = 0, problems = 0;
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        JointPreview p;
        if (types[i] != project::ConnectorType::None)
            p = previewJoint(*r, rowJoint(rows_[i], types[i], tolerance_->value()));
        connectors += p.connectors;
        holes += p.holes;
        problems += p.problem.isEmpty() ? 0 : 1;
        auto* item = table_->item(static_cast<int>(i), ColPreview);
        item->setText(types[i] == project::ConnectorType::None ? QStringLiteral("—") : previewText(p));
        item->setToolTip(p.problem);
    }
    total_->setText(tr("%n contact(s): %1 connectors, %2 holes", nullptr, static_cast<int>(rows_.size()))
                        .arg(connectors)
                        .arg(holes) +
                    (problems > 0 ? QStringLiteral(" — ") + tr("%n joint(s) cannot be placed", nullptr, problems)
                                  : QString()));
}

void ConnectPanelsDialog::applyToAll() {
    const int wanted = all_->currentData().toInt();
    for (int i = 0; i < table_->rowCount(); ++i)
        if (auto* combo = qobject_cast<QComboBox*>(table_->cellWidget(i, ColConnector))) {
            const int index = combo->findData(wanted);
            if (index >= 0) combo->setCurrentIndex(index); // rows that do not support the type keep theirs
        }
    updatePreview();
}

void ConnectPanelsDialog::highlightRow() {
    const auto selected = table_->selectionModel()->selectedRows();
    if (selected.isEmpty()) return;
    const auto& c = rows_[static_cast<std::size_t>(selected.front().row())].contact;
    Selection sel;
    sel.itemId = c.a.item;
    if (c.b.item != c.a.item) sel.extraItemIds = {c.b.item};
    session_.setSelection(sel);
}

void ConnectPanelsDialog::accept() {
    auto command = applyJointRows(rows_, chosenTypes(), tolerance_->value());
    if (command) {
        if (auto r = session_.execute(*command); !r) {
            error_->setText(engineText(r.error().message));
            error_->show();
            return;
        }
    }
    QDialog::accept();
}

QAction* addConnectPanelsAction(QMenu* menu, Session& session, QWidget* window, QWidget* contextHost) {
    auto* action = new QAction(ConnectPanelsDialog::tr("Co&nnect panels…"), window);
    action->setObjectName(QStringLiteral("connectPanels"));
    action->setToolTip(ConnectPanelsDialog::tr("Find touching panels and connect them with confirmats, dowels, cam locks, "
                                               "shelf pins or screws"));
    QObject::connect(action, &QAction::triggered, window, [&session, window] {
        const auto items = session.selection().allItems();
        ConnectPanelsDialog dialog(session, items.size() >= 2 ? items : std::vector<std::string>{}, window);
        dialog.exec();
    });
    menu->addAction(action);
    if (contextHost != nullptr) {
        contextHost->setContextMenuPolicy(Qt::ActionsContextMenu);
        contextHost->addAction(action);
    }
    return action;
}

} // namespace fos::app::gui
