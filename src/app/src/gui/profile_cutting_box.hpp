// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// "Profiles (linear cutting)" part of the Cutting workspace (ADR-0010): one row per profile
/// section with its bar plan from fos::production::profileCuttingPlans (a HEURISTIC 1D optimiser,
/// checked by the independent validator), the bars of the selected section drawn from the linear
/// module's SVG, and the saw settings of profiles (kerf, trims, reusable offcut; one command).
/// Hidden while the project has no profile parts.
#include <QGroupBox>

#include <memory>

class QDoubleSpinBox;
class QLabel;
class QTableWidget;

namespace fos::production {
struct ProfileCuttingReport;
}

namespace fos::app {
class Session;
}

namespace fos::app::gui {

class SvgView;

class ProfileCuttingBox : public QGroupBox {
    Q_OBJECT
public:
    explicit ProfileCuttingBox(Session& session, QWidget* parent = nullptr);
    ~ProfileCuttingBox() override;
    /// Re-plans from the session's resolved model; hides the box when there are no profiles.
    void refresh();
    QTableWidget* summary() const noexcept { return summary_; }
    SvgView* barView() const noexcept { return view_; }
    QDoubleSpinBox* kerf() const noexcept { return kerf_; }
    /// Same as pressing Apply (sets the project's profile saw settings; one undo step).
    bool apply();

private:
    void showBars();

    Session& session_;
    std::unique_ptr<production::ProfileCuttingReport> report_;
    QTableWidget* summary_ = nullptr;
    SvgView* view_ = nullptr;
    QLabel* info_ = nullptr;
    QDoubleSpinBox* kerf_ = nullptr;
    QDoubleSpinBox* trimStart_ = nullptr;
    QDoubleSpinBox* trimEnd_ = nullptr;
    QDoubleSpinBox* minOffcut_ = nullptr;
    QLabel* error_ = nullptr;
};

} // namespace fos::app::gui
