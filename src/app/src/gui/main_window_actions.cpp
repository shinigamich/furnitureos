// SPDX-License-Identifier: AGPL-3.0-only
// Menus, toolbar and actions of the main window.
#include "cnc_dialog.hpp"
#include "component_browser.hpp"
#include "context_menu.hpp"
#include "dialogs.hpp"
#include "drawings_workspace.hpp"
#include "edit_tools_controller.hpp"
#include "empty_state_overlay.hpp"
#include "icons.hpp"
#include "group_controller.hpp"
#include "inspector_panel.hpp"
#include "job_pack_dialog.hpp"
#include "joint_dialog.hpp"
#include "interior_hardware_dialogs.hpp"
#include "fos/viewport/viewport_widget.hpp"
#include "view_navigation.hpp"
#include "fos/app/view_visibility.hpp"
#include "main_window.hpp"
#include "part_convert.hpp"
#include "project_host.hpp"
#include "projection_workspace.hpp"
#include "merge_dialog.hpp"
#include "project_browser.hpp"
#include "packing_workspace.hpp"
#include "cutting_workspace.hpp"
#include "plan_workspace.hpp"
#include "production_workspace.hpp"
#include "quote_workspace.hpp"
#include "tool_controller.hpp"
#include "update_controller.hpp"
#include "view_tools.hpp"

#include <QAction>
#include <algorithm>
#include <QActionGroup>
#include <QApplication>
#include <QDockWidget>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QSettings>
#include <QStatusBar>
#include <QStyle>
#include <QTabWidget>
#include <QToolBar>
#include <QToolButton>

