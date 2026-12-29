// SPDX-License-Identifier: AGPL-3.0-only
#include "cnc_dialog.hpp"
#include "fos/app/project_name.hpp"

#include "theme_manager.hpp"

#include "fos/app/engine_text.hpp"
#include "fos/app/session.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QThread>
#include <QVBoxLayout>

#include <algorithm>
#include <exception>

namespace fos::app::gui {

namespace {
constexpr const char* kFolderKey = "export/cncFolder";
constexpr const char* kToolsKey = "export/cncToolTable";
enum Column { ColPart, ColSize, ColCount, ColFace, ColDone, ColSkipped, ColSimulation, ColFile, ColumnCount };
enum ToolEntry { DemoTools, FileTools, BrowseTools };
} // namespace

CncDialog::CncDialog(CncJobList jobs, QWidget* parent, const QString& startFolder)
    : QDialog(parent), jobs_(std::move(jobs)), startFolder_(startFolder) {
    setObjectName(QStringLiteral("cncDialog"));
    setWindowTitle(tr("CNC programs (experimental, unverified)"));
    results_.resize(jobs_.jobs.size());
    settings_.tools = cncDemoTools();
    auto* layout = new QVBoxLayout(this);

    // Permanent: no close button, not remembered, shown every time.
    auto* banner = new QLabel(tr("<b>UNVERIFIED OUTPUT. DO NOT RUN IT UNCHECKED.</b> The machine profile is fictional: no "
                                 "program from FurnitureOS has been proven on any real machine or controller. A wrong "
                                 "program can break the machine and injure people. A qualified operator must check every "
                                 "line, the work zero, the tools and the clamps, and prove it with a dry run on the "
                                 "actual control."),
                              this);
    banner->setObjectName(QStringLiteral("cncBanner"));
    banner->setWordWrap(true);
    banner->setTextFormat(Qt::RichText);
    banner->setStyleSheet(QStringLiteral("QLabel { background: #c62828; color: white; padding: 8px; }"));
    layout->addWidget(banner);
    if (jobs_.modelErrors > 0) {
        auto* incomplete = new QLabel(tr("The project has errors (%1): parts may be missing here. See Diagnostics.")
                                          .arg(jobs_.modelErrors), this);
        incomplete->setObjectName(QStringLiteral("cncModelErrors"));
        incomplete->setWordWrap(true);
        QPalette p = incomplete->palette();
        p.setColor(QPalette::WindowText, ThemeManager::instance().errorText());
        incomplete->setPalette(p);
        layout->addWidget(incomplete);
    }

    auto* options = new QHBoxLayout;
    auto labelled = [this, options](const QString& text, QWidget* field) {
        auto* label = new QLabel(text, this);
        label->setBuddy(field);
        options->addWidget(label);
        options->addWidget(field);
        options->addSpacing(12);
    };
    stock_ = new QComboBox(this);
    stock_->setObjectName(QStringLiteral("cncStock"));
    stock_->addItem(tr("Finished panel, after banding"), static_cast<int>(cam::StockState::FinishedPanel));
    stock_->addItem(tr("Saw blank, before banding"), static_cast<int>(cam::StockState::SawBlank));
    stock_->setToolTip(tr("What is clamped on the table for rectangular parts. A saw blank has the cut size of the cut "
                          "list; the program is shifted so that the holes are right once the edges are banded."));
    labelled(tr("Rectangular parts:"), stock_);
    allowance_ = new QDoubleSpinBox(this);
    allowance_->setObjectName(QStringLiteral("cncAllowance"));
    allowance_->setRange(0, 1000);
    allowance_->setDecimals(1);
    allowance_->setSuffix(tr(" mm"));
    allowance_->setValue(settings_.blankAllowance);
    allowance_->setKeyboardTracking(false);
    allowance_->setToolTip(tr("Shaped parts are routed from a rectangular blank that is larger than the part by this much "
                              "on every side."));
    allowance_->setEnabled(std::any_of(jobs_.jobs.begin(), jobs_.jobs.end(), [](const CncJob& j) { return j.shaped; }));
    labelled(tr("Shaped parts, blank allowance:"), allowance_);
    tools_ = new QComboBox(this);
    tools_->setObjectName(QStringLiteral("cncTools"));
    tools_->addItem(tr("Demo tools (fictional)"), DemoTools);
    tools_->addItem(tr("Choose a tool table…"), BrowseTools);
    tools_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    tools_->setToolTip(tr("A tool table file (.fostools) with diameters, flute lengths, speeds and feeds. It is not "
                          "checked against real tools."));
    labelled(tr("Tools:"), tools_);
    options->addStretch(1);
    layout->addLayout(options);

    table_ = new QTableWidget(static_cast<int>(jobs_.jobs.size()), ColumnCount, this);
    table_->setObjectName(QStringLiteral("cncTable"));
    table_->setHorizontalHeaderLabels({tr("Part"), tr("Size"), tr("Qty"), tr("Face up"), tr("Done"), tr("Not possible"),
                                       tr("Simulation"), tr("File")});
    table_->verticalHeader()->hide();
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setAlternatingRowColors(true);
    table_->setWordWrap(false);
    for (int row = 0; row < table_->rowCount(); ++row) {
        const CncJob& job = jobs_.jobs[static_cast<std::size_t>(row)];
        for (int c = 0; c < ColumnCount; ++c) table_->setItem(row, c, new QTableWidgetItem);
        auto* part = table_->item(row, ColPart);
        part->setText(job.name);
        part->setToolTip(job.partIds.join(QLatin1Char('\n')));
        part->setFlags(part->flags() | Qt::ItemIsUserCheckable);
        part->setCheckState(Qt::Checked);
        table_->item(row, ColSize)->setText(job.size);
        table_->item(row, ColCount)->setText(QString::number(job.quantity()));
        table_->item(row, ColFace)->setText(CncText::faceTitle(job.face));
    }
    table_->resizeColumnsToContents();
    table_->setColumnWidth(ColPart, std::min(table_->columnWidth(ColPart) + 8, 220));
    table_->setColumnWidth(ColDone, 105);
    table_->setColumnWidth(ColSkipped, 270);
    table_->setColumnWidth(ColSimulation, 270);
    table_->horizontalHeader()->setStretchLastSection(true);
    layout->addWidget(table_, 3);

    details_ = new QPlainTextEdit(this);
    details_->setObjectName(QStringLiteral("cncDetails"));
    details_->setReadOnly(true);
    details_->setMinimumHeight(80);
    layout->addWidget(details_, 1);

    auto* state = new QHBoxLayout;
    auto* all = new QPushButton(tr("Select all"), this);
    all->setObjectName(QStringLiteral("cncAll"));
    auto* none = new QPushButton(tr("Select none"), this);
    none->setObjectName(QStringLiteral("cncNone"));
    for (QPushButton* b : {all, none}) b->setAutoDefault(false);
    summary_ = new QLabel(this);
    summary_->setObjectName(QStringLiteral("cncSummary"));
    progress_ = new QProgressBar(this);
    progress_->setObjectName(QStringLiteral("cncProgress"));
    progress_->setMaximumWidth(260);
    progress_->setRange(0, std::max(1, table_->rowCount()));
    state->addWidget(all);
    state->addWidget(none);
    state->addWidget(summary_, 1);
    state->addWidget(progress_);
    layout->addLayout(state);

    auto* bottom = new QHBoxLayout;
    operator_ = new QCheckBox(tr("I will have the program checked by a qualified operator"), this);
    operator_->setObjectName(QStringLiteral("cncOperatorCheck"));
    save_ = new QPushButton(tr("Save to folder…"), this);
    save_->setObjectName(QStringLiteral("cncSave"));
    save_->setAutoDefault(false);
    auto* close = new QPushButton(tr("Close"), this);
    close->setAutoDefault(false);
    bottom->addWidget(operator_, 1);
    bottom->addWidget(save_);
    bottom->addWidget(close);
    layout->addLayout(bottom);

    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(all, &QPushButton::clicked, this, [this] { setAllChecked(true); });
    connect(none, &QPushButton::clicked, this, [this] { setAllChecked(false); });
    connect(operator_, &QCheckBox::toggled, this, &CncDialog::updateState);
    connect(table_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
        if (item->column() == ColPart) updateState();
    });
    connect(table_, &QTableWidget::itemSelectionChanged, this, &CncDialog::updateDetails);
    connect(stock_, &QComboBox::currentIndexChanged, this, [this] {
        settings_.stockState = static_cast<cam::StockState>(stock_->currentData().toInt());
        recalculate();
    });
    connect(allowance_, &QDoubleSpinBox::valueChanged, this, [this](double value) {
        settings_.blankAllowance = value;
        recalculate();
    });
    connect(tools_, &QComboBox::activated, this, [this](int index) {
        const int kind = tools_->itemData(index).toInt();
        if (kind == BrowseTools) {
            const QString file = QFileDialog::getOpenFileName(this, tr("Choose a tool table"), QFileInfo(toolFile_).path(),
                                                              tr("Tool tables (*.fostools)"));
            if (!file.isEmpty() && useToolTable(file)) return;
            tools_->setCurrentIndex(tools_->findData(toolFile_.isEmpty() ? DemoTools : FileTools));
        } else if (kind == DemoTools && !toolFile_.isEmpty()) {
            toolFile_.clear();
            QSettings().remove(QLatin1String(kToolsKey));
            tools_->removeItem(tools_->findData(FileTools));
            settings_.tools = cncDemoTools();
            recalculate();
        }
    });
    connect(save_, &QPushButton::clicked, this, [this] {
        QSettings settings;
        const QString folder = QFileDialog::getExistingDirectory(
            this, tr("Save CNC programs"), settings.value(QLatin1String(kFolderKey), startFolder_).toString());
        if (!folder.isEmpty() && saveTo(folder)) settings.setValue(QLatin1String(kFolderKey), folder);
    });

