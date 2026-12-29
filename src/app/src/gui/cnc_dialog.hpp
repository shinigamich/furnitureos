// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// File > CNC programs…: one row per program (cnc_export.hpp) with its result, the stock state,
/// the tool table and "Save to folder…". A permanent banner says that the output is UNVERIFIED and
/// the machine fictional; saving needs the operator check box, which is never remembered.
///
/// Threads: the programs are computed on ONE worker thread from a private immutable copy of the
/// model and the settings; results come back as queued calls. Changing a setting cancels the run
/// (after the program in progress) and starts it again. The destructor waits for the worker.
#include "fos/app/cnc_export.hpp"

#include <QDialog>

#include <atomic>
#include <memory>
#include <optional>
#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QTableWidget;
class QThread;

namespace fos::app::gui {

class CncDialog : public QDialog {
    Q_OBJECT
public:
    /// `startFolder`: where "Save" starts until the user has chosen a folder once.
    explicit CncDialog(CncJobList jobs, QWidget* parent = nullptr, const QString& startFolder = {});
    ~CncDialog() override;

    /// Uses `file` instead of the demo tools; a refused table is reported and changes nothing.
    bool useToolTable(const QString& file);
    /// Writes the checked programs that are ready (asks before replacing files). False when
    /// nothing was written.
    bool saveTo(const QString& folder);
    bool isCalculating() const noexcept { return worker_ != nullptr; }
    const std::optional<CncResult>& result(int row) const { return results_[static_cast<std::size_t>(row)]; }

private:
    void recalculate();
    void startWorker();
    void showRow(int row);
    void updateState();
    void updateDetails();
    void setAllChecked(bool on);
    std::vector<const CncResult*> checkedReady(int* checkedWithoutFile = nullptr) const;

    CncJobList jobs_;
    QString startFolder_;
    CncSettings settings_;
    std::vector<std::optional<CncResult>> results_;
    QString toolFile_; ///< Empty = demo tools.

    QThread* worker_ = nullptr;
    std::shared_ptr<std::atomic<bool>> cancel_;
    bool again_ = false; ///< Start over when the cancelled worker has finished.

    QComboBox* stock_;
    QComboBox* tools_;
    QDoubleSpinBox* allowance_;
    QTableWidget* table_;
    QPlainTextEdit* details_;
    QProgressBar* progress_;
    QLabel* summary_;
    QCheckBox* operator_;
    QPushButton* save_;
};

/// Opens the dialog for the Session's current model; a message when nothing can be machined.
void showCncDialog(QWidget* parent, const Session& session);

} // namespace fos::app::gui
