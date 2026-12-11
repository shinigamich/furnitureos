// SPDX-License-Identifier: AGPL-3.0-only
#include "profile_cutting_box.hpp"

#include "cutting_workspace.hpp"
#include "fos/app/profile_tools.hpp"
#include "fos/app/session.hpp"
#include "fos/core/units.hpp"
#include "fos/linear/svg.hpp"
#include "fos/project/profile_item.hpp"
#include "inspector_panel.hpp"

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
QString num(double v, int decimals = 1) { return QString::fromStdString(core::formatLength(v, decimals)); }

QDoubleSpinBox* mmSpin(QWidget* parent, const char* name, double max) {
    auto* s = new QDoubleSpinBox(parent);
    s->setObjectName(QString::fromLatin1(name));
    s->setRange(0, max);
    s->setDecimals(1);
    s->setSingleStep(0.5);
    s->setSuffix(ProfileCuttingBox::tr(" mm"));
    return s;
}

bool hasProfiles(const Session& session) {
    for (const auto& item : session.project().items)
        if (item.isProfile()) return true;
    return false;
}
} // namespace

ProfileCuttingBox::ProfileCuttingBox(Session& session, QWidget* parent)
    : QGroupBox(tr("Profiles (linear cutting)"), parent), session_(session) {
    setObjectName(QStringLiteral("profileCutting"));
    auto* note = new QLabel(tr("Bars per profile section from a heuristic 1D optimiser (in general not optimal), "
                               "checked by an independent validator. Mitred pieces are cut at their long-point "
                               "length with a full kerf between pieces."),
                            this);
    note->setWordWrap(true);
    summary_ = new QTableWidget(0, 8, this);
    summary_->setObjectName(QStringLiteral("profileCuttingSummary"));
    summary_->setHorizontalHeaderLabels({tr("Section"), tr("Pieces"), tr("Stock bar"), tr("Bars"), tr("Lower bound"),
                                         tr("Utilisation (heuristic)"), tr("Unplaced"), tr("Layout check")});
    summary_->verticalHeader()->hide();
    summary_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    summary_->setSelectionBehavior(QAbstractItemView::SelectRows);
    summary_->setSelectionMode(QAbstractItemView::SingleSelection);
    summary_->horizontalHeader()->setStretchLastSection(true);
    summary_->setMaximumHeight(150);
    info_ = new QLabel(this);
    info_->setObjectName(QStringLiteral("profileCuttingInfo"));
    info_->setWordWrap(true);
    info_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    view_ = new SvgView(this);
    view_->setObjectName(QStringLiteral("profileBarView"));
    view_->setMinimumHeight(120);

    kerf_ = mmSpin(this, "profileKerf", 100);
    trimStart_ = mmSpin(this, "profileTrimStart", 1000);
    trimEnd_ = mmSpin(this, "profileTrimEnd", 1000);
    minOffcut_ = mmSpin(this, "profileMinOffcut", 100000);
    minOffcut_->setToolTip(tr("Offcuts at least this long are reported as reusable; 0 = none."));
    error_ = makeErrorLabel(this);
    error_->setObjectName(QStringLiteral("profileCuttingError"));
    auto* applyButton = new QPushButton(tr("Apply and re-optimise"), this);
    applyButton->setObjectName(QStringLiteral("applyProfileCutting"));
    auto* settings = new QWidget(this);
    auto* form = new QFormLayout(settings);
    form->setContentsMargins(0, 0, 0, 0);
    form->addRow(tr("Kerf (blade width):"), kerf_);
    form->addRow(tr("Trim at bar start:"), trimStart_);
    form->addRow(tr("Trim at bar end:"), trimEnd_);
    form->addRow(tr("Reusable offcut from:"), minOffcut_);
    form->addRow(applyButton);
    form->addRow(error_);

    auto* left = new QVBoxLayout;
    left->addWidget(summary_);
    left->addWidget(settings);
    auto* right = new QVBoxLayout;
    right->addWidget(info_);
    right->addWidget(view_, 1);
    auto* row = new QHBoxLayout;
    row->addLayout(left, 1);
    row->addLayout(right, 1);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(note);
    layout->addLayout(row);

    connect(summary_, &QTableWidget::itemSelectionChanged, this, &ProfileCuttingBox::showBars);
    connect(applyButton, &QPushButton::clicked, this, [this] { apply(); });
    hide();
}

