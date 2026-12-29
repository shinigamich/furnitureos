// SPDX-License-Identifier: AGPL-3.0-only
#include "drawing_studio.hpp"
#include "fos/app/project_name.hpp"

#include "drawing_studio_canvas.hpp"
#include "flow_layout.hpp"
#include "icons.hpp"

#include "settings.hpp"

#include "fos/app/engine_text.hpp"
#include "fos/app/session.hpp"
#include "fos/printing/print.hpp"

#include <QActionGroup>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDate>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPrintDialog>
#include <QPrinter>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

namespace fos::app::gui {
namespace {
using drawings::DraftDocument;
using Tool = DraftCanvas::Tool;

QComboBox* scaleCombo(QWidget* parent) {
    auto* c = new QComboBox(parent);
    c->setEditable(true);
    for (const char* s : {"1:1", "1:2", "1:5", "1:10", "1:20", "1:25", "1:50", "1:100", "2:1"})
        c->addItem(QString::fromLatin1(s));
    c->setCurrentText(QStringLiteral("1:10"));
    return c;
}

QPushButton* button(const QString& text, QWidget* parent) { return new QPushButton(text, parent); }
} // namespace

DrawingStudio::DrawingStudio(Session& session, QWidget* parent) : QWidget(parent), session_(session) {
    setObjectName(QStringLiteral("drawingStudio"));
    canvas_ = new DraftCanvas(this);
    status_ = new QLabel(this);
    status_->setObjectName(QStringLiteral("drawingStudioStatus"));

    // --- tool bar -------------------------------------------------------------------------
    auto* tools = new QToolBar(this);
    auto* group = new QActionGroup(this);
    auto tool = [&](const QString& text, Tool t, const QString& tip) {
        QAction* a = tools->addAction(text);
        a->setCheckable(true);
        a->setToolTip(tip);
        a->setData(static_cast<int>(t));
        group->addAction(a);
        connect(a, &QAction::triggered, this, [this, t] { canvas_->setTool(t); });
        if (t == Tool::Select) a->setChecked(true);
        return a;
    };
    tool(tr("Select"), Tool::Select, tr("Select, move and delete objects and views"));
    tools->addSeparator();
    tool(tr("Line"), Tool::Line, tr("Line"));
    tool(tr("Polyline"), Tool::Polyline, tr("Polyline"));
    tool(tr("Rect"), Tool::Rectangle, tr("Rectangle"));
    tool(tr("Circle"), Tool::Circle, tr("Circle"));
    tool(tr("Arc"), Tool::Arc, tr("Arc"));
    tool(tr("Text"), Tool::Text, tr("Text"));
    tool(tr("Leader"), Tool::Leader, tr("Leader with text"));
    tool(tr("Hatch"), Tool::Hatch, tr("Hatched area"));
    tools->addSeparator();
    tool(tr("H"), Tool::DimHorizontal, tr("Horizontal dimension"));
    tool(tr("V"), Tool::DimVertical, tr("Vertical dimension"));
    tool(tr("Aligned"), Tool::DimAligned, tr("Aligned dimension"));
    tool(tr("Chain"), Tool::DimChain, tr("Chain dimensions"));
    tool(tr("Baseline"), Tool::DimBaseline, tr("Baseline dimensions"));
    tool(tr("R"), Tool::DimRadius, tr("Radius dimension"));
    tool(tr("Ø"), Tool::DimDiameter, tr("Diameter dimension"));
    tool(tr("Angle"), Tool::DimAngular, tr("Angular dimension"));
    // ESKD ordinate dimensions and level marks, then the modify tools. The keys are handled by the
    // canvas while it has the focus (WidgetShortcut: shown in the tooltips, never fired here), so
    // they do not clash with the window's single-key shortcuts of the 3D view.
    auto iconTool = [&](const QString& text, Tool t, const QString& tip, const char* icon, const char* name,
                        const QKeySequence& key) {
        QAction* a = tool(text, t, tip);
        setActionIcon(a, QString::fromLatin1(icon));
        a->setObjectName(QString::fromLatin1(name));
        if (!key.isEmpty()) {
            a->setShortcut(key);
            a->setShortcutContext(Qt::WidgetShortcut);
        }
        return a;
    };
    iconTool(tr("Ordinate X"), Tool::DimOrdinateX,
             tr("Ordinate dimensions along X: click the base (0), then every point to dimension"), "dim-ordinate-x",
             "draftToolOrdinateX", {});
    iconTool(tr("Ordinate Y"), Tool::DimOrdinateY,
             tr("Ordinate dimensions along Y: click the base (0), then every point to dimension"), "dim-ordinate-y",
             "draftToolOrdinateY", {});
    QAction* levelTool = iconTool(tr("Level mark"), Tool::Level,
                                  tr("Level marks: click the base (zero level), then the point and the mark position"),
                                  "level-mark", "draftToolLevel", {});
    auto* levelMenu = new QMenu(this);
    auto* levelUnits = new QActionGroup(levelMenu);
    for (auto [text, unit] : {std::pair{tr("Values in metres (+0,720)"), drawings::DraftLevelUnit::Metres},
                              std::pair{tr("Values in millimetres (+720)"), drawings::DraftLevelUnit::Millimetres}}) {
        QAction* u = levelMenu->addAction(text);
        u->setCheckable(true);
        u->setChecked(unit == canvas_->levelUnit());
        levelUnits->addAction(u);
        connect(u, &QAction::triggered, this, [this, unit] { canvas_->setLevelUnit(unit); });
    }
    levelTool->setMenu(levelMenu);
    QAction* placeTool = tool(tr("Place view"), Tool::PlaceView, tr("Place a model view on the sheet"));
    // A new project has no sheet, and the canvas ignores clicks without one: placing a view
    // starts the first sheet.
    connect(placeTool, &QAction::triggered, this, [this] {
        if (doc_.sheets.empty()) addSheet();
    });
    tools->addSeparator();
    iconTool(tr("Offset"), Tool::Offset, tr("Offset: a parallel copy at a typed distance on the clicked side"),
             "draft-offset", "draftToolOffset", QKeySequence(Qt::Key_O));
    iconTool(tr("Trim"), Tool::Trim, tr("Trim: remove the clicked pieces up to the crossing objects"), "draft-trim",
             "draftToolTrim", QKeySequence(Qt::Key_T));
    iconTool(tr("Extend"), Tool::Extend, tr("Extend: lengthen the clicked ends to the next object"), "draft-extend",
             "draftToolExtend", QKeySequence(Qt::Key_E));
    iconTool(tr("Fillet"), Tool::Fillet, tr("Fillet: join two lines with an arc of a typed radius"), "draft-fillet",
             "draftToolFillet", QKeySequence(Qt::Key_F));
    iconTool(tr("Chamfer"), Tool::Chamfer, tr("Chamfer: join two lines with a bevel at typed distances"),
             "draft-chamfer", "draftToolChamfer", QKeySequence(Qt::SHIFT | Qt::Key_F));
    QAction* explode = tools->addAction(tr("Explode"));
    setActionIcon(explode, QStringLiteral("draft-explode"));
    explode->setObjectName(QStringLiteral("draftExplode"));
    explode->setToolTip(tr("Explode the selected polylines and rectangles into lines"));
    explode->setShortcut(QKeySequence(Qt::Key_X));
    explode->setShortcutContext(Qt::WidgetShortcut);
    connect(explode, &QAction::triggered, canvas_, &DraftCanvas::explodeSelection);
    // Tool keys and Esc on the canvas change the tool: the buttons follow.
    connect(canvas_, &DraftCanvas::toolChanged, this, [group](Tool t) {
        for (QAction* a : group->actions())
            if (a->data().toInt() == static_cast<int>(t)) a->setChecked(true);
    });
    showShortcutsInToolTips(tools);
    tools->addSeparator();
    auto* snapButton = new QToolButton(tools);
    snapButton->setText(tr("Snap"));
    snapButton->setPopupMode(QToolButton::InstantPopup);
    auto* snapMenu = new QMenu(snapButton);
    auto snapToggle = [&](const QString& text, bool drawings::SnapOptions::*member) {
        QAction* a = snapMenu->addAction(text);
        a->setCheckable(true);
        a->setChecked(canvas_->snapOptions().*member);
        connect(a, &QAction::toggled, this, [this, member](bool on) { canvas_->snapOptions().*member = on; });
    };
    snapToggle(tr("Endpoints"), &drawings::SnapOptions::endpoints);
    snapToggle(tr("Midpoints"), &drawings::SnapOptions::midpoints);
    snapToggle(tr("Centres"), &drawings::SnapOptions::centers);
    snapToggle(tr("Quadrants"), &drawings::SnapOptions::quadrants);
    snapToggle(tr("Intersections"), &drawings::SnapOptions::intersections);
    snapToggle(tr("Perpendicular"), &drawings::SnapOptions::perpendicular);
    snapMenu->addSeparator();
    snapToggle(tr("Model views"), &drawings::SnapOptions::viewGeometry);
    snapToggle(tr("Own drawing"), &drawings::SnapOptions::userGeometry);
    snapButton->setMenu(snapMenu);
    tools->addWidget(snapButton);
    tools->addAction(tr("Fit"), canvas_, &DraftCanvas::zoomToFit);
    tools->addSeparator();
    tools->addAction(tr("PDF…"), this, &DrawingStudio::exportPdf);
    tools->addAction(tr("SVG…"), this, &DrawingStudio::exportSvg);
    tools->addAction(tr("DXF…"), this, &DrawingStudio::exportDxf);
    tools->addAction(tr("Print…"), this, &DrawingStudio::print);

    // --- left: sheets and views --------------------------------------------------------------
    auto* left = new QWidget(this);
    auto* leftLayout = new QVBoxLayout(left);
    auto* sheetBox = new QGroupBox(tr("Sheets"), left);
    auto* sheetLayout = new QVBoxLayout(sheetBox);
    sheets_ = new QListWidget(sheetBox);
    sheets_->setObjectName(QStringLiteral("studioSheets"));
    sheets_->setMaximumHeight(110);
    sheetLayout->addWidget(sheets_);
    auto* sheetButtons = new QHBoxLayout;
    auto* addSheetB = button(tr("Add"), sheetBox);
    auto* delSheetB = button(tr("Delete"), sheetBox);
    auto* upB = button(tr("Up"), sheetBox);
    auto* downB = button(tr("Down"), sheetBox);
    for (auto* b : {addSheetB, delSheetB, upB, downB}) sheetButtons->addWidget(b);
    sheetLayout->addLayout(sheetButtons);
    auto* form = new QFormLayout;
    sheetName_ = new QLineEdit(sheetBox);
    paper_ = new QComboBox(sheetBox);
    for (auto [t, f] : {std::pair{"A4", drawings::PaperFormat::A4}, std::pair{"A3", drawings::PaperFormat::A3},
                        std::pair{"A2", drawings::PaperFormat::A2}, std::pair{"A1", drawings::PaperFormat::A1}})
        paper_->addItem(QString::fromLatin1(t), static_cast<int>(f));
    orientation_ = new QComboBox(sheetBox);
    orientation_->addItem(tr("Landscape"), static_cast<int>(drawings::PaperOrientation::Landscape));
    orientation_->addItem(tr("Portrait"), static_cast<int>(drawings::PaperOrientation::Portrait));
    tProject_ = new QLineEdit(sheetBox);
    tTitle_ = new QLineEdit(sheetBox);
    tTitle_->setPlaceholderText(tr("Sheet name"));
    tDrawnBy_ = new QLineEdit(sheetBox);
    tDate_ = new QLineEdit(sheetBox);
    tScale_ = new QLineEdit(sheetBox);
    tScale_->setPlaceholderText(tr("Scales of the views"));
    tNotes_ = new QPlainTextEdit(sheetBox);
    tNotes_->setMaximumHeight(60);
    form->addRow(tr("Name"), sheetName_);
    form->addRow(tr("Paper"), paper_);
    form->addRow(tr("Orientation"), orientation_);
    form->addRow(tr("Project"), tProject_);
    form->addRow(tr("Title"), tTitle_);
    form->addRow(tr("Drawn by"), tDrawnBy_);
    form->addRow(tr("Date"), tDate_);
    form->addRow(tr("Scale"), tScale_);
    form->addRow(tr("Notes"), tNotes_);
    sheetLayout->addLayout(form);
    eskdBox_ = new QGroupBox(tr("ESKD title block"), sheetBox);
    eskdBox_->setObjectName(QStringLiteral("studioEskd"));
    eskdBox_->setCheckable(true);
    eskdBox_->setChecked(false);
    eskdBox_->setToolTip(tr("Frame with a 20 mm filing margin and the 185 x 55 mm title block (GOST 2.104 form 1). "
                            "Name, scale, sheet numbers, developer and date come from the fields above."));
    auto* ef = new QFormLayout(eskdBox_);
    eDesignation_ = new QLineEdit(eskdBox_);
    eDesignation_->setPlaceholderText(tr("Project name"));
    eMaterial_ = new QLineEdit(eskdBox_);
    eMaterial_->setPlaceholderText(tr("From the part (one part on the sheet)"));
    eMass_ = new QLineEdit(eskdBox_);
    eMass_->setPlaceholderText(tr("From the material density (one part on the sheet)"));
    eLetter_ = new QLineEdit(eskdBox_);
    eLetter_->setMaxLength(3);
    eOrganisation_ = new QLineEdit(eskdBox_);
    ef->addRow(tr("Designation"), eDesignation_);
    ef->addRow(tr("Material"), eMaterial_);
    ef->addRow(tr("Mass, kg"), eMass_);
    ef->addRow(tr("Letter"), eLetter_);
    ef->addRow(tr("Organisation"), eOrganisation_);
    const QString roles[5] = {tr("Drawn"), tr("Checked"), tr("Tech. control"), tr("Std. control"), tr("Approved")};
    for (int i = 0; i < 5; ++i) {
        auto* row = new QHBoxLayout;
        for (int k = 0; k < 2; ++k) {
            ePeople_[i][k] = new QLineEdit(eskdBox_);
            row->addWidget(ePeople_[i][k], k == 0 ? 3 : 2);
        }
        ePeople_[i][0]->setPlaceholderText(i == 0 ? tr("Drawn by") : tr("Surname"));
        ePeople_[i][1]->setPlaceholderText(i == 0 ? tr("Date") : tr("Date"));
        ef->addRow(roles[i], row);
    }
    sheetLayout->addWidget(eskdBox_);
    auto* applySheet = button(tr("Apply sheet"), sheetBox);
    sheetLayout->addWidget(applySheet);
    leftLayout->addWidget(sheetBox);

    auto* viewBox = new QGroupBox(tr("Views"), left);
    auto* viewLayout = new QVBoxLayout(viewBox);
    viewLayout->addWidget(new QLabel(tr("Items (none ticked = whole project):"), viewBox));
    items_ = new QListWidget(viewBox);
    items_->setMaximumHeight(90);
    viewLayout->addWidget(items_);
    auto* vf = new QFormLayout;
    viewKind_ = new QComboBox(viewBox);
    for (auto k : {drawings::SheetViewKind::Front, drawings::SheetViewKind::Back, drawings::SheetViewKind::Left,
                   drawings::SheetViewKind::Right, drawings::SheetViewKind::Top, drawings::SheetViewKind::Bottom,
                   drawings::SheetViewKind::Isometric, drawings::SheetViewKind::Exploded,
                   drawings::SheetViewKind::ProjectElevation, drawings::SheetViewKind::ProjectPlan})
        viewKind_->addItem(DrawingStudioText::kindName(k), static_cast<int>(k));
    viewScale_ = scaleCombo(viewBox);
    viewAutoDims_ = new QCheckBox(tr("Automatic dimensions"), viewBox);
    vf->addRow(tr("View"), viewKind_);
    vf->addRow(tr("Scale"), viewScale_);
    vf->addRow(viewAutoDims_);
    viewLayout->addLayout(vf);
    auto* placeB = button(tr("Place view…"), viewBox);
    viewLayout->addWidget(placeB);
    auto* partsB = button(tr("Create part drawings…"), viewBox);
    partsB->setObjectName(QStringLiteral("studioPartDrawings"));
    partsB->setToolTip(tr("New sheets with one drawing per distinct part of the ticked items (none ticked = whole "
                          "project): face view with holes and grooves, finished and cut size, edge bands, quantity."));
    viewLayout->addWidget(partsB);
    selViewInfo_ = new QLabel(viewBox);
    selViewInfo_->setWordWrap(true);
    viewLayout->addWidget(selViewInfo_);
    auto* sf = new QFormLayout;
    viewLabel_ = new QLineEdit(viewBox);
    selViewScale_ = scaleCombo(viewBox);
    selViewAutoDims_ = new QCheckBox(tr("Automatic dimensions"), viewBox);
    sf->addRow(tr("Label"), viewLabel_);
    sf->addRow(tr("Scale"), selViewScale_);
    sf->addRow(selViewAutoDims_);
    selViewRun_ = new QSpinBox(viewBox);
    selViewRun_->setObjectName(QStringLiteral("studioViewRun"));
    selViewRun_->setRange(1, 1);
    selViewRun_->setToolTip(tr("Project elevation / plan: which straight run of the items the view shows"));
    selViewQty_ = new QSpinBox(viewBox);
    selViewQty_->setRange(1, 9999);
    selViewQty_->setToolTip(tr("Part drawing: number of identical parts"));
    sf->addRow(tr("Run"), selViewRun_);
    sf->addRow(tr("Quantity"), selViewQty_);
    viewLayout->addLayout(sf);
    auto* applyView = button(tr("Apply view"), viewBox);
    viewLayout->addWidget(applyView);
    leftLayout->addWidget(viewBox);
    leftLayout->addStretch(1);
    auto* leftScroll = new QScrollArea(this);
    leftScroll->setWidget(left);
    leftScroll->setWidgetResizable(true);
    leftScroll->setMinimumWidth(220);

    // --- right: object, layers, findings ------------------------------------------------------
    auto* right = new QWidget(this);
    auto* rightLayout = new QVBoxLayout(right);
    auto* objBox = new QGroupBox(tr("Selected objects"), right);
    auto* of = new QFormLayout(objBox);
    objectInfo_ = new QLabel(objBox);
    objectInfo_->setWordWrap(true);
    of->addRow(objectInfo_);
    lineType_ = new QComboBox(objBox);
    lineType_->addItem(tr("Solid"), static_cast<int>(drawings::DraftLineType::Solid));
    lineType_->addItem(tr("Dashed"), static_cast<int>(drawings::DraftLineType::Dashed));
    lineType_->addItem(tr("Centre line"), static_cast<int>(drawings::DraftLineType::Center));
    weight_ = new QDoubleSpinBox(objBox);
    weight_->setRange(0.05, 2.0);
    weight_->setSingleStep(0.05);
    weight_->setDecimals(2);
    weight_->setValue(0.35);
    weight_->setSuffix(tr(" mm"));
    layer_ = new QComboBox(objBox);
    objectText_ = new QLineEdit(objBox);
    objectText_->setPlaceholderText(tr("Text, or dimension text override (empty = measured)"));
    of->addRow(tr("Line type"), lineType_);
    of->addRow(tr("Line weight"), weight_);
    of->addRow(tr("Layer"), layer_);
    of->addRow(tr("Text"), objectText_);
    auto* applyObj = button(tr("Apply"), objBox);
    of->addRow(applyObj);
    rightLayout->addWidget(objBox);
    auto* layerBox = new QGroupBox(tr("Layers"), right);
    auto* ll = new QVBoxLayout(layerBox);
    layers_ = new QListWidget(layerBox);
    layers_->setMaximumHeight(110);
    ll->addWidget(layers_);
    layerName_ = new QLineEdit(layerBox);
    ll->addWidget(layerName_);
    auto* lb = new FlowLayout; // wraps in a narrow panel
    auto* addLayerB = button(tr("Add"), layerBox);
    auto* renameLayerB = button(tr("Rename"), layerBox);
    auto* colourB = button(tr("Colour…"), layerBox);
    auto* delLayerB = button(tr("Delete"), layerBox);
    for (auto* b : {addLayerB, renameLayerB, colourB, delLayerB}) lb->addWidget(b);
    ll->addLayout(lb);
    rightLayout->addWidget(layerBox);
    rightLayout->addWidget(new QLabel(tr("Findings"), right));
    findings_ = new QListWidget(right);
    findings_->setWordWrap(true);
    rightLayout->addWidget(findings_, 1);
    right->setMinimumWidth(220);

    auto* splitter = new QSplitter(this);
    splitter->addWidget(leftScroll);
    splitter->addWidget(canvas_);
    splitter->addWidget(right);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setStretchFactor(2, 0);
    // The side panels' size hints are wide: without explicit sizes the sheet got what was left
    // (under 200 px in a 1500 px window with the docks open).
    splitter->setSizes({240, 2000, 240});
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(tools);
    layout->addWidget(splitter, 1);
    layout->addWidget(status_);

    // --- wiring -------------------------------------------------------------------------------
    canvas_->commit = [this](DraftDocument d, project::CommandLabel l) { commit(std::move(d), std::move(l)); };
    canvas_->placeViewAt = [this](geometry::Vec2 p) { placeViewAt(p); };
    canvas_->askText = [this](const QString& title, const QString& initial) -> std::optional<QString> {
        bool ok = false;
        const QString t = QInputDialog::getMultiLineText(this, title, tr("Text:"), initial, &ok);
        if (!ok) return std::nullopt;
        return t;
    };
    connect(canvas_, &DraftCanvas::statusChanged, status_, &QLabel::setText);
    connect(canvas_, &DraftCanvas::selectionChanged, this, [this] {
        refreshObjectFields();
        refreshViewFields();
    });
    connect(&session_, &Session::projectChanged, this, [this] {
        dirty_ = true;
        if (isVisible()) reload();
    });
    connect(&session_, &Session::documentReplaced, this, [this] {
        sheet_ = 0;
        dirty_ = true;
        if (isVisible()) reload();
    });
    connect(sheets_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (updating_ || row < 0) return;
        sheet_ = row;
        rerender();
        refreshSheetFields();
    });
    connect(addSheetB, &QPushButton::clicked, this, &DrawingStudio::addSheet);
    connect(delSheetB, &QPushButton::clicked, this, &DrawingStudio::deleteSheet);
    connect(upB, &QPushButton::clicked, this, [this] { moveSheet(-1); });
    connect(downB, &QPushButton::clicked, this, [this] { moveSheet(1); });
    connect(applySheet, &QPushButton::clicked, this, &DrawingStudio::applySheetFields);
    connect(placeB, &QPushButton::clicked, this, [this, placeTool] {
        if (doc_.sheets.empty()) addSheet();
        placeTool->setChecked(true);
        canvas_->setTool(Tool::PlaceView);
    });
    connect(applyView, &QPushButton::clicked, this, &DrawingStudio::applyViewFields);
    connect(partsB, &QPushButton::clicked, this, qOverload<>(&DrawingStudio::createPartDrawings));
    connect(applyObj, &QPushButton::clicked, this, &DrawingStudio::applyObjectFields);
    connect(lineType_, &QComboBox::currentIndexChanged, this, [this] {
        if (updating_) return;
        auto st = canvas_->defaultStyle();
        st.lineType = static_cast<drawings::DraftLineType>(lineType_->currentData().toInt());
        canvas_->setDefaultStyle(st);
    });
    connect(weight_, &QDoubleSpinBox::valueChanged, this, [this](double w) {
        if (updating_) return;
        auto st = canvas_->defaultStyle();
        st.weight = w;
        canvas_->setDefaultStyle(st);
    });
    connect(layer_, &QComboBox::currentIndexChanged, this, [this] {
        if (updating_ || layer_->currentIndex() < 0) return;
        auto st = canvas_->defaultStyle();
        st.layer = layer_->currentData().toString().toStdString();
        canvas_->setDefaultStyle(st);
    });
    connect(layers_, &QListWidget::itemChanged, this, [this](QListWidgetItem*) {
        if (!updating_) applyLayer();
    });
    connect(layers_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0 && static_cast<std::size_t>(row) < doc_.layers.size())
            layerName_->setText(QString::fromStdString(doc_.layers[static_cast<std::size_t>(row)].name));
    });
    connect(addLayerB, &QPushButton::clicked, this, &DrawingStudio::addLayer);
    connect(renameLayerB, &QPushButton::clicked, this, &DrawingStudio::applyLayer);
    connect(colourB, &QPushButton::clicked, this, &DrawingStudio::pickLayerColour);
    connect(delLayerB, &QPushButton::clicked, this, &DrawingStudio::deleteLayer);
}

