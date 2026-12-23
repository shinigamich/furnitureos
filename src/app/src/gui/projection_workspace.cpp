// SPDX-License-Identifier: AGPL-3.0-only
#include "projection_workspace.hpp"

#include "fos/app/session.hpp"
#include "icons.hpp"
#include "projection_canvas.hpp"
#include "projection_controller.hpp"
#include "projection_tool_options.hpp"
#include "theme_manager.hpp"

#include <QAction>
#include <QActionGroup>
#include <QEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QFontMetrics>
#include <QLabel>
#include <QMenu>
#include <QSettings>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace fos::app::gui {

ProjectionWorkspace::ProjectionWorkspace(Session& session, QWidget* parent) : QWidget(parent), session_(session) {
    setObjectName(QStringLiteral("projectionWorkspace"));
    controller_ = new ProjectionController(session_, this);
    main_ = new ProjectionCanvas(*controller_, ProjectionView::Front, this);
    main_->setObjectName(QStringLiteral("projectionMainCanvas"));
    front_ = new ProjectionCanvas(*controller_, ProjectionView::Front, this);
    top_ = new ProjectionCanvas(*controller_, ProjectionView::Top, this);
    side_ = new ProjectionCanvas(*controller_, ProjectionView::Right, this);
    legend_ = new QLabel(this);
    legend_->setObjectName(QStringLiteral("projectionLegend"));
    legend_->setWordWrap(true);
    legend_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    legend_->setMargin(12);
    legend_->setText(
        tr("<b>Projections</b><br>Third-angle layout: top view above the front view, right side view to its "
           "right; all three share one scale and their axes line up.<br><br>Click a part to select it (Ctrl adds), "
           "click an edge to select the edge. Drag an edge to resize it (snaps to other edges and the grid; Alt: no "
           "snapping) or type its size; drag a part to move it (Ctrl: copy); arrow keys nudge by 1 mm (Shift: 10 mm). "
           "Wheel zooms about the cursor, middle or right drag pans, Home fits."));

    grid_ = new QGridLayout;
    grid_->setContentsMargins(0, 0, 0, 0);
    grid_->setSpacing(2);
    // Single layout: main_ over both rows / columns; 3-view: top (0,0), legend (0,1), front (1,0), side (1,1).
    // Equal stretches keep the cells of a row the same height and of a column the same width,
    // which (with the shared camera) aligns the views like a technical drawing.
    grid_->addWidget(main_, 0, 0, 2, 2);
    grid_->addWidget(top_, 0, 0);
    grid_->addWidget(legend_, 0, 1);
    grid_->addWidget(front_, 1, 0);
    grid_->addWidget(side_, 1, 1);
    grid_->setRowStretch(0, 1);
    grid_->setRowStretch(1, 1);
    grid_->setColumnStretch(0, 1);
    grid_->setColumnStretch(1, 1);

    auto* hint = new QLabel(tr("S select · R draw · I fill · V move · C copy · E stretch · W round corner · N notch · D hole · "
                               "J groove · L measure · H hide · F3 object snap · Del delete · Ctrl+1..6 views · Ctrl+0 "
                               "three views · more keys in the toolbar menus"),
                            this);
    hint->setObjectName(QStringLiteral("projectionHint"));
    hint->setWordWrap(true);
    stepHint_ = new QLabel(this);
    stepHint_->setObjectName(QStringLiteral("projectionStepHint"));
    stepHint_->setWordWrap(true);
    QFont stepFont = stepHint_->font();
    stepFont.setBold(true);
    stepHint_->setFont(stepFont);
    // Always two lines: the drawing must not jump when a longer hint comes while the mouse moves.
    stepHint_->setMinimumHeight(2 * QFontMetrics(stepFont).lineSpacing());
    stepHint_->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    layout->addLayout(grid_, 1);
    layout->addWidget(stepHint_);
    layout->addWidget(hint);

    for (ProjectionCanvas* c : {main_, front_, top_, side_}) {
        connect(c, &ProjectionCanvas::fitRequested, this, &ProjectionWorkspace::fit);
        c->installEventFilter(this);
    }
    connect(controller_, &ProjectionController::hintChanged, this, [this](const QString& text, bool error) {
        stepHint_->setText(text);
        QPalette pal = stepHint_->palette();
        pal.setColor(QPalette::WindowText,
                     error ? ThemeManager::instance().warningText() : palette().color(QPalette::WindowText));
        stepHint_->setPalette(pal);
    });
    connect(controller_, &ProjectionController::message, this, &ProjectionWorkspace::statusMessage);
    connect(controller_, &ProjectionController::toolChanged, this, &ProjectionWorkspace::syncActions);
    connect(&session_, &Session::documentReplaced, this, [this] {
        fitPending_ = true;
        fitted_ = false;
        if (isVisible()) QTimer::singleShot(0, this, &ProjectionWorkspace::fit);
    });

    connect(&session_, &Session::projectChanged, this, [this] {
        // The first parts of an empty project: fit them once.
        if (!fitted_ && isVisible()) QTimer::singleShot(0, this, &ProjectionWorkspace::fit);
    });

    buildToolBar();
    setThreeViews(false);
    controller_->setHint(main_->stepHint());
    stepHint_->setText(controller_->hint());
}