    resize(1240, 720);
    if (table_->rowCount() > 0) table_->selectRow(0);
    // The tool table of the last time. If it cannot be read any more the user is told, once, and the
    // demo tools are used; the tool list always shows which of them is active.
    const QString remembered = QSettings().value(QLatin1String(kToolsKey)).toString();
    if (remembered.isEmpty()) {
        recalculate();
    } else if (!useToolTable(remembered)) {
        QSettings().remove(QLatin1String(kToolsKey));
        recalculate();
    }
}

CncDialog::~CncDialog() {
    if (cancel_) cancel_->store(true);
    if (worker_) {
        worker_->disconnect(this);
        worker_->wait();
        delete worker_;
    }
}

bool CncDialog::useToolTable(const QString& file) {
    auto loaded = loadCncTools(std::filesystem::path(file.toStdU16String()));
    if (!loaded) {
        QMessageBox::warning(this, tr("Tool table"),
                             tr("%1 cannot be used:\n%2")
                                 .arg(QDir::toNativeSeparators(file), engineText(loaded.error().message)));
        return false;
    }
    settings_.tools = std::move(loaded).value();
    toolFile_ = file;
    QSettings().setValue(QLatin1String(kToolsKey), file);
    const QSignalBlocker block(tools_);
    int index = tools_->findData(FileTools);
    if (index < 0) {
        index = 1;
        tools_->insertItem(index, QString(), FileTools);
    }
    tools_->setItemText(index, QFileInfo(file).fileName());
    tools_->setCurrentIndex(index);
    recalculate();
    return true;
}

