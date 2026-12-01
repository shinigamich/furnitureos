// SPDX-License-Identifier: AGPL-3.0-only
#include "panel_ops_dialog.hpp"

#include "inspector_panel.hpp"
#include "enum_text.hpp"
#include "fos/app/session.hpp"
#include "panel_ops_preview.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QVBoxLayout>

#include <functional>

namespace fos::app::gui {
namespace {

using project::FaceAxis;
using project::HoleRow;
using project::PanelGroove;
using project::PanelOperation;
using project::RectPocket;

constexpr domain::Face kFaces[] = {domain::Face::A, domain::Face::B, domain::Face::L1,
                                   domain::Face::L2, domain::Face::W1, domain::Face::W2};

QDoubleSpinBox* numberBox(double value, double min, QWidget* parent) {
    auto* box = new QDoubleSpinBox(parent);
    box->setDecimals(2);
    box->setRange(min, 100000);
    box->setSuffix(QStringLiteral(" mm"));
    box->setValue(value);
    box->setKeyboardTracking(false);
    return box;
}

} // namespace

PanelMachiningDialog::PanelMachiningDialog(Session& session, std::string itemId, QWidget* parent)
    : QDialog(parent), session_(session), itemId_(std::move(itemId)) {
    setObjectName(QStringLiteral("panelMachiningDialog"));
    const project::Item* item = session_.project().findItem(itemId_);
    setWindowTitle(tr("Machining of %1").arg(item ? QString::fromStdString(item->name()) : QString()));
    if (item && item->panel()) {
        ops_ = item->panel()->operations;
        partId_ = item->panel()->panel.id.str();
    }
    if (auto part = project::panelPart(session_.project(), itemId_)) {
        length_ = part.value().length;
        width_ = part.value().width;
        thickness_ = part.value().thickness;
    }

    auto* layout = new QVBoxLayout(this);
    auto* top = new QHBoxLayout;
    viewFace_ = new QComboBox(this);
    viewFace_->addItem(tr("Face A (top)"), static_cast<int>(domain::Face::A));
    viewFace_->addItem(tr("Face B (bottom)"), static_cast<int>(domain::Face::B));
    grid_ = numberBox(1.0, 0.0, this);
    grid_->setToolTip(tr("Clicks in the preview snap to this grid (0 = no snapping)."));
    top->addWidget(new QLabel(tr("View:"), this));
    top->addWidget(viewFace_);
    top->addWidget(new QLabel(tr("Snap grid:"), this));
    top->addWidget(grid_);
    top->addStretch(1);
    layout->addLayout(top);

    auto* split = new QSplitter(Qt::Horizontal, this);
    preview_ = new PanelFacePreview(split);
    split->addWidget(preview_);
    auto* side = new QWidget(split);
    auto* sideLayout = new QVBoxLayout(side);
    list_ = new QListWidget(side);
    list_->setObjectName(QStringLiteral("panelOperationList"));
    sideLayout->addWidget(list_, 1);
    auto* addRow = new QHBoxLayout;
    const std::pair<QString, PanelOpKind> adds[] = {{tr("Hole"), PanelOpKind::Hole},
                                                    {tr("Hole row"), PanelOpKind::HoleRow},
                                                    {tr("Groove"), PanelOpKind::Groove},
                                                    {tr("Pocket"), PanelOpKind::Pocket}};
    for (const auto& [text, kind] : adds) {
        auto* b = new QPushButton(tr("+ %1").arg(text), side);
        connect(b, &QPushButton::clicked, this, [this, k = kind] { addOperation(k); });
        addRow->addWidget(b);
    }
    sideLayout->addLayout(addRow);
    auto* editRow = new QHBoxLayout;
    auto* remove = new QPushButton(tr("Remove"), side);
    auto* mirrorL = new QPushButton(tr("Mirror end to end"), side);
    auto* mirrorW = new QPushButton(tr("Mirror side to side"), side);
    mirrorL->setToolTip(tr("Mirror all operations across the panel centre along its length (x = L/2)."));
    mirrorW->setToolTip(tr("Mirror all operations across the panel centre across its width (y = W/2)."));
    connect(remove, &QPushButton::clicked, this, &PanelMachiningDialog::removeSelected);
    connect(mirrorL, &QPushButton::clicked, this, [this] { mirror(project::MirrorPlane::Length); });
    connect(mirrorW, &QPushButton::clicked, this, [this] { mirror(project::MirrorPlane::Width); });
    editRow->addWidget(remove);
    editRow->addWidget(mirrorL);
    editRow->addWidget(mirrorW);
    sideLayout->addLayout(editRow);
    auto* formBox = new QGroupBox(tr("Selected operation"), side);
    auto* formBoxLayout = new QVBoxLayout(formBox);
    formHost_ = new QWidget(formBox);
    formBoxLayout->addWidget(formHost_);
    sideLayout->addWidget(formBox);
    split->addWidget(side);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    layout->addWidget(split, 1);

    auto* hint = new QLabel(tr("Positions are face coordinates in mm from the panel's origin corner (u along the "
                               "length, v along the width; edge faces: v across the thickness). Click the preview to "
                               "move the selected operation. Free-form cut-outs: use the Shape section of the panel."),
                            this);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    layout->addWidget(new QLabel(tr("Machining check:"), this));
    problems_ = new QListWidget(this);
    problems_->setObjectName(QStringLiteral("panelOperationProblems"));
    problems_->setMaximumHeight(110);
    layout->addWidget(problems_);
    error_ = makeErrorLabel(this);
    layout->addWidget(error_);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &PanelMachiningDialog::commit);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    connect(viewFace_, &QComboBox::currentIndexChanged, this, &PanelMachiningDialog::refresh);
    connect(list_, &QListWidget::currentRowChanged, this, [this] {
        rebuildForm();
        refresh();
    });
    connect(preview_, &PanelFacePreview::clickedAt, this, &PanelMachiningDialog::placeAt);
    resize(980, 640);
    rebuildList();
    rebuildForm();
    refresh();
}