void DrawingStudio::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (dirty_) reload();
}

void DrawingStudio::reload() {
    dirty_ = false;
    auto d = draftDocument(session_.project());
    loadError_.clear();
    if (d) {
        doc_ = std::move(d).value();
    } else {
        loadError_ = engineText(d.error().message);
        doc_ = DraftDocument{{drawings::defaultLayer()}, {}};
    }
    if (sheet_ >= static_cast<int>(doc_.sheets.size())) sheet_ = std::max(0, static_cast<int>(doc_.sheets.size()) - 1);
    refreshSheetList();
    refreshItems();
    refreshLayers();
    rerender();
    refreshSheetFields();
}

void DrawingStudio::rerender() {
    render_.reset();
    if (session_.resolved() != nullptr && sheet_ < static_cast<int>(doc_.sheets.size())) {
        auto r = renderStudioSheet(doc_, static_cast<std::size_t>(sheet_), session_.resolved()->model);
        if (r) render_ = std::move(r).value();
        else status_->setText(engineText(r.error().message));
    }
    canvas_->setSheet(&doc_, static_cast<std::size_t>(sheet_), render_ ? &*render_ : nullptr);
    refreshFindings();
    refreshObjectFields();
    refreshViewFields();
}

void DrawingStudio::commit(DraftDocument doc, project::CommandLabel label) {
    if (render_ && sheet_ < static_cast<int>(doc.sheets.size()))
        drawings::refreshAnchorPositions(doc.sheets[static_cast<std::size_t>(sheet_)], *render_);
    auto r = session_.execute(setDraftDocumentCommand(std::move(doc), std::move(label)));
    if (!r) status_->setText(engineText(r.error().message));
    if (!isVisible()) reload(); // keep the canvas consistent in tests / hidden use
}