void ProjectionWorkspace::buildToolBar() {
    toolBar_ = new QToolBar(tr("Projections"), this);
    toolBar_->setObjectName(QStringLiteral("projectionToolbar"));
    auto make = [this](const QString& text, const char* name, const char* icon, const QString& tip) {
        auto* a = new QAction(text, this);
        a->setObjectName(QString::fromLatin1(name));
        if (icon) setActionIcon(a, QString::fromLatin1(icon));
        a->setToolTip(tip);
        return a;
    };

    // Tools (the keys are handled by the views; the shortcut shown in the tooltip only).
    auto* tools = new QActionGroup(this);
    const struct {
        ProjectionTool tool;
        QString text;
        const char* name;
        const char* icon;
        QKeySequence key;
        QString tip;
    } toolDefs[] = {
        {ProjectionTool::Select, tr("Select"), "actionProjSelect", "tool-select", QKeySequence(Qt::Key_S),
         tr("Select parts and edges; drag edges to resize, parts to move (Ctrl: copy)")},
        {ProjectionTool::DrawPanel, tr("Draw panel"), "actionProjDrawPanel", "proj-draw-rect", QKeySequence(Qt::Key_R),
         tr("Draw a new panel as a rectangle in the view (type 600x400 Enter for an exact size)")},
        {ProjectionTool::Mirror, tr("Mirror"), "actionProjMirror", "tool-mirror", QKeySequence(Qt::Key_M),
         tr("Mirror copies of the selection about a vertical line through the clicked point (Shift: horizontal "
            "line, Ctrl: mirror without keeping the originals)")},
        {ProjectionTool::Scale, tr("Scale"), "actionProjScale", "tool-scale", QKeySequence(Qt::Key_K),
         tr("Scale the selected free panels: click the base point, type the new width and / or height")},
        {ProjectionTool::Stretch, tr("Stretch"), "actionProjStretch", "proj-stretch", QKeySequence(Qt::Key_E),
         tr("Stretch: cross the edges to move with a box, then pick the base and target points (or type @dx,dy); "
            "parts crossing the box get longer or shorter, parts inside it move")},
        {ProjectionTool::Fill, tr("Fill opening"), "actionProjFill", "proj-fill", QKeySequence(Qt::Key_I),
         tr("Fill an opening between panels: point into the gap (its size shows), click to add shelves, partitions "
            "or a frontal panel sized to it (options in the toolbar)")},
        {ProjectionTool::Move, tr("Move by points"), "actionProjMove", "tool-move", QKeySequence(Qt::Key_V),
         tr("Move the selection from a base point to a target point (object snaps, or type @dx,dy)")},
        {ProjectionTool::Copy, tr("Copy by points"), "actionProjCopy", "proj-copy", QKeySequence(Qt::Key_C),
         tr("Copy the selection from a base point to target points; copies repeat until Esc")},
        {ProjectionTool::ArrayBetween, tr("Array between points"), "actionProjArrayBetween", "proj-array-between",
         QKeySequence(Qt::SHIFT | Qt::Key_A),
         tr("Array between points: pick the base point and where the last copy goes, type the number of copies")},
        {ProjectionTool::RoundCorner, tr("Round corner"), "actionProjRoundCorner", "proj-round-corner",
         QKeySequence(Qt::Key_W),
         tr("Round a corner of a panel seen face-on: click the corner, type the radius (the last one is remembered)")},
        {ProjectionTool::Chamfer, tr("Chamfer"), "actionProjChamfer", "proj-chamfer",
         QKeySequence(Qt::SHIFT | Qt::Key_W),
         tr("Cut a corner of a panel seen face-on: click the corner, type one size or both")},
        {ProjectionTool::Notch, tr("Notch"), "actionProjNotch", "proj-notch", QKeySequence(Qt::Key_N),
         tr("Cut a rectangle out of a side or corner of a panel: drag it, click two corners or type its size")},
        {ProjectionTool::OpeningRect, tr("Opening rectangle"), "actionProjOpeningRect", "proj-opening-rect",
         QKeySequence(Qt::SHIFT | Qt::Key_N),
         tr("Cut a rectangular opening through a panel (sink, hob, cable outlet)")},
        {ProjectionTool::OpeningCircle, tr("Opening circle"), "actionProjOpeningCircle", "proj-opening-circle",
         QKeySequence(), tr("Cut a round opening through a panel: click the centre, type the diameter")},
        {ProjectionTool::Hole, tr("Hole"), "actionProjHole", "proj-hole", QKeySequence(Qt::Key_D),
         tr("Drill a hole into the face or edge you look at; the distances to the panel edges show")},
        {ProjectionTool::HoleRow, tr("Hole row"), "actionProjHoleRow", "proj-hole-row",
         QKeySequence(Qt::SHIFT | Qt::Key_D),
         tr("Drill a row of holes at a constant pitch (32 mm system): click the first hole and the direction")},
        {ProjectionTool::Groove, tr("Groove"), "actionProjGroove", "proj-groove", QKeySequence(Qt::Key_J),
         tr("Mill a groove along a panel edge: click where its centre line starts and ends")},
        {ProjectionTool::Pocket, tr("Pocket"), "actionProjPocket", "proj-pocket", QKeySequence(Qt::SHIFT | Qt::Key_J),
         tr("Mill a rectangular pocket into the face you look at")},
        {ProjectionTool::Measure, tr("Measure"), "actionProjMeasure", "measure", QKeySequence(Qt::Key_L),
         tr("Measure between two points: distance, ΔX, ΔY and angle (changes nothing)")},
        {ProjectionTool::CopyMachining, tr("Copy machining to…"), "actionProjCopyMachining", "proj-copy-machining",
         QKeySequence(),
         tr("Copy all holes, grooves and pockets of the selected panel to another panel: click it (mirrored for a left "
            "and a right side)")},
    };
    for (const auto& d : toolDefs) {
        QAction* a = make(d.text, d.name, d.icon, d.tip);
        a->setCheckable(true);
        a->setShortcut(d.key);
        a->setShortcutContext(Qt::WidgetShortcut); // never fires: the focused view handles the key
        tools->addAction(a);
        toolActions_.push_back(a);
        connect(a, &QAction::triggered, this, [this, t = d.tool] { controller_->setTool(t); });
    }
    using T = ProjectionTool;
    const auto toolAction = [this](T t) { return toolActions_[static_cast<std::size_t>(t)]; };
    toolBar_->addAction(toolAction(T::Select));
    addToolGroup("projectionDrawGroup", tr("Draw"), {T::DrawPanel, T::Fill});
    QToolButton* moveGroup = addToolGroup("projectionMoveGroup", tr("Move and copy"), {T::Move, T::Copy, T::ArrayBetween});
    QToolButton* changeGroup = addToolGroup("projectionChangeGroup", tr("Change"), {T::Stretch, T::Mirror, T::Scale});
    QToolButton* shapeGroup = addToolGroup("projectionShapeGroup", tr("Shape"),
                                           {T::RoundCorner, T::Chamfer, T::Notch, T::OpeningRect, T::OpeningCircle});
    QToolButton* machiningGroup =
        addToolGroup("projectionMachiningGroup", tr("Machining"), {T::Hole, T::HoleRow, T::Groove, T::Pocket});
    toolBar_->addAction(toolAction(T::Measure));
    QAction* resetShape = make(tr("Reset shape"), "actionProjResetShape", "proj-reset-shape",
                               tr("Back to a plain rectangle: removes the corners, notches and openings of the "
                                  "selected panel"));
    connect(resetShape, &QAction::triggered, this, [this] { controller_->resetShape(); });
    shapeGroup->menu()->addSeparator();
    shapeGroup->menu()->addAction(resetShape);
    QAction* del = make(tr("Delete"), "actionProjDelete", "delete", tr("Delete the selected items, or the selected hole, groove, pocket or opening (one undo step)"));
    connect(del, &QAction::triggered, this, [this] { controller_->deleteSelection(); });
    toolBar_->addAction(del);

    // Fill opening options (shown while the tool is active).
    fillBar_ = new ProjectionFillOptionsBar(*controller_, toolBar_);
    fillBarAction_ = toolBar_->addWidget(fillBar_);
    fillBarAction_->setVisible(false);
    machiningBar_ = new ProjectionMachiningOptionsBar(*controller_, toolBar_);
    machiningBarAction_ = toolBar_->addWidget(machiningBar_);
    machiningBarAction_->setVisible(false);
    // Copies of the selected feature: in the Machining list, and here while a feature is selected.
    QAction* mirrorH = make(tr("Mirror across the panel ↔"), "actionProjMirrorFeatureH", "proj-mirror-feature-h",
                            tr("Add a copy of the selected hole, hole row, groove, pocket or opening, mirrored left to right "
                               "about the middle of the panel"));
    mirrorH->setIconText(tr("Mirror ↔"));
    connect(mirrorH, &QAction::triggered, this,
            [this] { controller_->mirrorSelectedFeature(activeCanvas()->view(), ViewMirror::LeftRight); });
    QAction* mirrorV = make(tr("Mirror across the panel ↕"), "actionProjMirrorFeatureV", "proj-mirror-feature-v",
                            tr("Add a copy of the selected hole, hole row, groove, pocket or opening, mirrored top to bottom "
                               "about the middle of the panel"));
    mirrorV->setIconText(tr("Mirror ↕"));
    connect(mirrorV, &QAction::triggered, this,
            [this] { controller_->mirrorSelectedFeature(activeCanvas()->view(), ViewMirror::TopBottom); });
    QAction* copyMachining = toolAction(T::CopyMachining);
    copyMachining->setIconText(tr("Copy to…"));
    machiningGroup->menu()->addSeparator();
    auto* featureBar = new QWidget(toolBar_);
    featureBar->setObjectName(QStringLiteral("projectionFeatureBar"));
    auto* featureRow = new QHBoxLayout(featureBar);
    featureRow->setContentsMargins(2, 0, 2, 0);
    featureRow->setSpacing(0);
    for (QAction* a : {mirrorH, mirrorV, copyMachining}) {
        machiningGroup->menu()->addAction(a);
        auto* button = new QToolButton(featureBar);
        button->setDefaultAction(a);
        button->setAutoRaise(true);
        button->setIconSize(toolBar_->iconSize());
        button->setToolButtonStyle(toolBar_->toolButtonStyle());
        featureRow->addWidget(button);
    }
    featureActions_ = {mirrorH, mirrorV};
    featureBarAction_ = toolBar_->addWidget(featureBar);
    syncFeatureActions();
    connect(controller_, &ProjectionController::changed, this, &ProjectionWorkspace::syncFeatureActions);
    toolBar_->addSeparator();

    // Actions on the selection, in the view that has (or last had) the focus. The keys are
    // handled by the views (display only here, like the tools).
    auto viewKey = [](QAction* a, const QKeySequence& key) {
        a->setShortcut(key);
        a->setShortcutContext(Qt::WidgetShortcut);
    };
    QAction* array = make(tr("Array…"), "actionProjArray", "proj-array",
                          tr("Linear array of the selection: number of copies and the step to the right / up"));
    viewKey(array, QKeySequence(Qt::Key_A));
    connect(array, &QAction::triggered, this, [this] {
        ProjectionCanvas* c = activeCanvas();
        c->setFocus();
        c->openArrayEntry();
    });
    moveGroup->menu()->addSeparator();
    moveGroup->menu()->addAction(array);
    QAction* rotL = make(tr("Rotate 90° left"), "actionProjRotateCcw", "tool-rotate",
                         tr("Rotate the selection 90° counter-clockwise as seen in the view, about its centre"));
    viewKey(rotL, QKeySequence(Qt::SHIFT | Qt::Key_R));
    connect(rotL, &QAction::triggered, this, [this] { controller_->rotateSelection(activeCanvas()->view(), 1); });
    changeGroup->menu()->addSeparator();
    changeGroup->menu()->addAction(rotL);
    QAction* rotR = make(tr("Rotate 90° right"), "actionProjRotateCw", "proj-rotate-cw",
                         tr("Rotate the selection 90° clockwise as seen in the view, about its centre"));
    viewKey(rotR, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_R));
    connect(rotR, &QAction::triggered, this, [this] { controller_->rotateSelection(activeCanvas()->view(), -1); });
    changeGroup->menu()->addAction(rotR);

    auto* alignButton = new QToolButton(toolBar_);
    alignButton->setObjectName(QStringLiteral("projectionAlignButton"));
    alignButton->setIcon(fosIcon(QStringLiteral("proj-align")));
    alignButton->setPopupMode(QToolButton::InstantPopup);
    alignButton->setToolTip(tr("Align the selection to the first selected item, or distribute it evenly"));
    auto* alignMenu = new QMenu(alignButton);
    const struct {
        ViewAlign edge;
        const char* name;
        QString text;
    } aligns[] = {
        {ViewAlign::Left, "actionProjAlignLeft", tr("Align left")},
        {ViewAlign::Right, "actionProjAlignRight", tr("Align right")},
        {ViewAlign::Top, "actionProjAlignTop", tr("Align top")},
        {ViewAlign::Bottom, "actionProjAlignBottom", tr("Align bottom")},
        {ViewAlign::CentreH, "actionProjAlignCentreH", tr("Centre horizontally")},
        {ViewAlign::CentreV, "actionProjAlignCentreV", tr("Centre vertically")},
    };
    for (const auto& d : aligns) {
        QAction* a = alignMenu->addAction(d.text);
        a->setObjectName(QString::fromLatin1(d.name));
        connect(a, &QAction::triggered, this, [this, e = d.edge] { controller_->alignSelection(activeCanvas()->view(), e); });
    }
    alignMenu->addSeparator();
    QAction* distH = alignMenu->addAction(fosIcon(QStringLiteral("proj-distribute")), tr("Distribute horizontally"));
    distH->setObjectName(QStringLiteral("actionProjDistributeH"));
    connect(distH, &QAction::triggered, this, [this] { controller_->distributeSelection(activeCanvas()->view(), true); });
    QAction* distV = alignMenu->addAction(tr("Distribute vertically"));
    distV->setObjectName(QStringLiteral("actionProjDistributeV"));
    connect(distV, &QAction::triggered, this, [this] { controller_->distributeSelection(activeCanvas()->view(), false); });
    alignButton->setMenu(alignMenu);
    toolBar_->addWidget(alignButton);
    toolBar_->addSeparator();

    // View switcher (Ctrl+1..6 while the workspace has the focus).
    auto* viewButton = new QToolButton(toolBar_);
    viewButton_ = viewButton;
    viewButton->setObjectName(QStringLiteral("projectionViewButton"));
    viewButton->setIcon(fosIcon(QStringLiteral("proj-single-view")));
    viewButton->setPopupMode(QToolButton::InstantPopup);
    viewButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    viewButton->setToolTip(tr("View shown in the single view (Ctrl+1..6)"));
    auto* viewMenu = new QMenu(viewButton);
    auto* views = new QActionGroup(this);
    const ProjectionView order[] = {ProjectionView::Front, ProjectionView::Top,  ProjectionView::Left,
                                    ProjectionView::Right, ProjectionView::Back, ProjectionView::Bottom};
    int n = 1;
    for (ProjectionView v : order) {
        auto* a = new QAction(projectionViewName(v), this);
        a->setObjectName(QStringLiteral("actionProjView_%1").arg(QString::fromLatin1(fos::app::toString(v))));
        a->setCheckable(true);
        a->setShortcut(QKeySequence(Qt::CTRL | static_cast<Qt::Key>(Qt::Key_0 + n++)));
        a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        a->setData(static_cast<int>(v));
        addAction(a); // shortcut active while the workspace (or a child) has the focus
        views->addAction(a);
        viewMenu->addAction(a);
        viewActions_.push_back(a);
        connect(a, &QAction::triggered, this, [this, v, viewButton] {
            setView(v);
            viewButton->setText(projectionViewName(v));
        });
    }
    viewButton->setMenu(viewMenu);
    viewButton->setText(projectionViewName(ProjectionView::Front));
    toolBar_->addWidget(viewButton);

    threeAction_ = make(tr("Three views"), "actionProjThreeViews", "proj-three-views",
                        tr("Front, top and right side views laid out like a technical drawing"));
    threeAction_->setCheckable(true);
    threeAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_0));
    threeAction_->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    addAction(threeAction_);
    connect(threeAction_, &QAction::toggled, this, &ProjectionWorkspace::setThreeViews);
    toolBar_->addAction(threeAction_);
    toolBar_->addSeparator();

    showMachining_ = make(tr("Show machining"), "actionProjShowMachining", "proj-machining",
                          tr("Draw the holes, grooves and pockets (dashed: on the far side or seen from the side)"));
    showMachining_->setCheckable(true);
    showMachining_->setChecked(controller_->showMachining());
    connect(showMachining_, &QAction::toggled, controller_, &ProjectionController::setShowMachining);
    toolBar_->addAction(showMachining_);
    visibilityButton_ = new QToolButton(toolBar_);
    visibilityButton_->setObjectName(QStringLiteral("projectionVisibilityButton"));
    visibilityButton_->setIcon(fosIcon(QStringLiteral("hide")));
    visibilityButton_->setText(tr("Hide"));
    visibilityButton_->setPopupMode(QToolButton::InstantPopup);
    visibilityButton_->setToolTip(tr("Hide or isolate the selected parts, here and in the 3D view"));
    visibilityButton_->setMenu(new QMenu(visibilityButton_));
    visibilityAction_ = toolBar_->addWidget(visibilityButton_);
    visibilityAction_->setVisible(false); // until the application gives its actions
    auto* displayButton = new QToolButton(toolBar_);
    displayButton->setObjectName(QStringLiteral("projectionDisplayButton"));
    displayButton->setIcon(fosIcon(QStringLiteral("display-mode")));
    displayButton->setText(tr("Display"));
    displayButton->setPopupMode(QToolButton::InstantPopup);
    displayButton->setToolTip(tr("Hidden edges and material colours"));
    auto* displayMenu = new QMenu(displayButton);
    displayButton->setMenu(displayMenu);
    toolBar_->addWidget(displayButton);
    QAction* hidden = make(tr("Hidden edges"), "actionProjHidden", "proj-hidden",
                           tr("Show the edges of parts behind other parts as dashed lines"));
    hidden->setCheckable(true);
    connect(hidden, &QAction::toggled, controller_, &ProjectionController::setShowHidden);
    displayMenu->addAction(hidden);
    QAction* snap = make(tr("Snap"), "actionProjSnap", "proj-snap",
                         tr("Snap to the other parts' edges and the 10 mm grid (hold Alt while dragging to turn it off)"));
    snap->setCheckable(true);
    snap->setChecked(true);
    connect(snap, &QAction::toggled, controller_, &ProjectionController::setSnapping);
    toolBar_->addAction(snap);
    // Object snaps (F3 anywhere in the workspace); the arrow opens the menu of snap kinds.
    QAction* osnap = make(tr("Object snap"), "actionProjOsnap", "proj-osnap",
                          tr("Snap picked points to corners, intersections, midpoints and centres of the parts (F3)"));
    osnap->setCheckable(true);
    osnap->setChecked(controller_->osnapEnabled());
    osnap->setShortcut(QKeySequence(Qt::Key_F3));
    osnap->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    addAction(osnap);
    connect(osnap, &QAction::toggled, controller_, &ProjectionController::setOsnapEnabled);
    auto* osnapButton = new QToolButton(toolBar_);
    osnapButton->setObjectName(QStringLiteral("projectionOsnapButton"));
    osnapButton->setDefaultAction(osnap);
    osnapButton->setPopupMode(QToolButton::MenuButtonPopup);
    osnapButton->setMenu(makeOsnapMenu(*controller_, osnap, osnapButton));
    toolBar_->addWidget(osnapButton);
    QAction* colours = make(tr("Material colours"), "actionProjMaterialColours", "proj-material",
                            tr("Fill parts with their material colour instead of the colour of their role"));
    colours->setCheckable(true);
    connect(colours, &QAction::toggled, this, [this](bool on) {
        controller_->setColouring(on ? ProjectionColouring::Material : ProjectionColouring::Role);
    });
    displayMenu->addAction(colours);
    QAction* fitAction = make(tr("Fit"), "actionProjFit", "zoom-extents", tr("Fit the model into the views (Home)"));
    connect(fitAction, &QAction::triggered, this, &ProjectionWorkspace::fit);
    toolBar_->addAction(fitAction);
    alignButton->setText(tr("Align"));
    // The buttons added as widgets follow the toolbar's style (names under the icons) themselves.
    for (QToolButton* b : toolBar_->findChildren<QToolButton*>()) {
        if (b == viewButton) continue;
        connect(toolBar_, &QToolBar::toolButtonStyleChanged, b, &QToolButton::setToolButtonStyle);
        connect(toolBar_, &QToolBar::iconSizeChanged, b, &QToolButton::setIconSize);
    }
    showShortcutsInToolTips(toolBar_);
    syncActions();
}