geometry::Vec2 PanelMachiningDialog::extentOf(domain::Face face) const {
    return project::panelFaceExtent(face, length_, width_, thickness_);
}

int PanelMachiningDialog::selectedIndex() const {
    const int row = list_->currentRow();
    return row >= 0 && row < static_cast<int>(ops_.size()) ? row : -1;
}

void PanelMachiningDialog::rebuildList() {
    const int keep = list_->currentRow();
    const QSignalBlocker block(list_);
    list_->clear();
    for (const auto& row : panelOpRows(ops_))
        list_->addItem(QStringLiteral("%1  %2 · %3 · %4").arg(QString::fromStdString(row.id), row.kind, row.face, row.summary));
    list_->setCurrentRow(std::min(keep, list_->count() - 1));
}

void PanelMachiningDialog::refresh() {
    // Text of the rows (values may have changed) without touching the selection.
    const auto rows = panelOpRows(ops_);
    for (int i = 0; i < list_->count() && i < static_cast<int>(rows.size()); ++i) {
        const auto& row = rows[static_cast<std::size_t>(i)];
        list_->item(i)->setText(
            QStringLiteral("%1  %2 · %3 · %4").arg(QString::fromStdString(row.id), row.kind, row.face, row.summary));
    }
    problems_->clear();
    diagnostics_.clear();
    showError(error_, {});
    project::Project copy = session_.project();
    if (project::Item* item = copy.findItem(itemId_); item && item->panel()) item->panel()->operations = ops_;
    auto part = project::panelPart(copy, itemId_);
    if (!part) {
        showError(error_, QString::fromStdString(part.error().message));
        preview_->setPreview({});
        return;
    }
    const auto face = static_cast<domain::Face>(viewFace_->currentData().toInt());
    preview_->setPreview(panelPreview(part.value(), face));
    const int sel = selectedIndex();
    preview_->setSelectedPrefix(sel < 0 ? std::string() : partId_ + "/op.user." + ops_[static_cast<std::size_t>(sel)].id);
    auto diags = project::panelOperationDiagnostics(session_.project(), itemId_, ops_);
    if (!diags) {
        showError(error_, QString::fromStdString(diags.error().message));
        return;
    }
    diagnostics_ = diags.value();
    for (const auto& d : diagnostics_)
        problems_->addItem(QStringLiteral("%1: %2").arg(severityText(d.severity), QString::fromStdString(d.message)));
    if (diagnostics_.empty()) problems_->addItem(tr("No conflicts."));
}