void DrawingStudio::refreshSheetList() {
    updating_ = true;
    sheets_->clear();
    for (std::size_t i = 0; i < doc_.sheets.size(); ++i)
        sheets_->addItem(tr("%1. %2").arg(i + 1).arg(QString::fromStdString(doc_.sheets[i].name)));
    if (!doc_.sheets.empty()) sheets_->setCurrentRow(sheet_);
    updating_ = false;
}

void DrawingStudio::refreshSheetFields() {
    const bool has = sheet_ < static_cast<int>(doc_.sheets.size());
    for (QWidget* w : std::initializer_list<QWidget*>{sheetName_, paper_, orientation_, tProject_, tTitle_, tDrawnBy_,
                                                      tDate_, tScale_, tNotes_, eskdBox_})
        w->setEnabled(has);
    if (!has) return;
    const auto& s = doc_.sheets[static_cast<std::size_t>(sheet_)];
    sheetName_->setText(QString::fromStdString(s.name));
    paper_->setCurrentIndex(std::max(0, paper_->findData(static_cast<int>(s.format))));
    orientation_->setCurrentIndex(std::max(0, orientation_->findData(static_cast<int>(s.orientation))));
    tProject_->setText(QString::fromStdString(s.title.project));
    tTitle_->setText(QString::fromStdString(s.title.title));
    tDrawnBy_->setText(QString::fromStdString(s.title.drawnBy));
    tDate_->setText(QString::fromStdString(s.title.date));
    tScale_->setText(QString::fromStdString(s.title.scale));
    tNotes_->setPlainText(QString::fromStdString(s.title.notes));
    const drawings::EskdTitleData& e = s.eskd;
    eskdBox_->setChecked(s.titleStyle == drawings::TitleBlockStyle::Eskd);
    eDesignation_->setText(QString::fromStdString(e.designation));
    eMaterial_->setText(QString::fromStdString(e.material));
    eMass_->setText(QString::fromStdString(e.mass));
    eLetter_->setText(QString::fromStdString(e.letter));
    eOrganisation_->setText(QString::fromStdString(e.organisation));
    const drawings::EskdSignatory* people[5] = {&e.developer, &e.checker, &e.techControl, &e.normControl, &e.approver};
    for (int i = 0; i < 5; ++i) {
        ePeople_[i][0]->setText(QString::fromStdString(people[i]->surname));
        ePeople_[i][1]->setText(QString::fromStdString(people[i]->date));
    }
}

