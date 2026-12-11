// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Drawing Studio workspace: the user's own drawing sheets (bCAD-style 2D drafting). Sheets
/// (paper, title block, notes; add / delete / reorder), model views placed at any scale,
/// drafting and dimension tools with object snapping (DraftCanvas), object properties, layers,
/// and SVG / PDF / DXF export and exact-scale printing. Logic: fos/app/drawing_studio.hpp.
#include "fos/app/drawing_studio.hpp"

#include <QWidget>

#include <optional>

class QAction;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QGroupBox;
class QSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;

namespace fos::app {
class Session;
}

namespace fos::app::gui {

class DraftCanvas;

class DrawingStudio : public QWidget {
    Q_OBJECT
public:
    explicit DrawingStudio(Session& session, QWidget* parent = nullptr);

    DraftCanvas* canvas() const noexcept { return canvas_; }
    /// The stored document as last loaded (empty when the project has none).
    const drawings::DraftDocument& document() const noexcept { return doc_; }
    /// Render of the current sheet (nullptr when there is none).
    const drawings::DraftSheetRender* currentRender() const noexcept { return render_ ? &*render_ : nullptr; }
    int currentSheet() const noexcept { return sheet_; }

    void addSheet();
    /// Places a view with the options of the "Views" panel centred at `paper` (one view per
    /// straight run for the project views, placeViews()).
    void placeViewAt(geometry::Vec2 paper);
    /// "Create part drawings": asks for the filter and the paper, then adds part drawing sheets
    /// for the ticked items (none = whole project), addPartDrawingSheets().
    void createPartDrawings();
    /// The same without asking (used by the dialog and by tests).
    void createPartDrawings(const PartDrawingSheetsOptions& options);

    void exportPdf();
    void exportSvg();
    void exportDxf();
    void print();

protected:
    void showEvent(QShowEvent* event) override;

private:
    void reload();
    void rerender();
    void refreshSheetList();
    void refreshSheetFields();
    void refreshViewFields();
    void refreshObjectFields();
    void refreshLayers();
    void refreshItems();
    void refreshFindings();
    void commit(drawings::DraftDocument doc, project::CommandLabel label);
    void applySheetFields();
    void applyViewFields();
    void applyObjectFields();
    void moveSheet(int delta);
    void deleteSheet();
    void addLayer();
    void applyLayer();
    void deleteLayer();
    void pickLayerColour();
    std::optional<std::vector<drawings::Sheet>> exportSheets();
    drawings::Scale scaleOf(const QComboBox* box) const;

    Session& session_;
    drawings::DraftDocument doc_;
    QString loadError_;
    std::optional<drawings::DraftSheetRender> render_;
    int sheet_ = 0;
    bool dirty_ = true;
    bool updating_ = false;

    DraftCanvas* canvas_;
    QLabel* status_;
    // Sheets.
    QListWidget* sheets_;
    QLineEdit* sheetName_;
    QComboBox* paper_;
    QComboBox* orientation_;
    QLineEdit* tProject_;
    QLineEdit* tTitle_;
    QLineEdit* tDrawnBy_;
    QLineEdit* tDate_;
    QLineEdit* tScale_;
    QPlainTextEdit* tNotes_;
    QGroupBox* eskdBox_; ///< Checkable: the ESKD title block of the sheet and its fields.
    QLineEdit* eDesignation_;
    QLineEdit* eMaterial_;
    QLineEdit* eMass_;
    QLineEdit* eLetter_;
    QLineEdit* eOrganisation_;
    /// Rows Drawn (overrides of "Drawn by" / date), Checked, Tech. control, Std. control,
    /// Approved; columns surname, date.
    QLineEdit* ePeople_[5][2];
    // Views.
    QListWidget* items_;
    QComboBox* viewKind_;
    QComboBox* viewScale_;
    QCheckBox* viewAutoDims_;
    QLineEdit* viewLabel_;
    QComboBox* selViewScale_;
    QCheckBox* selViewAutoDims_;
    QSpinBox* selViewRun_; ///< Project views: straight run (1 = first).
    QSpinBox* selViewQty_; ///< Part views: quantity.
    QLabel* selViewInfo_;
    // Object.
    QLabel* objectInfo_;
    QComboBox* lineType_;
    QDoubleSpinBox* weight_;
    QComboBox* layer_;
    QLineEdit* objectText_;
    // Layers.
    QListWidget* layers_;
    QLineEdit* layerName_;
    QListWidget* findings_;
};

} // namespace fos::app::gui