void PanelMachiningDialog::rebuildForm() {
    delete formHost_->layout();
    for (QWidget* w : formHost_->findChildren<QWidget*>(Qt::FindDirectChildrenOnly)) w->deleteLater();
    form_ = new QFormLayout(formHost_);
    const int index = selectedIndex();
    if (index < 0) {
        form_->addRow(new QLabel(tr("Select an operation or add one."), formHost_));
        return;
    }
    const auto i = static_cast<std::size_t>(index);
    auto changed = [this] { refresh(); };
    auto number = [&](const QString& label, double value, double min, std::function<void(PanelOperation&, double)> set) {
        auto* box = numberBox(value, min, formHost_);
        connect(box, &QDoubleSpinBox::valueChanged, this, [this, i, set, changed](double v) {
            if (i < ops_.size()) set(ops_[i], v);
            changed();
        });
        form_->addRow(label, box);
        return box;
    };
    auto check = [&](const QString& label, bool value, std::function<void(PanelOperation&, bool)> set) {
        auto* box = new QCheckBox(label, formHost_);
        box->setChecked(value);
        connect(box, &QCheckBox::toggled, this, [this, i, set, changed](bool v) {
            if (i < ops_.size()) set(ops_[i], v);
            changed();
        });
        form_->addRow(box);
        return box;
    };
    auto setFace = [](PanelOperation& op, domain::Face f) { std::visit([f](auto& s) { s.face = f; }, op.shape); };
    auto* face = new QComboBox(formHost_);
    for (const domain::Face f : kFaces) face->addItem(panelFaceText(f), static_cast<int>(f));
    face->setCurrentIndex(face->findData(static_cast<int>(panelOpFace(ops_[i]))));
    connect(face, &QComboBox::currentIndexChanged, this, [this, i, face, setFace] {
        if (i < ops_.size()) setFace(ops_[i], static_cast<domain::Face>(face->currentData().toInt()));
        refresh();
    });
    form_->addRow(tr("Face:"), face);
    auto axisBox = [&](FaceAxis value, std::function<void(PanelOperation&, FaceAxis)> set) {
        auto* box = new QComboBox(formHost_);
        box->addItem(tr("along u"), static_cast<int>(FaceAxis::U));
        box->addItem(tr("along v"), static_cast<int>(FaceAxis::V));
        box->setCurrentIndex(value == FaceAxis::U ? 0 : 1);
        connect(box, &QComboBox::currentIndexChanged, this, [this, i, box, set] {
            if (i < ops_.size()) set(ops_[i], static_cast<FaceAxis>(box->currentData().toInt()));
            refresh();
        });
        form_->addRow(tr("Direction:"), box);
    };

    PanelOperation& op = ops_[i];
    if (const auto* h = std::get_if<domain::Hole>(&op.shape)) {
        number(tr("Centre u:"), h->u, -100000, [](PanelOperation& o, double v) { std::get<domain::Hole>(o.shape).u = v; });
        number(tr("Centre v:"), h->v, -100000, [](PanelOperation& o, double v) { std::get<domain::Hole>(o.shape).v = v; });
        number(tr("Diameter:"), h->diameter, 0.1, [](PanelOperation& o, double v) { std::get<domain::Hole>(o.shape).diameter = v; });
        number(tr("Depth:"), h->depth, 0, [](PanelOperation& o, double v) { std::get<domain::Hole>(o.shape).depth = v; });
        check(tr("Through"), h->through, [](PanelOperation& o, bool v) { std::get<domain::Hole>(o.shape).through = v; });
    } else if (const auto* r = std::get_if<HoleRow>(&op.shape)) {
        number(tr("First hole u:"), r->u, -100000, [](PanelOperation& o, double v) { std::get<HoleRow>(o.shape).u = v; });
        number(tr("First hole v:"), r->v, -100000, [](PanelOperation& o, double v) { std::get<HoleRow>(o.shape).v = v; });
        axisBox(r->axis, [](PanelOperation& o, FaceAxis a) { std::get<HoleRow>(o.shape).axis = a; });
        number(tr("Pitch:"), r->pitch, 0.1, [](PanelOperation& o, double v) { std::get<HoleRow>(o.shape).pitch = v; });
        auto* count = new QSpinBox(formHost_);
        count->setRange(1, project::kMaxHoleRowCount);
        count->setValue(r->count);
        connect(count, &QSpinBox::valueChanged, this, [this, i](int v) {
            if (i < ops_.size()) std::get<HoleRow>(ops_[i].shape).count = v;
            refresh();
        });
        form_->addRow(tr("Count:"), count);
        number(tr("Diameter:"), r->diameter, 0.1, [](PanelOperation& o, double v) { std::get<HoleRow>(o.shape).diameter = v; });
        number(tr("Depth:"), r->depth, 0, [](PanelOperation& o, double v) { std::get<HoleRow>(o.shape).depth = v; });
        check(tr("Through"), r->through, [](PanelOperation& o, bool v) { std::get<HoleRow>(o.shape).through = v; });
    } else if (const auto* g = std::get_if<PanelGroove>(&op.shape)) {
        axisBox(g->axis, [](PanelOperation& o, FaceAxis a) { std::get<PanelGroove>(o.shape).axis = a; });
        number(tr("Offset from edge:"), g->offset, -100000,
               [](PanelOperation& o, double v) { std::get<PanelGroove>(o.shape).offset = v; });
        check(tr("Measure from the far edge"), g->fromFarEdge,
              [](PanelOperation& o, bool v) { std::get<PanelGroove>(o.shape).fromFarEdge = v; });
        auto* start = number(tr("Start:"), g->start, -100000, [](PanelOperation& o, double v) { std::get<PanelGroove>(o.shape).start = v; });
        auto* end = number(tr("End:"), g->end, -100000, [](PanelOperation& o, double v) { std::get<PanelGroove>(o.shape).end = v; });
        start->setEnabled(!g->fullLength);
        end->setEnabled(!g->fullLength);
        auto* full = check(tr("Full length (follows the panel size)"), g->fullLength, [this, i](PanelOperation& o, bool v) {
            auto& s = std::get<PanelGroove>(o.shape);
            s.fullLength = v;
            if (!v && s.start == s.end) { // give a partial groove the whole current extent to start from
                const auto e = extentOf(s.face);
                s.start = 0;
                s.end = s.axis == FaceAxis::U ? e.x : e.y;
            }
            (void)i;
        });
        connect(full, &QCheckBox::toggled, this, [this] { rebuildForm(); });
        number(tr("Width:"), g->width, 0.1, [](PanelOperation& o, double v) { std::get<PanelGroove>(o.shape).width = v; });
        number(tr("Depth:"), g->depth, 0.1, [](PanelOperation& o, double v) { std::get<PanelGroove>(o.shape).depth = v; });
    } else if (const auto* p = std::get_if<RectPocket>(&op.shape)) {
        number(tr("Corner u:"), p->u, -100000, [](PanelOperation& o, double v) { std::get<RectPocket>(o.shape).u = v; });
        number(tr("Corner v:"), p->v, -100000, [](PanelOperation& o, double v) { std::get<RectPocket>(o.shape).v = v; });
        number(tr("Size u:"), p->sizeU, 0.1, [](PanelOperation& o, double v) { std::get<RectPocket>(o.shape).sizeU = v; });
        number(tr("Size v:"), p->sizeV, 0.1, [](PanelOperation& o, double v) { std::get<RectPocket>(o.shape).sizeV = v; });
        number(tr("Depth:"), p->depth, 0, [](PanelOperation& o, double v) { std::get<RectPocket>(o.shape).depth = v; });
        number(tr("Corner radius:"), p->cornerRadius, 0,
               [](PanelOperation& o, double v) { std::get<RectPocket>(o.shape).cornerRadius = v; });
        check(tr("Through (cut-out)"), p->through, [](PanelOperation& o, bool v) { std::get<RectPocket>(o.shape).through = v; });
    }
    auto* note = new QLineEdit(QString::fromStdString(op.note), formHost_);
    connect(note, &QLineEdit::editingFinished, this, [this, i, note] {
        if (i < ops_.size()) ops_[i].note = note->text().toStdString();
        refresh();
    });
    form_->addRow(tr("Note:"), note);
}