void DrawingStudio::refreshItems() {
    QStringList ticked;
    for (int i = 0; i < items_->count(); ++i)
        if (items_->item(i)->checkState() == Qt::Checked) ticked << items_->item(i)->data(Qt::UserRole).toString();
    items_->clear();
    for (const auto& item : session_.project().items) {
        auto* it = new QListWidgetItem(QString::fromStdString(item.name()), items_);
        const QString id = QString::fromStdString(item.id());
        it->setData(Qt::UserRole, id);
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
        it->setCheckState(ticked.contains(id) ? Qt::Checked : Qt::Unchecked);
    }
}

void DrawingStudio::refreshLayers() {
    updating_ = true;
    const int row = layers_->currentRow();
    layers_->clear();
    const QString current = layer_->currentData().toString();
    layer_->clear();
    for (const auto& l : doc_.layers) {
        auto* it = new QListWidgetItem(QString::fromStdString(l.name), layers_);
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
        it->setCheckState(l.visible ? Qt::Checked : Qt::Unchecked);
        QPixmap swatch(12, 12);
        swatch.fill(QColor::fromRgb((l.color >> 16) & 0xff, (l.color >> 8) & 0xff, l.color & 0xff));
        it->setIcon(QIcon(swatch));
        layer_->addItem(QString::fromStdString(l.name), QString::fromStdString(l.id));
    }
    layers_->setCurrentRow(std::min(row, layers_->count() - 1));
    layer_->setCurrentIndex(std::max(0, layer_->findData(current)));
    updating_ = false;
}

