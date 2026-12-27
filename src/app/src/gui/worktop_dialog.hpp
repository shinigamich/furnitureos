// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Edit > Add worktop…: the form of a project::WorktopRequest with a live preview from
/// project::planWorktop (view-model fos/app/worktop_form.hpp). OK is enabled only while the
/// engine accepts the request; the refusal message is shown otherwise. Checked cabinets turned
/// 90 degrees against the first one make an L-shaped top (second run). With a stored build the
/// same dialog is "Edit worktop": prefilled, applied by replacing the pieces.
///
/// Also here: Edit > Update worktops and plinths (KitchenUpdateDialog).
#include "fos/app/worktop_form.hpp"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QDialogButtonBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QTableWidget;
class QTreeWidget;

namespace fos::app {
struct Selection;
}

namespace fos::app::gui {

class WorktopDialog : public QDialog {
    Q_OBJECT
public:
    WorktopDialog(const project::Project& project, const Selection& selection, QWidget* parent = nullptr,
                  const project::StoredKitchenBuild* edit = nullptr);

    /// The request built from the current form values.
    project::WorktopRequest request() const;
    /// Preview of request() (updated on every change).
    const WorktopPreview& preview() const noexcept { return preview_; }

private:
    void addCutoutRow(const project::WorktopCutout& cutout, int run = 0);
    std::vector<std::string> checkedCabinets() const;
    void updatePreview();

    bool editing_ = false;
    project::Project project_;     ///< Copy; when editing, without the pieces being replaced.
    project::WorktopRequest base_; ///< id, name, rules and (edit) the stored cabinet order.
    WorktopPreview preview_;

    QListWidget* cabinets_;
    QComboBox* material_;
    QComboBox* band_;
    QCheckBox* bandFront_;
    QCheckBox* bandBack_;
    QCheckBox* bandLeft_;
    QCheckBox* bandRight_;
    QDoubleSpinBox* frontOverhang_;
    QDoubleSpinBox* leftOverhang_;
    QDoubleSpinBox* rightOverhang_;
    QDoubleSpinBox* backGap_;
    QDoubleSpinBox* maxPiece_; ///< Minimum (0) = usable stock length.
    QWidget* cornerBox_;       ///< Visible for an L-shaped top.
    QComboBox* through_;
    QDoubleSpinBox* secondFrontOverhang_;
    QLabel* leftOverhangLabel_;
    QLabel* rightOverhangLabel_;
    QCheckBox* replaceEdited_ = nullptr; ///< Edit only, when pieces were changed by hand.
    QTableWidget* cutouts_;
    QPlainTextEdit* previewText_;
    QLabel* errorLabel_;
    QDialogButtonBox* buttons_;
};

/// What "Update worktops and plinths" would do, old and new lengths per piece; nothing is
/// applied by the dialog. OK is enabled while there is something to rebuild.
class KitchenUpdateDialog : public QDialog {
    Q_OBJECT
public:
    explicit KitchenUpdateDialog(const project::Project& project, QWidget* parent = nullptr);
    /// Builds changed by hand whose "overwrite" box is ticked (project::commands::updateKitchen).
    std::set<std::string> overwrite() const { return ticked(kOverwriteRole); }
    /// Builds whose "also cover the cabinets beside it" box is ticked.
    std::set<std::string> extend() const { return ticked(kExtendRole); }
    /// Builds that lost a cabinet whose "rebuild over the cabinets that are left" box is ticked.
    std::set<std::string> adapt() const { return ticked(kAdaptRole); }

private:
    static constexpr int kOverwriteRole = Qt::UserRole;     ///< Row index on the box "overwrite".
    static constexpr int kExtendRole = Qt::UserRole + 1;    ///< Row index on the box "also cover".
    static constexpr int kExtendedPiece = Qt::UserRole + 2; ///< Piece line: true = of the extended run.
    static constexpr int kAdaptRole = Qt::UserRole + 3;     ///< Row index on the box "rebuild".
    std::set<std::string> ticked(int role) const;
    void refresh();

    std::vector<KitchenUpdateRow> rows_, extended_; ///< Same order; extended_ covers the neighbours too.
    QTreeWidget* tree_;
    QDialogButtonBox* buttons_;
};

} // namespace fos::app::gui