void ProjectionWorkspace::syncFeatureActions() {
    const bool selected = controller_->selectedFeature().has_value();
    const bool shown = selected && controller_->tool() == ProjectionTool::Select;
    for (QAction* a : featureActions_) a->setEnabled(selected);
    if (featureBarAction_->isVisible() != shown) featureBarAction_->setVisible(shown);
}

QToolButton* ProjectionWorkspace::addToolGroup(const char* name, const QString& title,
                                               const std::vector<ProjectionTool>& tools) {
    auto* button = new QToolButton(toolBar_);
    button->setObjectName(QString::fromLatin1(name));
    button->setPopupMode(QToolButton::MenuButtonPopup);
    auto* menu = new QMenu(title, button);
    std::size_t last = 0;
    const QString remembered = QSettings().value(QStringLiteral("projections/%1").arg(button->objectName())).toString();
    for (std::size_t i = 0; i < tools.size(); ++i) {
        QAction* a = toolActions_[static_cast<std::size_t>(tools[i])];
        menu->addAction(a);
        if (a->objectName() == remembered) last = i;
    }
    button->setMenu(menu);
    button->setDefaultAction(toolActions_[static_cast<std::size_t>(tools[last])]);
    toolBar_->addWidget(button);
    groups_.push_back({button, tools});
    return button;
}