void CncDialog::recalculate() {
    for (auto& r : results_) r.reset(); // an old program must never be saved for new settings
    for (int row = 0; row < table_->rowCount(); ++row) showRow(row);
    if (worker_) {
        cancel_->store(true);
        again_ = true;
    } else {
        startWorker();
    }
    updateDetails();
    updateState();
}

void CncDialog::startWorker() {
    again_ = false;
    if (jobs_.jobs.empty()) return;
    cancel_ = std::make_shared<std::atomic<bool>>(false);
    // Copies: the worker shares nothing mutable with the dialog but the cancel flag.
    worker_ = QThread::create([this, cancel = cancel_, jobs = jobs_, settings = settings_] {
        for (std::size_t i = 0; i < jobs.jobs.size() && !cancel->load(); ++i) {
            CncResult result;
            try {
                result = makeCncResult(jobs, jobs.jobs[i], settings);
            } catch (const std::exception& e) {
                result = {};
                result.message = QString::fromUtf8(e.what());
            }
            // Queued; `this` outlives the thread (the destructor waits) and Qt drops the calls of a
            // destroyed receiver.
            QMetaObject::invokeMethod(
                this,
                [this, i, cancel, result = std::move(result)] {
                    if (cancel->load()) return; // computed with old settings
                    results_[i] = result;
                    showRow(static_cast<int>(i));
                    if (table_->currentRow() == static_cast<int>(i)) updateDetails();
                    updateState();
                },
                Qt::QueuedConnection);
        }
    });
    connect(worker_, &QThread::finished, this, [this] {
        worker_->deleteLater();
        worker_ = nullptr;
        if (again_) startWorker();
        updateState();
    });
    worker_->start();
}