ProfileCuttingBox::~ProfileCuttingBox() = default;

void ProfileCuttingBox::refresh() {
    report_.reset();
    const project::Resolved* resolved = session_.resolved();
    setVisible(resolved != nullptr && hasProfiles(session_));
    if (isHidden()) return;
    const auto saw = session_.project().cutting.profileSettings().defaults;
    kerf_->setValue(saw.kerf);
    trimStart_->setValue(saw.trimStart);
    trimEnd_->setValue(saw.trimEnd);
    minOffcut_->setValue(saw.minReusableOffcut);
    const int keep = std::max(0, summary_->currentRow());
    auto planned = projectProfileCutting(session_.project(), *resolved);
    if (!planned) {
        summary_->setRowCount(0);
        showError(error_, QString::fromStdString(planned.error().message));
        showBars();
        return;
    }
    showError(error_, {});
    report_ = std::make_unique<production::ProfileCuttingReport>(std::move(planned).value());
    const auto rows = profileCuttingRows(*report_);
    summary_->setRowCount(static_cast<int>(rows.size()));
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const auto& r = rows[i];
        const int row = static_cast<int>(i);
        auto set = [&](int col, const QString& text) { summary_->setItem(row, col, new QTableWidgetItem(text)); };
        set(0, QString::fromStdString(r.section));
        set(1, QString::number(r.pieces));
        set(2, r.stockLength > 0 ? tr("%1 mm").arg(num(r.stockLength)) : tr("unknown"));
        if (!r.planned) {
            set(3, tr("no plan"));
            for (int c = 4; c < 7; ++c) set(c, QStringLiteral("—"));
            set(7, r.problems == 0 ? tr("stock length unknown") : tr("problems: %1").arg(r.problems));
            continue;
        }
        set(3, QString::number(r.bars));
        set(4, r.provenMinimal ? tr("%1 (count is minimal)").arg(r.lowerBound) : QString::number(r.lowerBound));
        set(5, QStringLiteral("%1 %").arg(num(r.utilisationPct)));
        set(6, QString::number(r.unplaced));
        set(7, r.problems == 0 ? tr("valid") : tr("ERRORS"));
    }
    summary_->resizeColumnsToContents();
    if (!rows.empty()) summary_->selectRow(std::min(keep, static_cast<int>(rows.size()) - 1));
    else showBars();
}

void ProfileCuttingBox::showBars() {
    const int row = summary_->currentRow();
    if (!report_ || row < 0 || row >= static_cast<int>(report_->plans.size())) {
        view_->setSvg({});
        info_->clear();
        return;
    }
    const auto& plan = report_->plans[static_cast<std::size_t>(row)];
    QStringList lines;
    if (plan.planned) {
        const auto& r = plan.result;
        lines << tr("%n bar(s) of %1 mm, kerf %2 mm; waste %3 mm, reusable offcuts %4 mm.", nullptr,
                    static_cast<int>(r.bars.size()))
                     .arg(num(plan.stockLength), num(plan.saw.kerf), num(r.totalWaste), num(r.totalReusableOffcut));
        if (r.totalCost > 0)
            lines << tr("Bar cost: %1 %2").arg(QString::number(r.totalCost, 'f', 2),
                                               QString::fromStdString(session_.project().metadata.currency));
        view_->setSvg(QByteArray::fromStdString(linear::renderLinearSvg(plan.job, plan.result)));
    } else {
        view_->setSvg({});
    }
    for (const auto& d : plan.diagnostics)
        if (d.severity != core::Severity::Info) lines << QString::fromStdString(d.message);
    info_->setText(lines.join(QLatin1Char('\n')));
}

bool ProfileCuttingBox::apply() {
    production::ProfileCuttingSettings settings = session_.project().cutting.profileSettings();
    settings.defaults = {kerf_->value(), trimStart_->value(), trimEnd_->value(), minOffcut_->value()};
    if (auto r = session_.execute(project::commands::setProfileCuttingSettings(settings)); !r) {
        showError(error_, QString::fromStdString(r.error().message));
        return false;
    }
    return true;
}

} // namespace fos::app::gui