void ProjectionWorkspace::setVisibility(const std::vector<std::string>& hidden, const std::vector<std::string>& isolated) {
    // While this tab is shown, what was just hidden also leaves the selection (it could not be seen).
    controller_->setVisibility(hidden, isolated, isVisible());
}

void ProjectionWorkspace::setVisibilityActions(const std::vector<QAction*>& actions) {
    for (QAction* a : actions)
        if (a) visibilityButton_->menu()->addAction(a);
    visibilityAction_->setVisible(!visibilityButton_->menu()->isEmpty());
}

void ProjectionWorkspace::syncActions() {
    const auto t = static_cast<std::size_t>(controller_->tool());
    if (t < toolActions_.size()) toolActions_[t]->setChecked(true);
    if (fillBarAction_) {
        fillBarAction_->setVisible(controller_->tool() == ProjectionTool::Fill);
        fillBar_->reload();
        machiningBarAction_->setVisible(ProjectionMachiningOptionsBar::hasOptions(controller_->tool()));
        machiningBar_->reload();
        // The name of the view stands on the drawing too: its place is needed by the options.
        if (viewButton_)
            viewButton_->setToolButtonStyle(fillBarAction_->isVisible() || machiningBarAction_->isVisible()
                                                ? Qt::ToolButtonIconOnly
                                                : Qt::ToolButtonTextBesideIcon);
        const QSignalBlocker block(showMachining_);
        showMachining_->setChecked(controller_->showMachining());
    }
    for (const ToolGroup& g : groups_) {
        if (std::find(g.tools.begin(), g.tools.end(), controller_->tool()) == g.tools.end()) continue;
        QAction* a = toolActions_[t];
        if (g.button->defaultAction() == a) continue;
        g.button->setDefaultAction(a);
        QSettings().setValue(QStringLiteral("projections/%1").arg(g.button->objectName()), a->objectName());
    }
    const ProjectionView v = currentView();
    for (QAction* a : viewActions_) a->setChecked(!threeViews_ && a->data().toInt() == static_cast<int>(v));
    if (threeAction_ && threeAction_->isChecked() != threeViews_) threeAction_->setChecked(threeViews_);
}