void DrawingStudio::refreshFindings() {
    findings_->clear();
    if (!loadError_.isEmpty()) findings_->addItem(loadError_);
    if (session_.resolved() == nullptr) findings_->addItem(tr("The project cannot be resolved; views are not drawn."));
    if (render_)
        for (const auto& d : render_->diagnostics) findings_->addItem(engineText(d.message));
}

void DrawingStudio::refreshViewFields() {
    const drawings::SheetView* v = nullptr;
    if (sheet_ < static_cast<int>(doc_.sheets.size()))
        v = drawings::findView(doc_.sheets[static_cast<std::size_t>(sheet_)], canvas_->selectedView());
    for (QWidget* w : std::initializer_list<QWidget*>{viewLabel_, selViewScale_, selViewAutoDims_}) w->setEnabled(v != nullptr);
    selViewRun_->setEnabled(v != nullptr && drawings::isProjectView(v->kind));
    selViewQty_->setEnabled(v != nullptr && v->kind == drawings::SheetViewKind::Part);
    if (v == nullptr) {
        selViewInfo_->setText(tr("Select a view on the sheet to change it (drag to move, Delete to remove)."));
        return;
    }
    selViewInfo_->setText(tr("Selected view: %1").arg(DrawingStudioText::kindName(v->kind)));
    viewLabel_->setText(QString::fromStdString(v->label));
    selViewScale_->setCurrentText(QString::fromStdString(v->scale.text()));
    selViewAutoDims_->setChecked(v->autoDimensions);
    int runs = 1;
    if (drawings::isProjectView(v->kind) && session_.resolved() != nullptr)
        runs = static_cast<int>(runCount(session_.resolved()->model, v->assemblyIds));
    selViewRun_->setRange(1, std::max({1, runs, v->runIndex + 1}));
    selViewRun_->setValue(v->runIndex + 1);
    selViewQty_->setValue(v->quantity);
}

