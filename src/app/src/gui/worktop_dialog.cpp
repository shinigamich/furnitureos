// SPDX-License-Identifier: AGPL-3.0-only
#include "worktop_dialog.hpp"
#include "theme_manager.hpp"

#include "fos/app/session.hpp"

#include <QCoreApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTreeWidget>

#include <algorithm>
#include <QVBoxLayout>

namespace fos::app::gui {
namespace {

enum CutoutColumn { ColKind, ColCenter, ColLength, ColDepth, ColRadius, ColSetback, ColRun, ColCount };

QDoubleSpinBox* lengthBox(double min, double max, double value, QWidget* parent) {
    auto* box = new QDoubleSpinBox(parent);
    box->setRange(min, max);
    box->setDecimals(1);
    box->setSuffix(QCoreApplication::translate("fos::app::gui::WorktopDialog", " mm"));
    box->setValue(value);
    box->setKeyboardTracking(false);
    return box;
}

QDoubleSpinBox* cellBox(QTableWidget* table, int row, int column) {
    return qobject_cast<QDoubleSpinBox*>(table->cellWidget(row, column));
}

} // namespace

WorktopDialog::WorktopDialog(const project::Project& project, const Selection& selection, QWidget* parent,
                             const project::StoredKitchenBuild* edit)
    : QDialog(parent), editing_(edit != nullptr && edit->worktop.has_value()),
      project_(editing_ ? project::withoutItems(project, edit->pieceIds) : project) {
    setWindowTitle(editing_ ? tr("Edit worktop") : tr("Add worktop"));
    setObjectName(QStringLiteral("worktopDialog"));
    // Engine defaults, or the stored request of the worktop being edited.
    const project::WorktopRequest defaults = editing_ ? *edit->worktop : project::WorktopRequest{};
    base_ = editing_ ? defaults : defaultWorktopRequest(project, {});
    const project::WorktopCorner corner = defaults.corner.value_or(project::WorktopCorner{});
    std::vector<std::string> stored = defaults.itemIds;
    stored.insert(stored.end(), corner.itemIds.begin(), corner.itemIds.end());

    // --- cabinets
    cabinets_ = new QListWidget(this);
    cabinets_->setObjectName(QStringLiteral("worktopCabinets"));
    for (const auto& row : worktopCabinetRows(project, selection)) {
        auto* item = new QListWidgetItem(row.label, cabinets_);
        item->setData(Qt::UserRole, QString::fromStdString(row.id));
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        const bool checked =
            editing_ ? std::find(stored.begin(), stored.end(), row.id) != stored.end() : row.checked;
        item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
    }
    auto* cabinetBox = new QGroupBox(tr("Cabinets of the run (first checked = reference)"), this);
    auto* cabinetLayout = new QVBoxLayout(cabinetBox);
    cabinetLayout->addWidget(cabinets_);

    // --- material and edges
    material_ = new QComboBox(this);
    for (const auto& c : worktopMaterialChoices(project)) material_->addItem(c.text, QString::fromStdString(c.id));
    band_ = new QComboBox(this);
    for (const auto& c : worktopBandChoices(project)) band_->addItem(c.text, QString::fromStdString(c.id));
    bandFront_ = new QCheckBox(tr("Front edge"), this);
    bandFront_->setChecked(defaults.bandFront);
    bandBack_ = new QCheckBox(tr("Back edge"), this);
    bandBack_->setChecked(defaults.bandBack);
    bandLeft_ = new QCheckBox(tr("Left end"), this);
    bandLeft_->setChecked(defaults.bandLeftEnd);
    bandRight_ = new QCheckBox(tr("Right end"), this);
    bandRight_->setChecked(defaults.bandRightEnd);
    auto* bandFlags = new QHBoxLayout;
    for (QCheckBox* box : {bandFront_, bandBack_, bandLeft_, bandRight_}) bandFlags->addWidget(box);
    bandFlags->addStretch();

    // --- sizes (ranges = the engine's documented ranges)
    frontOverhang_ = lengthBox(0, 300, defaults.frontOverhang, this);
    leftOverhang_ = lengthBox(0, 1000, defaults.leftOverhang, this);
    rightOverhang_ = lengthBox(0, 1000, defaults.rightOverhang, this);
    backGap_ = lengthBox(0, 100, defaults.backGap, this);
    maxPiece_ = lengthBox(0, 100000, 0, this);
    maxPiece_->setSpecialValueText(tr("Stock length"));

    if (editing_) {
        const auto pick = [](QComboBox* box, const std::string& id) {
            const int i = box->findData(QString::fromStdString(id));
            box->setCurrentIndex(i < 0 ? 0 : i);
        };
        pick(material_, defaults.materialId);
        pick(band_, defaults.frontBandId);
        if (defaults.maxPieceLength) maxPiece_->setValue(*defaults.maxPieceLength);
        if (defaults.corner) {
            leftOverhang_->setValue(corner.firstEndOverhang);
            rightOverhang_->setValue(corner.endOverhang);
            bandLeft_->setChecked(corner.bandFirstEnd);
            bandRight_->setChecked(corner.bandEnd);
        }
    }

    // --- second run of an L-shaped top
    through_ = new QComboBox(this);
    through_->setObjectName(QStringLiteral("worktopThrough"));
    through_->addItem(tr("Run 1 (the first checked cabinet's)"));
    through_->addItem(tr("Run 2"));
    through_->setCurrentIndex(corner.secondRunsThrough ? 1 : 0);
    secondFrontOverhang_ = lengthBox(0, 300, corner.frontOverhang, this);
    cornerBox_ = new QGroupBox(tr("L-shaped top: butt joint, no mitre, no connector bolts"), this);
    auto* cornerForm = new QFormLayout(cornerBox_);
    cornerForm->addRow(tr("Runs through to the wall:"), through_);
    cornerForm->addRow(tr("Front overhang, run 2:"), secondFrontOverhang_);

    auto* form = new QFormLayout;
    form->addRow(tr("Material:"), material_);
    form->addRow(tr("Edge band:"), band_);
    form->addRow(tr("Banded edges:"), bandFlags);
    form->addRow(tr("Front overhang:"), frontOverhang_);
    leftOverhangLabel_ = new QLabel(tr("Left overhang:"), this);
    rightOverhangLabel_ = new QLabel(tr("Right overhang:"), this);
    form->addRow(leftOverhangLabel_, leftOverhang_);
    form->addRow(rightOverhangLabel_, rightOverhang_);
    form->addRow(tr("Gap to the wall:"), backGap_);
    form->addRow(tr("Longest piece:"), maxPiece_);

    // --- cut-outs
    cutouts_ = new QTableWidget(0, ColCount, this);
    cutouts_->setObjectName(QStringLiteral("worktopCutouts"));
    cutouts_->setHorizontalHeaderLabels({tr("Kind"), tr("Centre x"), tr("Length"), tr("Depth"), tr("Corner radius"),
                                         tr("Front setback"), tr("Run")});
    cutouts_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    cutouts_->setSelectionBehavior(QAbstractItemView::SelectRows);
    cutouts_->setToolTip(tr("Centre x is measured from the left face of the leftmost cabinet. "
                            "Front setback: distance from the finished front edge; minimum = centred in depth."));
    auto* addCutout = new QPushButton(tr("Add cut-out"), this);
    auto* removeCutout = new QPushButton(tr("Remove cut-out"), this);
    auto* cutoutButtons = new QHBoxLayout;
    cutoutButtons->addWidget(addCutout);
    cutoutButtons->addWidget(removeCutout);
    cutoutButtons->addStretch();
    auto* cutoutBox = new QGroupBox(tr("Cut-outs (sink, hob)"), this);
    auto* cutoutLayout = new QVBoxLayout(cutoutBox);
    cutoutLayout->addWidget(cutouts_);
    cutoutLayout->addLayout(cutoutButtons);
    auto* rulesNote = new QLabel(tr("Minimum distances are rules of thumb (%1 mm to the front and back edges, %2 mm to a "
                                    "free end, %3 mm to a joint, %4 mm between cut-outs), not a standard: always check "
                                    "the installation sheet of the sink or hob.")
                                     .arg(base_.rules.minEdgeDistance)
                                     .arg(base_.rules.minEndDistance)
                                     .arg(base_.rules.minJointDistance)
                                     .arg(base_.rules.minCutoutGap),
                                 this);
    rulesNote->setWordWrap(true);
    cutoutLayout->addWidget(rulesNote);

    // --- preview
    previewText_ = new QPlainTextEdit(this);
    previewText_->setObjectName(QStringLiteral("worktopPreview"));
    previewText_->setReadOnly(true);
    errorLabel_ = new QLabel(this);
    errorLabel_->setObjectName(QStringLiteral("worktopError"));
    errorLabel_->setWordWrap(true);
    setTextRole(errorLabel_, TextRole::Error);
    auto* previewBox = new QGroupBox(tr("Preview"), this);
    auto* previewLayout = new QVBoxLayout(previewBox);
    previewLayout->addWidget(previewText_);
    previewLayout->addWidget(errorLabel_);

    buttons_ = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons_, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* left = new QVBoxLayout;
    left->addWidget(cabinetBox);
    left->addLayout(form);
    left->addWidget(cornerBox_);
    if (editing_ && !edit->handEdits.empty()) {
        auto* warning = new QLabel(handEditLines(edit->handEdits).join(QLatin1Char('\n')), this);
        warning->setWordWrap(true);
        setTextRole(warning, TextRole::Error);
        replaceEdited_ = new QCheckBox(tr("Replace the pieces changed by hand"), this);
        replaceEdited_->setObjectName(QStringLiteral("worktopReplaceEdited"));
        left->addWidget(warning);
        left->addWidget(replaceEdited_);
        connect(replaceEdited_, &QCheckBox::toggled, this, [this] { updatePreview(); });
    }
    auto* right = new QVBoxLayout;
    right->addWidget(cutoutBox, 1);
    right->addWidget(previewBox, 1);
    auto* columns = new QHBoxLayout;
    columns->addLayout(left);
    columns->addLayout(right, 1);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(columns);
    layout->addWidget(buttons_);

    // --- live preview
    auto refresh = [this] { updatePreview(); };
    connect(cabinets_, &QListWidget::itemChanged, this, refresh);
    connect(material_, &QComboBox::currentIndexChanged, this, refresh);
    connect(band_, &QComboBox::currentIndexChanged, this, refresh);
    connect(through_, &QComboBox::currentIndexChanged, this, refresh);
    for (QCheckBox* box : {bandFront_, bandBack_, bandLeft_, bandRight_}) connect(box, &QCheckBox::toggled, this, refresh);
    for (QDoubleSpinBox* box :
         {frontOverhang_, leftOverhang_, rightOverhang_, backGap_, maxPiece_, secondFrontOverhang_})
        connect(box, &QDoubleSpinBox::valueChanged, this, refresh);
    connect(addCutout, &QPushButton::clicked, this, [this] {
        // A common 780 x 480 sink size as a starting point, at the middle of the worktop.
        project::WorktopCutout c;
        c.length = 780;
        c.depth = 480;
        c.centerX = preview_.ok ? preview_.middleX : c.length;
        addCutoutRow(c);
        updatePreview();
    });
    connect(removeCutout, &QPushButton::clicked, this, [this] {
        const int row = cutouts_->currentRow();
        if (row < 0) return;
        cutouts_->removeRow(row);
        updatePreview();
    });
    resize(1040, 700);
    for (const auto& c : defaults.cutouts) addCutoutRow(c, 0);
    for (const auto& c : corner.cutouts) addCutoutRow(c, 1);
    updatePreview();
}

void WorktopDialog::addCutoutRow(const project::WorktopCutout& cutout, int run) {
    const int row = cutouts_->rowCount();
    cutouts_->insertRow(row);
    auto* kind = new QComboBox(cutouts_);
    for (auto k : worktopCutoutKinds()) {
        kind->addItem(worktopCutoutKindTitle(k), static_cast<int>(k));
        if (k == cutout.kind) kind->setCurrentIndex(kind->count() - 1);
    }
    cutouts_->setCellWidget(row, ColKind, kind);
    connect(kind, &QComboBox::currentIndexChanged, this, [this] { updatePreview(); });
    auto put = [&](int column, double min, double max, double value) {
        auto* box = lengthBox(min, max, value, cutouts_);
        cutouts_->setCellWidget(row, column, box);
        connect(box, &QDoubleSpinBox::valueChanged, this, [this] { updatePreview(); });
        return box;
    };
    put(ColCenter, -100000, 100000, cutout.centerX);
    put(ColLength, 1, 10000, cutout.length);
    put(ColDepth, 1, 10000, cutout.depth);
    put(ColRadius, 0, 5000, cutout.cornerRadius);
    put(ColSetback, 0, 10000, cutout.frontSetback.value_or(0))->setSpecialValueText(tr("Centred"));
    auto* runBox = new QComboBox(cutouts_);
    runBox->addItems({QStringLiteral("1"), QStringLiteral("2")});
    runBox->setCurrentIndex(run);
    cutouts_->setCellWidget(row, ColRun, runBox);
    connect(runBox, &QComboBox::currentIndexChanged, this, [this] { updatePreview(); });
}

std::vector<std::string> WorktopDialog::checkedCabinets() const {
    std::vector<std::string> checked;
    for (int i = 0; i < cabinets_->count(); ++i) {
        const QListWidgetItem* item = cabinets_->item(i);
        if (item->checkState() == Qt::Checked) checked.push_back(item->data(Qt::UserRole).toString().toStdString());
    }
    // Keep the order the edited worktop was made with: its first cabinet is the reference of run 1.
    std::vector<std::string> ordered = base_.itemIds;
    if (base_.corner) ordered.insert(ordered.end(), base_.corner->itemIds.begin(), base_.corner->itemIds.end());
    std::vector<std::string> out;
    for (const std::string& id : ordered)
        if (std::find(checked.begin(), checked.end(), id) != checked.end()) out.push_back(id);
    for (const std::string& id : checked)
        if (std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
    return out;
}

project::WorktopRequest WorktopDialog::request() const {
    project::WorktopRequest r = base_;
    r.itemIds = checkedCabinets();
    r.materialId = material_->currentData().toString().toStdString();
    r.frontBandId = band_->currentData().toString().toStdString();
    r.bandFront = bandFront_->isChecked();
    r.bandBack = bandBack_->isChecked();
    r.bandLeftEnd = bandLeft_->isChecked();
    r.bandRightEnd = bandRight_->isChecked();
    r.frontOverhang = frontOverhang_->value();
    r.leftOverhang = leftOverhang_->value();
    r.rightOverhang = rightOverhang_->value();
    r.backGap = backGap_->value();
    r.maxPieceLength = maxPiece_->value() > 0 ? std::optional<double>(maxPiece_->value()) : std::nullopt;
    r.cutouts.clear();
    project::WorktopCorner corner;
    corner.frontOverhang = secondFrontOverhang_->value();
    corner.firstEndOverhang = leftOverhang_->value();
    corner.endOverhang = rightOverhang_->value();
    corner.bandFirstEnd = bandLeft_->isChecked();
    corner.bandEnd = bandRight_->isChecked();
    corner.secondRunsThrough = through_->currentIndex() == 1;
    splitWorktopRuns(project_, r, corner);
    for (int row = 0; row < cutouts_->rowCount(); ++row) {
        project::WorktopCutout c;
        if (auto* kind = qobject_cast<QComboBox*>(cutouts_->cellWidget(row, ColKind)))
            c.kind = static_cast<project::WorktopCutoutKind>(kind->currentData().toInt());
        c.centerX = cellBox(cutouts_, row, ColCenter)->value();
        c.length = cellBox(cutouts_, row, ColLength)->value();
        c.depth = cellBox(cutouts_, row, ColDepth)->value();
        c.cornerRadius = cellBox(cutouts_, row, ColRadius)->value();
        const double setback = cellBox(cutouts_, row, ColSetback)->value();
        if (setback > 0) c.frontSetback = setback;
        const auto* run = qobject_cast<QComboBox*>(cutouts_->cellWidget(row, ColRun));
        if (r.corner && run != nullptr && run->currentIndex() == 1)
            r.corner->cutouts.push_back(c);
        else
            r.cutouts.push_back(c);
    }
    return r;
}

void WorktopDialog::updatePreview() {
    band_->setEnabled(bandFront_->isChecked());
    const project::WorktopRequest current = request();
    const bool corner = current.corner.has_value();
    cornerBox_->setVisible(corner);
    cutouts_->setColumnHidden(ColRun, !corner);
    leftOverhangLabel_->setText(corner ? tr("End overhang, run 1:") : tr("Left overhang:"));
    rightOverhangLabel_->setText(corner ? tr("End overhang, run 2:") : tr("Right overhang:"));
    bandLeft_->setText(corner ? tr("End of run 1") : tr("Left end"));
    bandRight_->setText(corner ? tr("End of run 2") : tr("Right end"));
    preview_ = worktopPreview(project_, current);
    previewText_->setPlainText(preview_.text);
    errorLabel_->setText(preview_.error);
    errorLabel_->setVisible(!preview_.ok);
    QPushButton* ok = buttons_->button(QDialogButtonBox::Ok);
    ok->setEnabled(preview_.ok && (replaceEdited_ == nullptr || replaceEdited_->isChecked()));
    ok->setToolTip(preview_.ok ? QString() : preview_.error);
}

KitchenUpdateDialog::KitchenUpdateDialog(const project::Project& project, QWidget* parent)
    : QDialog(parent), rows_(kitchenUpdateRows(project)) {
    std::set<std::string> grow;
    for (const KitchenUpdateRow& row : rows_)
        if (!row.neighbours.isEmpty()) grow.insert(row.key);
    extended_ = grow.empty() ? rows_ : kitchenUpdateRows(project, grow);
    setWindowTitle(tr("Update worktops and plinths"));
    setObjectName(QStringLiteral("kitchenUpdateDialog"));
    auto* intro = new QLabel(tr("Worktops and plinths are rebuilt over their cabinets with the settings they were made "
                                "with. Sinks and hobs stay over their cabinets."),
                             this);
    intro->setWordWrap(true);
    tree_ = new QTreeWidget(this);
    tree_->setObjectName(QStringLiteral("kitchenUpdateTree"));
    tree_->setHeaderLabels({tr("Worktop or plinth"), tr("Length now"), tr("New length"), tr("State")});
    tree_->setWordWrap(true);
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const KitchenUpdateRow& row = rows_[i];
        auto* top = new QTreeWidgetItem(tree_, {row.name, QString(), QString(), row.state});
        for (const bool extended : {false, true}) {
            if (extended && row.neighbours.isEmpty()) continue;
            for (const auto& piece : (extended ? extended_[i] : row).pieces)
                (new QTreeWidgetItem(top, {piece.name, piece.before, piece.after}))->setData(0, kExtendedPiece, extended);
        }
        const auto addBox = [&](const QString& text, int role) {
            auto* box = new QTreeWidgetItem(top, {text});
            box->setToolTip(0, text);
            box->setData(0, role, static_cast<int>(i));
            box->setFlags(box->flags() | Qt::ItemIsUserCheckable);
            box->setCheckState(0, Qt::Unchecked);
            box->setFirstColumnSpanned(true);
        };
        if (!row.adapt.isEmpty()) addBox(row.adapt, kAdaptRole);
        if (!row.neighbours.isEmpty())
            addBox(tr("Also cover the cabinets beside it: %1").arg(row.neighbours.join(QStringLiteral(", "))), kExtendRole);
        for (const QString& line : row.handEdits) {
            auto* note = new QTreeWidgetItem(top, {line});
            note->setFirstColumnSpanned(true);
            note->setToolTip(0, line);
        }
        if ((row.updatable || extended_[i].updatable) && !row.handEdits.isEmpty())
            addBox(tr("Overwrite the changes made by hand (otherwise left as it is)"), kOverwriteRole);
        top->setExpanded(true);
    }
    for (int column = 0; column < 3; ++column) tree_->resizeColumnToContents(column);
    buttons_ = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons_->button(QDialogButtonBox::Ok)->setText(tr("Update"));
    connect(buttons_, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(tree_, &QTreeWidget::itemChanged, this, [this] { refresh(); });
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(intro);
    layout->addWidget(tree_, 1);
    layout->addWidget(buttons_);
    resize(960, 480);
    refresh();
}

std::set<std::string> KitchenUpdateDialog::ticked(int role) const {
    std::set<std::string> out;
    for (int t = 0; t < tree_->topLevelItemCount(); ++t) {
        const QTreeWidgetItem* top = tree_->topLevelItem(t);
        for (int c = 0; c < top->childCount(); ++c) {
            const QTreeWidgetItem* child = top->child(c);
            if (child->data(0, role).isValid() && child->checkState(0) == Qt::Checked)
                out.insert(rows_[static_cast<std::size_t>(child->data(0, role).toInt())].key);
        }
    }
    return out;
}

void KitchenUpdateDialog::refresh() {
    const std::set<std::string> agreed = overwrite(), grown = extend(), rebuilt = adapt();
    const QSignalBlocker block(tree_); // the texts set here are not user input
    bool any = false;
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const bool extended = grown.count(rows_[i].key) != 0;
        const KitchenUpdateRow& row = extended ? extended_[i] : rows_[i];
        QTreeWidgetItem* top = tree_->topLevelItem(static_cast<int>(i));
        const bool waits = !row.adapt.isEmpty() && rebuilt.count(row.key) == 0; // for the user's agreement
        const QString state = row.adapt.isEmpty() || waits ? row.state : tr("Will be updated");
        top->setText(3, state);
        top->setToolTip(3, state);
        for (int c = 0; c < top->childCount(); ++c)
            if (const QVariant piece = top->child(c)->data(0, kExtendedPiece); piece.isValid())
                top->child(c)->setHidden(piece.toBool() != extended);
        any = any || (row.updatable && !waits && (row.handEdits.isEmpty() || agreed.count(row.key) != 0));
    }
    buttons_->button(QDialogButtonBox::Ok)->setEnabled(any);
}

} // namespace fos::app::gui