std::vector<ProjectionCanvas*> ProjectionWorkspace::visibleCanvases() const {
    if (threeViews_) return {top_, front_, side_};
    return {main_};
}

ProjectionCanvas* ProjectionWorkspace::activeCanvas() const {
    if (!threeViews_) return main_;
    for (ProjectionCanvas* c : {front_, top_, side_})
        if (c->hasFocus()) return c;
    return lastActive_ && lastActive_ != main_ ? lastActive_ : front_;
}

bool ProjectionWorkspace::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::FocusIn)
        for (ProjectionCanvas* c : {main_, front_, top_, side_})
            if (watched == c) lastActive_ = c;
    return QWidget::eventFilter(watched, event);
}

ProjectionView ProjectionWorkspace::currentView() const { return main_->view(); }

void ProjectionWorkspace::setView(ProjectionView view) {
    main_->setView(view);
    if (threeViews_) setThreeViews(false);
    syncActions();
    if (auto* b = toolBar_->findChild<QToolButton*>(QStringLiteral("projectionViewButton")))
        b->setText(projectionViewName(view));
    main_->setFocus();
}

void ProjectionWorkspace::setThreeViews(bool on) {
    threeViews_ = on;
    main_->setVisible(!on);
    for (QWidget* w : {static_cast<QWidget*>(front_), static_cast<QWidget*>(top_), static_cast<QWidget*>(side_),
                       static_cast<QWidget*>(legend_)})
        w->setVisible(on);
    syncActions();
    if (isVisible()) QTimer::singleShot(0, this, &ProjectionWorkspace::fit);
}

void ProjectionWorkspace::fit() { fitted_ = controller_->fit(visibleCanvases()) || fitted_; }

void ProjectionWorkspace::setMaterialProvider(std::function<std::string()> provider) {
    controller_->setMaterialProvider(std::move(provider));
}

void ProjectionWorkspace::setContextMenuProvider(
    std::function<void(QWidget*, const QPoint&, const std::string&)> provider) {
    controller_->setContextMenuProvider(std::move(provider));
}

void ProjectionWorkspace::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (fitPending_) {
        fitPending_ = false;
        QTimer::singleShot(0, this, &ProjectionWorkspace::fit);
    }
}

} // namespace fos::app::gui