void DrawingStudio::refreshObjectFields() {
    const auto& sel = canvas_->selection();
    const drawings::DraftEntity* e = nullptr;
    if (sel.size() == 1 && sheet_ < static_cast<int>(doc_.sheets.size()))
        e = drawings::findEntity(doc_.sheets[static_cast<std::size_t>(sheet_)], sel.front());
    updating_ = true;
    if (sel.empty()) {
        objectInfo_->setText(tr("Nothing selected: the fields set the style of new objects."));
        objectText_->clear();
    } else if (e == nullptr) {
        objectInfo_->setText(tr("%n objects selected", "", static_cast<int>(sel.size())));
    } else {
        QString info = tr("Object %1").arg(QString::fromStdString(e->id));
        if (const auto* st = render_ ? render_->findEntity(e->id) : nullptr) {
            if (st->measure)
                info += tr(" — measured %1%2")
                            .arg(QString::fromStdString(core::formatLength(st->measure->value)))
                            .arg(st->measure->angle ? QStringLiteral("°") : tr(" mm"));
            if (st->stale) info += tr(" — STALE: %1").arg(QString::fromStdString(st->problem));
        }
        objectInfo_->setText(info);
        lineType_->setCurrentIndex(std::max(0, lineType_->findData(static_cast<int>(e->style.lineType))));
        weight_->setValue(e->style.weight);
        layer_->setCurrentIndex(std::max(0, layer_->findData(QString::fromStdString(e->style.layer))));
        std::string text;
        if (const auto* t = std::get_if<drawings::DraftText>(&e->shape)) text = t->text;
        else if (const auto* l = std::get_if<drawings::DraftLeader>(&e->shape)) text = l->text;
        else if (const auto* d = std::get_if<drawings::DraftDimension>(&e->shape)) text = d->textOverride.value_or("");
        objectText_->setText(QString::fromStdString(text));
    }
    updating_ = false;
}

void DrawingStudio::applyObjectFields() {
    if (sheet_ >= static_cast<int>(doc_.sheets.size()) || canvas_->selection().empty()) return;
    DraftDocument d = doc_;
    auto& sheet = d.sheets[static_cast<std::size_t>(sheet_)];
    const bool single = canvas_->selection().size() == 1;
    for (const auto& id : canvas_->selection()) {
        auto* e = drawings::findEntity(sheet, id);
        if (e == nullptr) continue;
        e->style.lineType = static_cast<drawings::DraftLineType>(lineType_->currentData().toInt());
        e->style.weight = weight_->value();
        e->style.layer = layer_->currentData().toString().toStdString();
        if (!single) continue;
        const std::string text = objectText_->text().toStdString();
        if (auto* t = std::get_if<drawings::DraftText>(&e->shape)) t->text = text.empty() ? t->text : text;
        else if (auto* l = std::get_if<drawings::DraftLeader>(&e->shape)) l->text = text.empty() ? l->text : text;
        else if (auto* dim = std::get_if<drawings::DraftDimension>(&e->shape))
            dim->textOverride = text.empty() ? std::nullopt : std::optional<std::string>(text);
    }
    commit(std::move(d), {"Change drawing objects", {}});
}

drawings::Scale DrawingStudio::scaleOf(const QComboBox* box) const {
    const QStringList parts = box->currentText().split(QLatin1Char(':'));
    bool a = false, b = false;
    const double n = parts.value(0).trimmed().toDouble(&a), m = parts.value(1).trimmed().toDouble(&b);
    if (parts.size() != 2 || !a || !b || n <= 0 || m <= 0) return {0, 1}; // refused by checkDocument
    return {n, m};
}

void DrawingStudio::addSheet() {
    DraftDocument d = doc_;
    const std::size_t index = app::addSheet(d, session_.project(), tr("Sheet %1").arg(d.sheets.size() + 1).toStdString(),
                                            QDate::currentDate().toString(Qt::ISODate).toStdString(),
                                            Preferences::load().eskdTitleBlock ? drawings::TitleBlockStyle::Eskd
                                                                               : drawings::TitleBlockStyle::Simple);
    sheet_ = static_cast<int>(index);
    commit(std::move(d), {"Add drawing sheet", {}});
}

void DrawingStudio::deleteSheet() {
    if (sheet_ >= static_cast<int>(doc_.sheets.size())) return;
    DraftDocument d = doc_;
    d.sheets.erase(d.sheets.begin() + sheet_);
    sheet_ = std::max(0, sheet_ - 1);
    commit(std::move(d), {"Delete drawing sheet", {}});
}

void DrawingStudio::moveSheet(int delta) {
    const int to = sheet_ + delta;
    if (sheet_ >= static_cast<int>(doc_.sheets.size()) || to < 0 || to >= static_cast<int>(doc_.sheets.size())) return;
    DraftDocument d = doc_;
    std::swap(d.sheets[static_cast<std::size_t>(sheet_)], d.sheets[static_cast<std::size_t>(to)]);
    sheet_ = to;
    commit(std::move(d), {"Move drawing sheet", {}});
}