void CncDialog::showRow(int row) {
    const QSignalBlocker block(table_);
    const auto& r = results_[static_cast<std::size_t>(row)];
    const QColor normal = table_->palette().color(QPalette::Text);
    auto set = [&](int column, const QString& text, const QColor& color) {
        auto* item = table_->item(row, column);
        item->setText(text);
        item->setToolTip(text);
        item->setForeground(color);
    };
    if (!r) {
        for (int c : {ColDone, ColSkipped, ColFile}) set(c, QString(), normal);
        set(ColSimulation, tr("calculating…"), ThemeManager::instance().mutedText());
        return;
    }
    const auto& theme = ThemeManager::instance();
    set(ColDone, CncText::done(*r), normal);
    set(ColSkipped, CncText::skipped(*r), r->skipped.empty() ? normal : theme.warningText());
    set(ColSimulation, CncText::simulation(*r),
        !r->ready() ? theme.errorText() : r->warnings.isEmpty() ? normal : theme.warningText());
    set(ColFile, r->ready() ? r->fileName : tr("no file"), r->ready() ? normal : theme.errorText());
}

std::vector<const CncResult*> CncDialog::checkedReady(int* checkedWithoutFile) const {
    std::vector<const CncResult*> out;
    int refused = 0;
    for (int row = 0; row < table_->rowCount(); ++row) {
        if (table_->item(row, ColPart)->checkState() != Qt::Checked) continue;
        const auto& r = results_[static_cast<std::size_t>(row)];
        if (r && r->ready()) out.push_back(&*r);
        else if (r) ++refused;
    }
    if (checkedWithoutFile) *checkedWithoutFile = refused;
    return out;
}

void CncDialog::updateState() {
    int refused = 0;
    const int ready = static_cast<int>(checkedReady(&refused).size());
    const int computed = static_cast<int>(std::count_if(results_.begin(), results_.end(), [](const auto& r) { return r.has_value(); }));
    const bool complete = computed == static_cast<int>(results_.size());
    progress_->setValue(computed);
    progress_->setVisible(!complete);
    QString text = tr("Selected programs to save: %1").arg(ready);
    if (refused > 0) text += QStringLiteral("; ") + tr("selected without a file: %1").arg(refused);
    summary_->setText(text);
    save_->setEnabled(complete && ready > 0 && operator_->isChecked());
    save_->setToolTip(save_->isEnabled() ? QString()
                      : !complete        ? tr("The programs are still being calculated.")
                      : ready == 0       ? tr("Select at least one program without errors.")
                                         : tr("Tick the check box about the qualified operator first."));
}

void CncDialog::updateDetails() {
    const int row = table_->currentRow();
    if (row < 0) {
        details_->clear();
        return;
    }
    const auto& r = results_[static_cast<std::size_t>(row)];
    details_->setPlainText(r ? CncText::details(jobs_.jobs[static_cast<std::size_t>(row)], *r) : QString());
}

void CncDialog::setAllChecked(bool on) {
    {
        const QSignalBlocker block(table_);
        for (int row = 0; row < table_->rowCount(); ++row)
            table_->item(row, ColPart)->setCheckState(on ? Qt::Checked : Qt::Unchecked);
    }
    table_->viewport()->update();
    updateState();
}

bool CncDialog::saveTo(const QString& folder) {
    if (!save_->isEnabled()) return false;
    const std::filesystem::path dir(folder.toStdU16String());
    int refused = 0;
    const auto programs = checkedReady(&refused);
    const QStringList existing = existingCncFiles(programs, dir);
    if (!existing.isEmpty() &&
        QMessageBox::question(this, tr("Save CNC programs"),
                              tr("These files exist in the folder and will be replaced:\n%1")
                                  .arg(existing.mid(0, 12).join(QLatin1Char('\n')) +
                                       (existing.size() > 12 ? QStringLiteral("\n…") : QString())),
                              QMessageBox::Save | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Save)
        return false;
    auto written = saveCncPrograms(programs, dir, operator_->isChecked());
    if (!written) {
        QMessageBox::critical(this, tr("Save CNC programs"), engineText(written.error().message));
        return false;
    }
    QString text = tr("Files written: %1").arg(written.value().size()) + QLatin1Char('\n') + QDir::toNativeSeparators(folder);
    if (refused > 0) text += QStringLiteral("\n\n") + tr("No file for selected programs that were refused: %1").arg(refused);
    text += QStringLiteral("\n\n") + tr("The programs are UNVERIFIED. Do not run them before a qualified operator has checked them.");
    QMessageBox::warning(this, tr("Save CNC programs"), text);
    return true;
}

void showCncDialog(QWidget* parent, const Session& session) {
    CncJobList jobs = cncJobs(session);
    if (jobs.jobs.empty()) {
        QMessageBox::information(parent, CncDialog::tr("CNC programs"),
                                 CncDialog::tr("No part of this project has machining on face A or B or a routed shape."));
        return;
    }
    CncDialog(std::move(jobs), parent, exportFolder(QString::fromStdString(session.filePath().string()))).exec();
}

} // namespace fos::app::gui