void PanelMachiningDialog::addOperation(PanelOpKind kind) {
    const auto face = static_cast<domain::Face>(viewFace_->currentData().toInt());
    const auto e = extentOf(face);
    ops_.push_back(newPanelOp(kind, ops_, face, {e.x / 2, e.y / 2}, e));
    rebuildList();
    list_->setCurrentRow(static_cast<int>(ops_.size()) - 1);
}

void PanelMachiningDialog::removeSelected() {
    const int index = selectedIndex();
    if (index < 0) return;
    ops_.erase(ops_.begin() + index);
    rebuildList();
    rebuildForm();
    refresh();
}

void PanelMachiningDialog::mirror(project::MirrorPlane plane) {
    ops_ = project::mirrorPanelOperations(ops_, plane, length_, width_, thickness_);
    rebuildForm();
    refresh();
}

void PanelMachiningDialog::placeAt(double u, double v) {
    const int index = selectedIndex();
    if (index < 0) return;
    auto& op = ops_[static_cast<std::size_t>(index)];
    const domain::Face face = panelOpFace(op);
    if (face != domain::Face::A && face != domain::Face::B) {
        showError(error_, tr("Edge-face operations are positioned with the numbers in the form."));
        return;
    }
    const auto e = extentOf(face);
    movePanelOp(op, snapToGrid({u, v}, grid_->value(), e), e);
    rebuildForm();
    refresh();
}

void PanelMachiningDialog::commit() {
    const project::Item* item = session_.project().findItem(itemId_);
    if (item && item->panel() && item->panel()->operations == ops_) return accept();
    if (auto r = session_.execute(project::commands::setPanelOperations(itemId_, ops_)); !r) {
        showError(error_, QString::fromStdString(r.error().message));
        return;
    }
    accept();
}

} // namespace fos::app::gui