void DrawingStudio::applySheetFields() {
    if (sheet_ >= static_cast<int>(doc_.sheets.size())) return;
    DraftDocument d = doc_;
    auto& s = d.sheets[static_cast<std::size_t>(sheet_)];
    s.name = sheetName_->text().toStdString();
    s.format = static_cast<drawings::PaperFormat>(paper_->currentData().toInt());
    s.orientation = static_cast<drawings::PaperOrientation>(orientation_->currentData().toInt());
    s.title = {tProject_->text().toStdString(), tTitle_->text().toStdString(), tDrawnBy_->text().toStdString(),
               tDate_->text().toStdString(),    tScale_->text().toStdString(), tNotes_->toPlainText().toStdString()};
    s.titleStyle = eskdBox_->isChecked() ? drawings::TitleBlockStyle::Eskd : drawings::TitleBlockStyle::Simple;
    s.eskd.designation = eDesignation_->text().toStdString();
    s.eskd.material = eMaterial_->text().toStdString();
    s.eskd.mass = eMass_->text().toStdString();
    s.eskd.letter = eLetter_->text().toStdString();
    s.eskd.organisation = eOrganisation_->text().toStdString();
    drawings::EskdSignatory* people[5] = {&s.eskd.developer, &s.eskd.checker, &s.eskd.techControl,
                                          &s.eskd.normControl, &s.eskd.approver};
    for (int i = 0; i < 5; ++i)
        *people[i] = {ePeople_[i][0]->text().toStdString(), ePeople_[i][1]->text().toStdString()};
    commit(std::move(d), {"Change drawing sheet", {}});
}

void DrawingStudio::applyViewFields() {
    if (sheet_ >= static_cast<int>(doc_.sheets.size())) return;
    DraftDocument d = doc_;
    auto* v = drawings::findView(d.sheets[static_cast<std::size_t>(sheet_)], canvas_->selectedView());
    if (v == nullptr) return;
    const drawings::Scale old = v->scale;
    v->scale = scaleOf(selViewScale_);
    // Keep the view centre in place when the scale changes.
    if (render_ && v->scale.factor() > 0)
        if (const auto* rv = render_->findView(v->id); rv != nullptr && rv->ok) {
            const geometry::Vec2 c = rv->paperBounds.center();
            v->origin = c + (v->origin - c) * (v->scale.factor() / old.factor());
        }
    v->label = viewLabel_->text().toStdString();
    v->autoDimensions = selViewAutoDims_->isChecked();
    if (drawings::isProjectView(v->kind)) v->runIndex = selViewRun_->value() - 1;
    if (v->kind == drawings::SheetViewKind::Part) v->quantity = selViewQty_->value();
    commit(std::move(d), {"Change drawing view", {}});
}

void DrawingStudio::placeViewAt(geometry::Vec2 paper) {
    if (session_.resolved() == nullptr) return;
    if (doc_.sheets.empty()) addSheet();
    DraftDocument d = doc_;
    std::vector<std::string> ids;
    for (int i = 0; i < items_->count(); ++i)
        if (items_->item(i)->checkState() == Qt::Checked)
            ids.push_back(items_->item(i)->data(Qt::UserRole).toString().toStdString());
    const auto kind = static_cast<drawings::SheetViewKind>(viewKind_->currentData().toInt());
    auto r = placeViews(d, static_cast<std::size_t>(sheet_), session_.resolved()->model, std::move(ids), kind,
                        scaleOf(viewScale_), paper);
    if (!r) {
        status_->setText(engineText(r.error().message));
        return;
    }
    for (const std::string& id : r.value())
        if (auto* v = drawings::findView(d.sheets[static_cast<std::size_t>(sheet_)], id))
            v->autoDimensions =
                (viewAutoDims_->isChecked() || drawings::isProjectView(kind)) && kind != drawings::SheetViewKind::Exploded;
    commit(std::move(d), {"Place drawing view", {}});
    canvas_->selectView(r.value().front());
    if (r.value().size() > 1)
        status_->setText(tr("The items form %n straight runs: one view per run was placed.", "",
                            static_cast<int>(r.value().size())));
}

void DrawingStudio::createPartDrawings() {
    if (session_.resolved() == nullptr) return;
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Create part drawings"));
    auto* filter = new QComboBox(&dialog);
    filter->addItem(tr("All parts"), static_cast<int>(PartDrawingFilter::All));
    filter->addItem(tr("Only parts with machining"), static_cast<int>(PartDrawingFilter::Machined));
    filter->addItem(tr("Only shaped parts"), static_cast<int>(PartDrawingFilter::Shaped));
    auto* paper = new QComboBox(&dialog);
    paper->addItem(tr("A4 portrait"), 0);
    paper->addItem(tr("A4 landscape"), 1);
    paper->addItem(tr("A3 landscape"), 2);
    auto* eskd = new QCheckBox(tr("ESKD title block"), &dialog);
    eskd->setChecked(Preferences::load().eskdTitleBlock);
    auto* form = new QFormLayout(&dialog);
    form->addRow(new QLabel(tr("One drawing per distinct part of the ticked items (none ticked = whole project); "
                               "identical parts are drawn once with their quantity."),
                            &dialog));
    form->addRow(tr("Parts"), filter);
    form->addRow(tr("Paper"), paper);
    form->addRow(eskd);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    form->addRow(buttons);
    if (dialog.exec() != QDialog::Accepted) return;
    PartDrawingSheetsOptions o;
    o.filter = static_cast<PartDrawingFilter>(filter->currentData().toInt());
    const int p = paper->currentData().toInt();
    o.format = p == 2 ? drawings::PaperFormat::A3 : drawings::PaperFormat::A4;
    o.orientation = p == 0 ? drawings::PaperOrientation::Portrait : drawings::PaperOrientation::Landscape;
    o.titleStyle = eskd->isChecked() ? drawings::TitleBlockStyle::Eskd : drawings::TitleBlockStyle::Simple;
    createPartDrawings(o);
}

void DrawingStudio::createPartDrawings(const PartDrawingSheetsOptions& options) {
    if (session_.resolved() == nullptr) return;
    PartDrawingSheetsOptions o = options;
    if (o.itemIds.empty())
        for (int i = 0; i < items_->count(); ++i)
            if (items_->item(i)->checkState() == Qt::Checked)
                o.itemIds.push_back(items_->item(i)->data(Qt::UserRole).toString().toStdString());
    if (o.date.empty()) o.date = QDate::currentDate().toString(Qt::ISODate).toStdString();
    DraftDocument d = doc_;
    auto r = addPartDrawingSheets(d, session_.project(), session_.resolved()->model, o,
                                  tr("Part drawings").toStdString(), tr("No. %1 — %2"));
    if (!r) {
        status_->setText(engineText(r.error().message));
        return;
    }
    sheet_ = static_cast<int>(r.value().sheets.front());
    commit(std::move(d), {"Create part drawings", {}});
    status_->setText(tr("%n part drawing(s) on %1 new sheet(s).", "", static_cast<int>(r.value().groups.size()))
                         .arg(r.value().sheets.size()));
}