namespace fos::app::gui {

void MainWindow::buildActions() {
    // `icon`: name of an icon of the application's set (icons.hpp, resources/icons/<name>.svg).
    auto make = [this](const QString& text, const QKeySequence& key = {}, const char* icon = nullptr) {
        auto* a = new QAction(text, this);
        if (!key.isEmpty()) a->setShortcut(key);
        if (icon) setActionIcon(a, QString::fromLatin1(icon));
        allActions_.append(a);
        return a;
    };
    a_.newProject = make(tr("&New"), QKeySequence::New, "file-new");
    a_.open = make(tr("&Open…"), QKeySequence::Open, "file-open");
    a_.save = make(tr("&Save"), QKeySequence::Save, "file-save");
    a_.saveAs = make(tr("Save &As…"), QKeySequence::SaveAs);
    a_.print = make(tr("&Print drawing…"), QKeySequence::Print, "print");
    a_.quit = make(tr("&Quit"), QKeySequence::Quit);
    a_.exportCsv = make(tr("Cut list (CSV)…"), {}, "cut-list");
    a_.exportHtml = make(tr("Production sheet (HTML)…"), {}, "production-sheet");
    a_.exportLabels = make(tr("Part labels (SVG)…"), {}, "labels");
    a_.exportPdf = make(tr("Drawing (PDF)…"), {}, "export-pdf");
    a_.exportSvg = make(tr("Drawing (SVG)…"), {}, "export-svg");
    a_.exportDxf = make(tr("Drawing views (DXF)…"), {}, "export-dxf");
    a_.exportObj = make(tr("3D model (OBJ)…"), {}, "model-3d");
    a_.exportJobPack = make(tr("Export &job pack…"), {}, "job-pack");
    a_.exportCsv->setToolTip(tr("Export the cut list (CSV)"));
    a_.exportHtml->setToolTip(tr("Export the production sheet (HTML)"));
    a_.exportLabels->setToolTip(tr("Export part labels (SVG)"));
    a_.exportPdf->setToolTip(tr("Export the drawing (PDF)"));
    a_.exportSvg->setToolTip(tr("Export the drawing (SVG)"));
    a_.exportDxf->setToolTip(tr("Export the drawing views (DXF)"));
    a_.exportJobPack->setObjectName(QStringLiteral("actionExportJobPack"));
    a_.exportJobPack->setToolTip(tr("One printable HTML document for the workshop: part and cut lists, hardware, "
                                    "packing, assembly sheets and cutting plans"));
    a_.exportCnc = make(tr("C&NC programs…"), {}, "proj-machining");
    a_.exportCnc->setObjectName(QStringLiteral("actionExportCnc"));
    a_.exportCnc->setToolTip(tr("Experimental, UNVERIFIED: drilling and routing programs for a fictional machine, one file "
                                "per part and face"));
    a_.batch = make(tr("Production &batch…"), {}, "batch");
    a_.batch->setObjectName(QStringLiteral("actionProductionBatch"));
    a_.batch->setToolTip(tr("Combine several saved projects with quantities into one production run"));
    a_.compare = make(tr("Co&mpare with…"));
    a_.compare->setObjectName(QStringLiteral("actionCompareWith"));
    a_.compare->setToolTip(tr("Show what differs between the open project and another project file"));
    a_.importDxf = make(tr("&Import DXF outline…"));
    a_.importDxf->setObjectName(QStringLiteral("actionImportDxf"));
    a_.undo = make(tr("&Undo"), QKeySequence::Undo, "undo");
    a_.redo = make(tr("&Redo"), QKeySequence::Redo, "redo");
    a_.addWorktop = make(tr("Add &worktop…"));
    a_.addWorktop->setObjectName(QStringLiteral("actionAddWorktop"));
    a_.addWorktop->setToolTip(tr("Add a kitchen worktop over a straight run of cabinets"));
    a_.addPlinth = make(tr("Add p&linth…"));
    a_.addPlinth->setObjectName(QStringLiteral("actionAddPlinth"));
    a_.addPlinth->setToolTip(tr("Add a kitchen plinth under a straight run of cabinets on feet"));
    a_.editWorktop = make(tr("Edit wor&ktop…"));
    a_.editWorktop->setObjectName(QStringLiteral("actionEditWorktop"));
    a_.editWorktop->setToolTip(tr("Change the selected worktop: overhangs, sink and hob, joints"));
    a_.updateKitchen = make(tr("Update worktops and plinths…"));
    a_.updateKitchen->setObjectName(QStringLiteral("actionUpdateKitchen"));
    a_.updateKitchen->setToolTip(tr("Rebuild worktops and plinths after the cabinets were changed"));
    a_.editRoom = make(tr("&Room…"));
    a_.editRoom->setObjectName(QStringLiteral("actionRoom"));
    a_.editRoom->setToolTip(tr("Room of the project: size, walls, windows and doors, finishes"));
    a_.hideFacingWalls = make(tr("Hide walls facing the &camera"));
    a_.hideFacingWalls->setObjectName(QStringLiteral("actionHideFacingWalls"));
    a_.hideFacingWalls->setToolTip(tr("In the 3D view, do not draw room walls between the camera and the furniture"));
    a_.hideFacingWalls->setCheckable(true);
    a_.hideFacingWalls->setChecked(true);
    a_.deleteItem = make(tr("&Delete item"), QKeySequence::Delete);
    a_.duplicateItem = make(tr("D&uplicate item"), QKeySequence(Qt::CTRL | Qt::Key_D));
    a_.deleteItem->setObjectName(QStringLiteral("actionDeleteItem"));
    a_.duplicateItem->setObjectName(QStringLiteral("actionDuplicateItem"));
    a_.saveAsComponent = make(tr("Save as &component…"));
    a_.saveAsComponent->setObjectName(QStringLiteral("actionSaveAsComponent"));
    a_.preferences = make(tr("&Preferences…"), QKeySequence::Preferences);
    a_.fitAll = make(tr("Zoom &extents"), QKeySequence(Qt::Key_Home), "zoom-extents");
    a_.perspective = make(tr("&Perspective"), QKeySequence(Qt::SHIFT | Qt::Key_P));
    a_.orthographic = make(tr("&Orthographic"), QKeySequence(Qt::Key_O));
    a_.shaded = make(tr("&Shaded"), QKeySequence(Qt::Key_1));
    a_.shadedEdges = make(tr("Shaded with &edges"), QKeySequence(Qt::Key_2));
    a_.wireframe = make(tr("&Wireframe"), QKeySequence(Qt::Key_3));
    a_.realistic = make(tr("&Realistic materials"), QKeySequence(Qt::Key_4));
    a_.realistic->setObjectName(QStringLiteral("actionRealistic"));
    a_.realistic->setToolTip(tr("Show material colours, wood grain, textures and edge bands"));
    a_.measure = make(tr("&Measure"), QKeySequence(Qt::Key_T), "measure");
    a_.measure->setObjectName(QStringLiteral("actionMeasure"));
    a_.measure->setToolTip(tr("Measure the distance between two snapped points (display only)"));
    a_.section = make(tr("Sect&ion plane"), QKeySequence(Qt::Key_S), "section");
    a_.section->setObjectName(QStringLiteral("actionSection"));
    a_.section->setToolTip(tr("Cut the 3D view with an axis-aligned plane (display only)"));
    a_.pricingSettings = make(tr("&Pricing settings…"), {}, "pricing");
    a_.pricingSettings->setObjectName(QStringLiteral("actionPricingSettings"));
    a_.pricingSettings->setToolTip(tr("Waste, markup and tax percentages and labour rates of the quote"));
    a_.showQuote = make(tr("&Quote"));
    a_.showQuote->setObjectName(QStringLiteral("actionShowQuote"));
    a_.showQuote->setToolTip(tr("Customer price estimate from the library prices and the pricing settings"));
    a_.showPacking = make(tr("Pac&king list and assembly"));
    a_.showPacking->setObjectName(QStringLiteral("actionShowPacking"));
    a_.showPacking->setToolTip(tr("Packages, hardware bags and generic assembly steps per item"));
    a_.libraries = make(tr("&Libraries…"), {}, "libraries");
    a_.libraries->setObjectName(QStringLiteral("actionLibraries"));
    a_.libraries->setToolTip(tr("Edit the materials, edge bands and hardware of the project"));
    a_.about = make(tr("&About FurnitureOS"));
    a_.checkUpdates = make(tr("Check for &updates…"));
    a_.shortcuts = make(tr("&Keyboard shortcuts"), QKeySequence::HelpContents);

    for (QAction* a : {a_.perspective, a_.orthographic, a_.shaded, a_.shadedEdges, a_.wireframe, a_.realistic, a_.measure,
                       a_.section})
        a->setCheckable(true);
    auto* projection = new QActionGroup(this);
    projection->addAction(a_.perspective);
    projection->addAction(a_.orthographic);
    auto* display = new QActionGroup(this);
    display->addAction(a_.shaded);
    display->addAction(a_.shadedEdges);
    display->addAction(a_.wireframe);
    display->addAction(a_.realistic);
    (viewport_->projection() == viewport::Projection::Perspective ? a_.perspective : a_.orthographic)->setChecked(true);
    switch (viewport_->displayMode()) {
    case viewport::DisplayMode::Shaded: a_.shaded->setChecked(true); break;
    case viewport::DisplayMode::ShadedWithEdges: a_.shadedEdges->setChecked(true); break;
    case viewport::DisplayMode::Wireframe: a_.wireframe->setChecked(true); break;
    case viewport::DisplayMode::Realistic: a_.realistic->setChecked(true); break;
    case viewport::DisplayMode::HiddenLine: break; // view_navigation.cpp checks its action
    }

    connect(a_.newProject, &QAction::triggered, this, &MainWindow::newProject);
    connect(a_.open, &QAction::triggered, this, &MainWindow::openDialog);
    connect(a_.save, &QAction::triggered, this, [this] { save(); });
    connect(a_.saveAs, &QAction::triggered, this, [this] { saveAs(); });
    connect(a_.print, &QAction::triggered, drawings_, &DrawingsWorkspace::print);
    // The whole application: window() is the shell when this is a project tab.
    connect(a_.quit, &QAction::triggered, this, [this] { window()->close(); });
    connect(a_.exportCsv, &QAction::triggered, this, &MainWindow::exportCutListCsv);
    connect(a_.exportHtml, &QAction::triggered, this, &MainWindow::exportProductionHtml);
    connect(a_.exportLabels, &QAction::triggered, this, &MainWindow::exportLabelsSvg);
    connect(a_.exportPdf, &QAction::triggered, drawings_, &DrawingsWorkspace::exportPdf);
    connect(a_.exportSvg, &QAction::triggered, drawings_, &DrawingsWorkspace::exportSvg);
    connect(a_.exportDxf, &QAction::triggered, drawings_, &DrawingsWorkspace::exportDxf);
    connect(a_.exportObj, &QAction::triggered, this, &MainWindow::exportModelObj);
    connect(a_.exportJobPack, &QAction::triggered, this, [this] { exportJobPack(this, session_); });
    connect(a_.exportCnc, &QAction::triggered, this, [this] { showCncDialog(this, session_); });
    connect(a_.importDxf, &QAction::triggered, this, &MainWindow::importDxfOutline);
    connect(a_.compare, &QAction::triggered, this, &MainWindow::compareWithDialog);
    connect(a_.batch, &QAction::triggered, this, &MainWindow::showBatchWindow);
    connect(a_.undo, &QAction::triggered, this, [this] { (void)session_.undo(); });
    connect(a_.redo, &QAction::triggered, this, [this] { (void)session_.redo(); });
    connect(a_.addWorktop, &QAction::triggered, this, &MainWindow::addWorktopDialog);
    connect(a_.addPlinth, &QAction::triggered, this, &MainWindow::addPlinthDialog);
    connect(a_.editWorktop, &QAction::triggered, this, &MainWindow::editWorktopDialog);
    connect(a_.updateKitchen, &QAction::triggered, this, &MainWindow::updateKitchenDialog);
    connect(a_.editRoom, &QAction::triggered, this, [this] { plan_->editRoomDialog(); });
    connect(a_.hideFacingWalls, &QAction::toggled, this, [this] { updateViewportRoom(); });
    connect(a_.deleteItem, &QAction::triggered, this, &MainWindow::deleteSelectedItem);
    connect(a_.duplicateItem, &QAction::triggered, this, &MainWindow::duplicateSelectedItem);
    connect(a_.saveAsComponent, &QAction::triggered, this, &MainWindow::saveSelectedAsComponent);
    connect(components_, &ComponentBrowser::saveAsComponentRequested, this, &MainWindow::saveSelectedAsComponent);
    connect(a_.preferences, &QAction::triggered, this, &MainWindow::showPreferences);
    connect(a_.fitAll, &QAction::triggered, viewport_, &viewport::ViewportWidget::zoomExtents);
    connect(a_.perspective, &QAction::triggered, this, [this] { viewport_->setProjection(viewport::Projection::Perspective); });
    connect(a_.orthographic, &QAction::triggered, this, [this] { viewport_->setProjection(viewport::Projection::Orthographic); });
    connect(a_.shaded, &QAction::triggered, this, [this] { viewport_->setDisplayMode(viewport::DisplayMode::Shaded); });
    connect(a_.shadedEdges, &QAction::triggered, this,
            [this] { viewport_->setDisplayMode(viewport::DisplayMode::ShadedWithEdges); });
    connect(a_.wireframe, &QAction::triggered, this, [this] { viewport_->setDisplayMode(viewport::DisplayMode::Wireframe); });
    connect(a_.realistic, &QAction::triggered, this, [this] { viewport_->setDisplayMode(viewport::DisplayMode::Realistic); });
    connect(a_.pricingSettings, &QAction::triggered, quote_, &QuoteWorkspace::editPricingSettings);
    connect(a_.showQuote, &QAction::triggered, this, [this] { tabs_->setCurrentWidget(quote_); });
    connect(a_.showPacking, &QAction::triggered, this, [this] { tabs_->setCurrentWidget(packing_); });
    connect(a_.libraries, &QAction::triggered, this, &MainWindow::showLibraryWindow);
    connect(a_.about, &QAction::triggered, this, &MainWindow::showAbout);
    updates_ = new UpdateController(this);
    connect(a_.checkUpdates, &QAction::triggered, updates_, &UpdateController::checkNow);
    connect(a_.shortcuts, &QAction::triggered, this, [this] { ShortcutsDialog(allActions_, this).exec(); });
    editTools_ = new EditToolsController(session_, this, allActions_);
    inspector_->setMultiSelectionActions(editTools_->multiSelectionActions() << a_.duplicateItem << a_.deleteItem);
}

void MainWindow::buildMenus() {
    QMenu* file = menuBar()->addMenu(tr("&File"));
    file->addAction(a_.newProject);
    QMenu* fromTemplate = file->addMenu(tr("New from &template"));
    for (TemplateKind kind : allTemplates())
        fromTemplate->addAction(templateTitle(kind) + QStringLiteral("…"), this, [this, kind] { newFromTemplateDialog(kind); });
    file->addAction(a_.open);
    recentMenu_ = file->addMenu(tr("Open &recent"));
    // Files deleted or moved while the application runs disappear from the list when it opens.
    // The list is shared by every project tab: read again before it is shown.
    connect(recentMenu_, &QMenu::aboutToShow, this, [this] {
        QSettings settings;
        recent_.load(settings);
        rebuildRecentMenu();
    });
    file->addSeparator();
    file->addAction(a_.save);
    file->addAction(a_.saveAs);
    if (host_) {
        const QList<QAction*> tabs = host_->tabActions();
        if (!tabs.isEmpty()) file->addAction(tabs.front()); // Close tab
    }
    file->addSeparator();
    file->addAction(a_.compare);
    file->addAction(a_.importDxf);
    file->addAction(tr("Import &items from project…"), this, [this] { importItemsFromProject(session_, this); })
        ->setObjectName(QStringLiteral("importItemsFromProject"));
    QMenu* exportMenu = file->addMenu(tr("&Export"));
    for (QAction* a : {a_.exportCsv, a_.exportHtml, a_.exportLabels}) exportMenu->addAction(a);
    exportMenu->addSeparator();
    for (QAction* a : {a_.exportPdf, a_.exportSvg, a_.exportDxf}) exportMenu->addAction(a);
    exportMenu->addSeparator();
    exportMenu->addAction(a_.exportObj);
    file->addAction(a_.exportJobPack);
    file->addAction(a_.exportCnc);
    file->addAction(a_.batch);
    file->addAction(a_.print);
    file->addSeparator();
    file->addAction(a_.quit);

    QMenu* edit = menuBar()->addMenu(tr("&Edit"));
    edit->addAction(a_.undo);
    edit->addAction(a_.redo);
    edit->addSeparator();
    QMenu* add = edit->addMenu(tr("&Add cabinet"));
    for (TemplateKind kind : allTemplates())
        add->addAction(templateTitle(kind) + QStringLiteral("…"), this, [this, kind] { addFromTemplateDialog(kind); });
    edit->addAction(a_.addWorktop);
    edit->addAction(a_.addPlinth);
    edit->addAction(a_.editWorktop);
    edit->addAction(a_.updateKitchen);
    edit->addAction(a_.duplicateItem);
    edit->addAction(a_.deleteItem);
    edit->addAction(a_.saveAsComponent);
    editTools_->populateMenu(edit);
    groups_ = new GroupController(session_, this, allActions_);
    groups_->populateMenu(edit);
    groups_->setComponentContext(
        [this] {
            return GroupController::ComponentContext{components_->model().library().categories(),
                                                     effectiveComponentFolders(preferences_)};
        },
        [this](const std::filesystem::path& folder) {
            auto folders = components_->model().folders();
            if (std::find(folders.begin(), folders.end(), folder) == folders.end()) folders.push_back(folder);
            components_->setFolders(folders);
        });
    addConnectPanelsAction(edit, session_, this, nullptr); // joint_dialog.hpp (also in the context menus)
    addReplaceConnectorsAction(edit, session_, this);      // interior_hardware_dialogs.hpp
    addConvertToPanelsAction(edit, session_, this, allActions_); // part_convert.hpp (also in the context menus)
    contextMenus_ = new ContextMenuController(*this, session_, *viewport_, *browser_, *inspector_,
                                              [this](TemplateKind kind) { addFromTemplateDialog(kind); }, allActions_);
    edit->addSeparator();
    edit->addAction(a_.preferences);

    QMenu* view = menuBar()->addMenu(tr("&View"));
    QMenu* presets = view->addMenu(tr("View &presets"));
    const std::pair<QString, viewport::ViewPreset> list[] = {
        {tr("Front"), viewport::ViewPreset::Front},   {tr("Back"), viewport::ViewPreset::Back},
        {tr("Left"), viewport::ViewPreset::Left},     {tr("Right"), viewport::ViewPreset::Right},
        {tr("Top"), viewport::ViewPreset::Top},       {tr("Bottom"), viewport::ViewPreset::Bottom},
        {tr("Isometric"), viewport::ViewPreset::Isometric}};
    for (const auto& [text, preset] : list) {
        QAction* a = presets->addAction(text, this, [this, p = preset] {
            tabs_->setCurrentWidget(viewport_);
            viewport_->animateViewPreset(p);
        });
        allActions_.append(a);
    }
    view->addSeparator();
    view->addAction(a_.perspective);
    view->addAction(a_.orthographic);
    view->addSeparator();
    view->addAction(a_.shaded);
    view->addAction(a_.shadedEdges);
    view->addAction(a_.wireframe);
    view->addAction(a_.realistic);
    view->addSeparator();
    view->addAction(a_.fitAll);
    view->addAction(a_.hideFacingWalls);
    view->addSeparator();
    view->addAction(a_.measure);
    view->addAction(a_.section);
    installViewNavigation(*this, *viewport_, session_, *view, a_.shaded->actionGroup(), allActions_,
                          [this](const ViewVisibility& vis) { projections_->setVisibility(vis.hidden(), vis.isolated()); });
    view->addSeparator();
    QAction* labels = view->addAction(tr("Toolbar &labels"));
    labels->setObjectName(QStringLiteral("actionToolbarLabels"));
    labels->setToolTip(tr("Show the names of the tools under their icons"));
    labels->setCheckable(true);
    labels->setChecked(QSettings().value(QStringLiteral("view/toolbarLabels"), false).toBool());
    for (QDockWidget* dock : findChildren<QDockWidget*>()) view->addAction(dock->toggleViewAction());
    if (host_ && host_->tabActions().size() > 1) {
        view->addSeparator();
        for (QAction* a : host_->tabActions().mid(1)) view->addAction(a); // next / previous project tab
    }

    QMenu* projectMenu = menuBar()->addMenu(tr("&Project"));
    projectMenu->addAction(a_.editRoom);
    projectMenu->addAction(a_.libraries);
    projectMenu->addSeparator();
    projectMenu->addAction(a_.pricingSettings);
    projectMenu->addAction(a_.showQuote);
    projectMenu->addAction(a_.showPacking);

    QMenu* help = menuBar()->addMenu(tr("He&lp")); // not Alt+H: that is Show all
    help->addAction(tr("&Welcome…"), this, &MainWindow::showWelcome);
    help->addAction(a_.shortcuts);
    help->addAction(a_.checkUpdates);
    help->addAction(a_.about);

    // Quick access (every workspace): file and undo. Icons only: the undo/redo texts carry the
    // command label and are shown in the tooltip. The workspace's own toolbar follows it
    // (buildViewTools).
    QToolBar* bar = addToolBar(tr("Quick access"));
    bar->setObjectName(QStringLiteral("mainToolbar"));
    bar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    bar->addAction(a_.newProject);
    bar->addAction(a_.open);
    bar->addAction(a_.save);
    bar->addSeparator();
    bar->addAction(a_.undo);
    bar->addAction(a_.redo);
    showShortcutsInToolTips(bar);

    rebuildRecentMenu();
}

void MainWindow::buildViewTools() {
    // 3D modelling tools (Select / Move / Rotate / Draw panel / Panel between / Push/pull).
    tools3d_ = new Tools3dController(session_, viewport_, statusBar(), a_.measure, this, allActions_);
    addToolBar(Qt::TopToolBarArea, tools3d_->toolBar());
    QMenu* toolsMenu = new QMenu(tr("&3D tools"), this);
    tools3d_->populateMenu(toolsMenu);
    const auto menus = menuBar()->actions();
    menuBar()->insertMenu(menus.isEmpty() ? nullptr : menus.last(), toolsMenu);
    sectionBar_ = new SectionToolBar(viewport_, this);
    addToolBar(Qt::TopToolBarArea, sectionBar_);
    sectionBar_->setSectionEnabled(false);
    measureLabel_ = new QLabel(this);
    measureLabel_->setObjectName(QStringLiteral("measureStatus"));
    measureLabel_->setVisible(false);
    statusBar()->addWidget(measureLabel_, 2);
    viewport_->setLengthSuffix(tr(" mm"));

    connect(a_.measure, &QAction::toggled, this, [this](bool on) {
        if (on) {
            tabs_->setCurrentWidget(viewport_);
            viewport_->setFocus();
        }
        viewport_->setMeasureMode(on);
    });
    connect(viewport_, &viewport::ViewportWidget::measureModeChanged, this, [this](bool on) {
        a_.measure->setChecked(on);
        measureLabel_->setVisible(on);
    });
    connect(viewport_, &viewport::ViewportWidget::measurementChanged, this,
            [this] { measureLabel_->setText(measureStatusText(*viewport_)); });
    connect(a_.section, &QAction::toggled, this, [this](bool on) {
        if (on) tabs_->setCurrentWidget(viewport_);
        sectionBar_->setSectionEnabled(on);
    });
    connect(sectionBar_, &SectionToolBar::offRequested, this, [this] { a_.section->setChecked(false); });
    buildWorkspaceToolBars();
    buildEmptyState();
}

void MainWindow::buildWorkspaceToolBars() {
    // One context toolbar per workspace, shown only while that workspace is the current tab
    // (next to the quick-access bar). The 3D one starts with the tools and the settings of new
    // panels (Tools3dController) and gets the measuring and view actions here.
    QToolBar* model = tools3d_->toolBar();
    model->addSeparator();
    model->addAction(a_.measure);
    model->addAction(a_.section);
    model->addSeparator();
    model->addAction(a_.fitAll);
    auto named = [this](const char* name) { return findChild<QAction*>(QString::fromLatin1(name)); };
    if (QAction* a = named("actionZoomSelection")) model->addAction(a);
    auto* display = new QToolButton(model);
    display->setObjectName(QStringLiteral("displayModeButton"));
    display->setIcon(fosIcon(QStringLiteral("display-mode")));
    display->setText(tr("Display"));
    display->setToolTip(tr("Projection and display mode (O, Shift+P, 1–5)"));
    display->setPopupMode(QToolButton::InstantPopup);
    auto* displayMenu = new QMenu(display);
    displayMenu->addAction(a_.perspective);
    displayMenu->addAction(a_.orthographic);
    displayMenu->addSeparator();
    for (QAction* a : {a_.shaded, a_.shadedEdges, a_.wireframe, a_.realistic}) displayMenu->addAction(a);
    if (QAction* a = named("actionHiddenLine")) displayMenu->addAction(a);
    display->setMenu(displayMenu);
    model->addWidget(display);
    for (const char* name : {"actionXray", "actionHideSelected", "actionIsolateSelected", "actionShowAll"})
        if (QAction* a = named(name)) model->addAction(a);

    auto contextBar = [this](const QString& title, const char* name, std::initializer_list<QAction*> actions) {
        auto* bar = addToolBar(title);
        bar->setObjectName(QString::fromLatin1(name));
        for (QAction* a : actions) {
            if (a) bar->addAction(a);
            else bar->addSeparator();
        }
        showShortcutsInToolTips(bar);
        return bar;
    };
    const std::pair<QWidget*, QToolBar*> bars[] = {
        {viewport_, model},
        {drawings_, contextBar(tr("Drawings"), "drawingsToolbar", {a_.print, nullptr, a_.exportPdf, a_.exportSvg, a_.exportDxf})},
        {production_, contextBar(tr("Production"), "productionToolbar",
                                 {a_.exportCsv, a_.exportHtml, a_.exportLabels, nullptr, a_.exportJobPack, a_.exportCnc, a_.batch})},
        {cutting_, contextBar(tr("Cutting"), "cuttingToolbar", {a_.exportCsv, a_.exportLabels, nullptr, a_.exportJobPack})},
        {quote_, contextBar(tr("Quote"), "quoteToolbar", {a_.pricingSettings, a_.libraries})},
        {packing_, contextBar(tr("Packing"), "packingToolbar", {a_.exportJobPack})},
        {projections_, projections_->toolBar()},
    };
    std::vector<std::pair<QWidget*, QToolBar*>> list(std::begin(bars), std::end(bars));
    projections_->setVisibilityActions({named("actionHideSelected"), named("actionIsolateSelected"), named("actionShowAll")});
    addToolBar(projections_->toolBar());

    // Workspace tab icons (the same set).
    const std::pair<int, const char*> tabIcons[] = {{0, "model-3d"}, {1, "drawings"},  {2, "production-sheet"},
                                                    {3, "cutting"},  {4, "pricing"},   {5, "job-pack"},
                                                    {6, "plan"},     {7, "drawing-studio"}, {8, "projections"}};
    for (const auto& [index, icon] : tabIcons)
        if (index < tabs_->count()) tabs_->setTabIcon(index, fosIcon(QString::fromLatin1(icon)));

    auto showFor = [this, list] {
        QWidget* current = tabs_->currentWidget();
        for (const auto& [w, bar] : list) bar->setVisible(w == current);
        sectionBar_->setVisible(current == viewport_ && sectionBar_->sectionEnabled());
    };
    connect(tabs_, &QTabWidget::currentChanged, this, showFor);
    showFor();

    auto applyLabels = [list](bool on) {
        for (const auto& [w, bar] : list)
            bar->setToolButtonStyle(on ? Qt::ToolButtonTextUnderIcon : Qt::ToolButtonIconOnly);
    };
    if (QAction* labels = named("actionToolbarLabels")) {
        applyLabels(labels->isChecked());
        connect(labels, &QAction::toggled, this, [applyLabels](bool on) {
            applyLabels(on);
            QSettings().setValue(QStringLiteral("view/toolbarLabels"), on);
        });
    }
}

void MainWindow::buildEmptyState() {
    // Guidance card in the 3D view while the project has no items (empty_state_overlay.hpp).
    auto* card = new EmptyStateOverlay(viewport_);
    auto refresh = [this, card] {
        card->refresh(session_.project().items.empty(), viewport_->activeTool() || viewport_->measureMode());
    };
    connect(&session_, &Session::projectChanged, card, refresh);
    connect(&session_, &Session::documentReplaced, card, refresh);
    connect(viewport_, &viewport::ViewportWidget::activeToolChanged, card, refresh);
    connect(viewport_, &viewport::ViewportWidget::measureModeChanged, card, refresh);
    connect(card, &EmptyStateOverlay::drawPanelRequested, this, [this] {
        tabs_->setCurrentWidget(viewport_);
        if (QAction* a = findChild<QAction*>(QStringLiteral("actionToolDrawPanel"))) a->trigger();
    });
    connect(card, &EmptyStateOverlay::templateRequested, this, [this](TemplateKind kind) { addFromTemplateDialog(kind); });
    connect(card, &EmptyStateOverlay::sampleRequested, this, [this](const QString& key) { openSample(key); });
}

void MainWindow::rebuildRecentMenu() {
    recentMenu_->clear();
    // Missing files are not offered (and are dropped from the stored list).
    if (recent_.pruneMissing() > 0) {
        QSettings settings;
        recent_.save(settings);
    }
    for (const QString& path : recent_.entries())
        recentMenu_->addAction(QFileInfo(path).fileName() + QStringLiteral("  —  ") + path, this, [this, path] {
            if (host_) host_->openProjectFile(path); // its own tab
            else if (maybeSave()) openFile(path);
        });
    recentMenu_->setEnabled(!recent_.entries().isEmpty());
    if (!recent_.entries().isEmpty()) {
        recentMenu_->addSeparator();
        recentMenu_->addAction(tr("Clear list"), this, [this] {
            recent_.clear();
            QSettings settings;
            recent_.save(settings);
            rebuildRecentMenu();
        });
    }
}

void MainWindow::startupUpdateCheck() { updates_->startupCheck(); }

} // namespace fos::app::gui