void DrawingStudio::addLayer() {
    DraftDocument d = doc_;
    drawings::DraftLayer l;
    l.id = drawings::nextId(d, "L");
    l.name = layerName_->text().isEmpty() ? l.id : layerName_->text().toStdString();
    d.layers.push_back(l);
    commit(std::move(d), {"Change drawing layers", {}});
}

void DrawingStudio::applyLayer() {
    DraftDocument d = doc_;
    for (int i = 0; i < layers_->count() && i < static_cast<int>(d.layers.size()); ++i)
        d.layers[static_cast<std::size_t>(i)].visible = layers_->item(i)->checkState() == Qt::Checked;
    const int row = layers_->currentRow();
    if (row >= 0 && row < static_cast<int>(d.layers.size()) && !layerName_->text().isEmpty())
        d.layers[static_cast<std::size_t>(row)].name = layerName_->text().toStdString();
    if (d == doc_) return;
    commit(std::move(d), {"Change drawing layers", {}});
}

void DrawingStudio::pickLayerColour() {
    const int row = layers_->currentRow();
    if (row < 0 || row >= static_cast<int>(doc_.layers.size())) return;
    const auto c0 = doc_.layers[static_cast<std::size_t>(row)].color;
    const QColor c = QColorDialog::getColor(QColor::fromRgb((c0 >> 16) & 0xff, (c0 >> 8) & 0xff, c0 & 0xff), this);
    if (!c.isValid()) return;
    DraftDocument d = doc_;
    d.layers[static_cast<std::size_t>(row)].color =
        (static_cast<std::uint32_t>(c.red()) << 16) | (static_cast<std::uint32_t>(c.green()) << 8) |
        static_cast<std::uint32_t>(c.blue());
    commit(std::move(d), {"Change drawing layers", {}});
}

void DrawingStudio::deleteLayer() {
    const int row = layers_->currentRow();
    if (row < 0 || row >= static_cast<int>(doc_.layers.size())) return;
    const std::string id = doc_.layers[static_cast<std::size_t>(row)].id;
    if (id == drawings::kDefaultLayerId) {
        status_->setText(tr("Layer 0 cannot be deleted."));
        return;
    }
    for (const auto& s : doc_.sheets)
        for (const auto& e : s.entities)
            if (e.style.layer == id) {
                status_->setText(tr("The layer is still used by object %1 on sheet “%2”.")
                                     .arg(QString::fromStdString(e.id), QString::fromStdString(s.name)));
                return;
            }
    DraftDocument d = doc_;
    d.layers.erase(d.layers.begin() + row);
    commit(std::move(d), {"Change drawing layers", {}});
}

std::optional<std::vector<drawings::Sheet>> DrawingStudio::exportSheets() {
    if (session_.resolved() == nullptr) return std::nullopt;
    auto s = renderAllSheets(doc_, session_.resolved()->model);
    if (!s) {
        QMessageBox::information(this, tr("Export"), engineText(s.error().message));
        return std::nullopt;
    }
    return std::move(s).value();
}

void DrawingStudio::exportPdf() {
    auto sheets = exportSheets();
    if (!sheets) return;
    const QString file =
        QFileDialog::getSaveFileName(this, tr("Export drawing sheets as PDF"), 
            exportBasePath(QString::fromStdString(session_.filePath().string()), QString::fromStdString(session_.project().metadata.name)) + QLatin1Char('-') + tr("drawing.pdf"),
            tr("PDF files (*.pdf)"));
    if (file.isEmpty()) return;
    auto r = exportStudioPdf(*sheets, file.toStdString(), session_.project().metadata.name);
    if (!r) QMessageBox::critical(this, tr("Export failed"), engineText(r.error().message));
}

void DrawingStudio::exportSvg() {
    auto sheets = exportSheets();
    if (!sheets) return;
    const QString file =
        QFileDialog::getSaveFileName(this, tr("Export drawing sheets as SVG"), 
            exportBasePath(QString::fromStdString(session_.filePath().string()), QString::fromStdString(session_.project().metadata.name)) + QLatin1Char('-') + tr("drawing.svg"),
            tr("SVG files (*.svg)"));
    if (file.isEmpty()) return;
    auto r = exportStudioSvg(*sheets, file.toStdString());
    if (!r) QMessageBox::critical(this, tr("Export failed"), engineText(r.error().message));
}

void DrawingStudio::exportDxf() {
    auto sheets = exportSheets();
    if (!sheets) return;
    const QString file =
        QFileDialog::getSaveFileName(this, tr("Export drawing sheets as DXF"), 
            exportBasePath(QString::fromStdString(session_.filePath().string()), QString::fromStdString(session_.project().metadata.name)) + QLatin1Char('-') + tr("drawing.dxf"),
            tr("DXF files (*.dxf)"));
    if (file.isEmpty()) return;
    auto r = exportStudioDxf(*sheets, file.toStdString());
    if (!r) QMessageBox::critical(this, tr("Export failed"), engineText(r.error().message));
    else
        QMessageBox::information(this, tr("Export"),
                                 tr("One DXF per sheet, paper space 1:1 in millimetres (model size = paper size divided "
                                    "by the view scale)."));
}

void DrawingStudio::print() {
    auto sheets = exportSheets();
    if (!sheets) return;
    QPrinter printer(QPrinter::HighResolution);
    QPrintDialog dialog(&printer, this);
    dialog.setWindowTitle(tr("Print drawing sheets"));
    if (dialog.exec() != QDialog::Accepted) return;
    printing::PrintOptions options;
    options.mode = printing::PrintMode::ExactScale;
    options.plan.tileLabel = tr("{row}/{col}").toStdString();
    options.plan.scaledLabel = tr("Scaled to {percent} % — not to scale").toStdString();
    auto r = printing::printSheets(printer, *sheets, options, nullptr);
    if (!r && r.error().code == core::ErrorCode::ConstraintViolation) {
        if (QMessageBox::question(this, tr("Print drawing sheets"),
                                  tr("The sheet does not fit the printable area at exact scale:\n%1\n\nPrint it scaled "
                                     "to fit the page instead? The printout will then NOT be to scale.")
                                      .arg(engineText(r.error().message))) != QMessageBox::Yes)
            return;
        options.mode = printing::PrintMode::FitToPage;
        r = printing::printSheets(printer, *sheets, options, nullptr);
    }
    if (!r) QMessageBox::critical(this, tr("Printing failed"), engineText(r.error().message));
}

} // namespace fos::app::gui
