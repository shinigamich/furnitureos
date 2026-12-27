// SPDX-License-Identifier: AGPL-3.0-only
#include "main_window.hpp"

#include "fos/app/engine_text.hpp"
#include "fos/app/part_editing.hpp"
#include "theme_manager.hpp"

#include "batch_window.hpp"
#include "component_browser.hpp"
#include "cutting_workspace.hpp"
#include "diagnostics_panel.hpp"
#include "drawing_studio.hpp"
#include "drawings_workspace.hpp"
#include "enum_text.hpp"
#include "fos/app/autosave.hpp"
#include "fos/app/command_text.hpp"
#include "fos/app/resize.hpp"
#include "fos/app/project_name.hpp"
#include "fos/app/window_title.hpp"
#include "fos/core/units.hpp"
#include "fos/viewport/viewport_widget.hpp"
#include "view_navigation.hpp"
#include "view_tools.hpp"
#include "context_menu.hpp"
#include "inspector_panel.hpp"
#include "tool_controller.hpp"
#include "production_workspace.hpp"
#include "project_browser.hpp"
#include "packing_workspace.hpp"
#include "fos/project/room_geometry.hpp"
#include "plan_workspace.hpp"
#include "projection_workspace.hpp"
#include "quote_workspace.hpp"
#include "render_workspace.hpp"

#include <QAction>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QCloseEvent>
#include <QDir>
#include <QDockWidget>
#include <QLabel>
#include <QCoreApplication>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSettings>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabWidget>
#include <QTimer>
#include <QToolBar>

namespace fos::app::gui {

MainWindow::MainWindow(QWidget* parent, ProjectHost* host)
    : QMainWindow(parent), host_(host), preferences_(Preferences::load()) {
    setObjectName(QStringLiteral("mainWindow"));
    if (host_) {
        // A project tab: a child widget; the shell's header shows the menus (menuActions()).
        setWindowFlags(Qt::Widget);
        menuBar()->setNativeMenuBar(false);
        menuBar()->hide();
    }
    {
        QSettings settings;
        recent_.load(settings);
    }
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    session_.setRecoveryDirectory(QDir(dataDir).filePath(QStringLiteral("recovery")).toStdU16String());

    tabs_ = new QTabWidget(this);
    tabs_->setObjectName(QStringLiteral("workspaces"));
    tabs_->setDocumentMode(true);
    viewport_ = new viewport::ViewportWidget(tabs_);
    viewport_->setObjectName(QStringLiteral("viewport"));
    applyStoredViewSettings(*viewport_);
    viewport_->setGlUnavailableTexts(
        tr("The 3D view is not available"),
        tr("Choose Edit > Preferences > 3D view > Rendering: Software (compatible) and restart FurnitureOS. "
           "On Linux you can also start it with LIBGL_ALWAYS_SOFTWARE=1 (Mesa software rendering). "
           "Help > About shows the graphics details for a bug report. Everything except the 3D view keeps working."));
    drawings_ = new DrawingsWorkspace(session_, tabs_);
    production_ = new ProductionWorkspace(session_, tabs_);
    cutting_ = new CuttingWorkspace(session_, tabs_);
    quote_ = new QuoteWorkspace(session_, tabs_);
    packing_ = new PackingWorkspace(session_, tabs_);
    plan_ = new PlanWorkspace(session_, tabs_);
    tabs_->addTab(viewport_, tr("3D"));
    tabs_->addTab(drawings_, tr("Drawings"));
    tabs_->addTab(production_, tr("Production"));
    tabs_->addTab(cutting_, tr("Cutting"));
    tabs_->addTab(quote_, tr("Quote"));
    tabs_->addTab(packing_, tr("Packing"));
    tabs_->addTab(plan_, tr("Plan"));
    tabs_->addTab(new DrawingStudio(session_, tabs_), tr("Drawing Studio"));
    projections_ = new ProjectionWorkspace(session_, tabs_);
    tabs_->addTab(projections_, tr("Projections"));
    render_ = new RenderWorkspace(
        session_,
        [this] {
            const viewport::Camera& c = viewport_->camera();
            render::RenderCamera rc;
            rc.eye = c.eye();
            rc.target = c.target();
            rc.up = c.basis().up;
            rc.fovYDeg = viewport::Camera::kFovYDeg;
            return rc;
        },
        tabs_);
    render_->setObjectName(QStringLiteral("renderWorkspace"));
    tabs_->addTab(render_, tr("Render"));
    setCentralWidget(tabs_);

    buildDocks();
    buildActions();
    buildMenus();
    buildStatusBar();
    buildViewTools();
    if (host_) {
        // Project tab under the shell's header: one fixed, compact toolbar row.
        for (QToolBar* bar : findChildren<QToolBar*>(Qt::FindDirectChildrenOnly)) {
            bar->setMovable(false);
            bar->setFloatable(false);
            bar->setIconSize(QSize(20, 20));
        }
    }

    connect(&session_, &Session::documentReplaced, this, [this] { fitOnNextModel_ = true; });
    connect(&session_, &Session::projectChanged, this, [this] {
        if (const project::Resolved* r = session_.resolved()) {
            viewport_->setTextureDirectory(QString::fromStdString(session_.filePath().parent_path().string()));
            viewport_->setModel(r->model, fitOnNextModel_);
            fitOnNextModel_ = false;
        } else {
            viewport_->setModel(domain::Model{}, false);
        }
        updateViewportRoom();
        sectionBar_->updateRange();
        syncViewportSelection();
        updateResizeHandles();
        updateUndoRedo();
        updateStatus();
    });
    connect(&session_, &Session::selectionChanged, this, [this] {
        syncViewportSelection();
        updateResizeHandles();
        updateStatus();
        updateUndoRedo();
    });
    connect(&session_, &Session::savedStateChanged, this, &MainWindow::updateTitle);
    connect(&session_, &Session::documentReplaced, this, &MainWindow::updateTitle);
    connect(viewport_, &viewport::ViewportWidget::partClicked, this, [this](const QString& id, bool additive) {
        if (id.isEmpty()) {
            if (!additive) session_.setSelection({});
            return;
        }
        // Select: Items | Parts | Edges decides what the click picks (part_editing.hpp).
        const SelectMode mode = tools3d_ ? tools3d_->selectMode() : SelectMode::Parts;
        session_.setSelection(clickSelection(session_, mode, id.toStdString(), additive));
    });
    // Double click on a part, right-click menus, F2 / Ctrl+A / Esc: ContextMenuController (buildMenus).
    // Direct modelling: the viewport only requests; the size change is one undoable command and a
    // refused value leaves the model as it is (the core message goes to the status bar).
    connect(viewport_, &viewport::ViewportWidget::resizeRequested, this,
            [this](const QString& itemId, viewport::HandleAxis axis, bool negative, double value) {
                const auto a = axis == viewport::HandleAxis::X   ? ResizeAxis::X
                               : axis == viewport::HandleAxis::Y ? ResizeAxis::Y
                                                                 : ResizeAxis::Z;
                const auto r = applyResize(session_, itemId.toStdString(), a, negative, value);
                if (!r)
                    statusBar()->showMessage(tr("Resize refused: %1").arg(engineText(r.error().message)),
                                             10000);
            });
    connect(diagnostics_, &DiagnosticsPanel::summaryChanged, this, &MainWindow::updateStatus);
    // Projections workspace: refused edits in the status bar; new panels in the 3D tools' material;
    // the application's right-click menu (the view selected the part under the cursor first).
    connect(projections_, &ProjectionWorkspace::statusMessage, this, [this](const QString& text, bool error) {
        if (text.isEmpty()) statusBar()->clearMessage();
        else statusBar()->showMessage(text, error ? 10000 : 5000);
    });
    projections_->setMaterialProvider([this] { return tools3d_ ? tools3d_->settings().materialId : std::string{}; });
    projections_->setContextMenuProvider([this](QWidget* menuParent, const QPoint& global, const std::string& partId) {
        if (!contextMenus_) return;
        session_.setSelection(contextSelection(session_, partId));
        QMenu* menu = contextMenus_->buildMenu(menuParent);
        emit contextMenus_->menuAboutToShow(menu);
        menu->exec(global);
        menu->deleteLater();
    });

    autosaveTimer_ = new QTimer(this);
    connect(autosaveTimer_, &QTimer::timeout, this, &MainWindow::autosaveTick);
    applyPreferences();

    emit session_.projectChanged(); // initial fill of every view
    updateTitle();
    resize(1440, 900);
}

MainWindow::~MainWindow() {
    // The child widgets are deleted after this body, the 3D view before the tool controller. While
    // its QWidget base is destroyed the view still sends events (leave, hide) through its event
    // filters, after its own state is gone; the controller's filter queries that state (active
    // tool), so detach it first.
    if (tools3d_ && viewport_) viewport_->removeEventFilter(tools3d_);
}

void MainWindow::buildDocks() {
    auto dock = [this](const QString& title, const QString& name, QWidget* content, Qt::DockWidgetArea area) {
        auto* d = new QDockWidget(title, this);
        d->setObjectName(name);
        d->setWidget(content);
        addDockWidget(area, d);
        return d;
    };
    browser_ = new ProjectBrowser(session_, this);
    browser_->setMinimumWidth(220);
    inspector_ = new InspectorPanel(session_, this);
    inspector_->setMinimumWidth(330);
    diagnostics_ = new DiagnosticsPanel(session_, this);
    dock(tr("Project browser"), QStringLiteral("browserDock"), browser_, Qt::LeftDockWidgetArea);
    auto* insp = dock(tr("Properties"), QStringLiteral("inspectorDock"), inspector_, Qt::RightDockWidgetArea);
    auto* diagBox = new QWidget(this);
    auto* engineering = new QCheckBox(tr("Engineering checks"), diagBox);
    engineering->setObjectName(QStringLiteral("engineeringChecks"));
    engineering->setToolTip(tr("Also run the engineering rule checks: shelf sag, hinge count, drawer depth and "
                               "tipping risk. They are heuristics with generic assumptions, not structural "
                               "calculations; findings are warnings or notes, never errors."));
    auto* engineeringInfo = new QLabel(diagBox);
    engineeringInfo->setObjectName(QStringLiteral("engineeringSummary"));
    auto* diagBar = new QHBoxLayout;
    diagBar->setContentsMargins(4, 2, 4, 0);
    diagBar->addWidget(engineering);
    diagBar->addWidget(engineeringInfo, 1);
    auto* diagLayout = new QVBoxLayout(diagBox);
    diagLayout->setContentsMargins(0, 0, 0, 0);
    diagLayout->setSpacing(2);
    diagLayout->addLayout(diagBar);
    diagLayout->addWidget(diagnostics_, 1);
    auto updateEngineeringInfo = [this, engineeringInfo] {
        engineeringInfo->setText(session_.engineeringChecks()
                                     ? tr("%n engineering finding(s) (heuristics)", nullptr,
                                          static_cast<int>(diagnostics_->summary().engineering))
                                     : QString());
    };
    connect(diagnostics_, &DiagnosticsPanel::summaryChanged, engineeringInfo, updateEngineeringInfo);
    connect(engineering, &QCheckBox::toggled, this, [this](bool on) {
        session_.setEngineeringChecks(on);
        QSettings().setValue(QStringLiteral("validation/engineeringChecks"), on);
    });
    engineering->setChecked(QSettings().value(QStringLiteral("validation/engineeringChecks"), false).toBool());
    updateEngineeringInfo();
    auto* diag = dock(tr("Diagnostics"), QStringLiteral("diagnosticsDock"), diagBox, Qt::BottomDockWidgetArea);
    components_ = new ComponentBrowser(session_, this);
    auto* comps = dock(tr("Components"), QStringLiteral("componentsDock"), components_, Qt::LeftDockWidgetArea);
    tabifyDockWidget(findChild<QDockWidget*>(QStringLiteral("browserDock")), comps);
    findChild<QDockWidget*>(QStringLiteral("browserDock"))->raise();
    resizeDocks({insp}, {400}, Qt::Horizontal);
    resizeDocks({diag}, {120}, Qt::Vertical);
}

void MainWindow::buildStatusBar() {
    selectionLabel_ = new QLabel(this);
    validationLabel_ = new QLabel(this);
    validationLabel_->setObjectName(QStringLiteral("validationSummary"));
    statusBar()->addWidget(selectionLabel_, 1);
    statusBar()->addPermanentWidget(validationLabel_);
}

QString MainWindow::displayName() const {
    return projectDisplayName(QString::fromStdU16String(session_.filePath().u16string()),
                              QString::fromStdString(session_.project().metadata.name));
}

bool MainWindow::isPristine() const {
    return session_.filePath().empty() && !session_.isDirty() && session_.project().items.empty();
}

QList<QAction*> MainWindow::menuActions() const { return menuBar()->actions(); }

void MainWindow::updateTitle() {
    const QString title =
        fos::app::windowTitle(displayName(), session_.isDirty(), QCoreApplication::applicationVersion());
    if (title == windowTitle()) return;
    setWindowTitle(title);
    emit titleChanged();
}

void MainWindow::updateStatus() {
    const Selection& sel = session_.selection();
    QString text;
    if (const auto items = sel.allItems(); items.size() > 1) {
        text = tr("%1 items selected").arg(items.size());
    } else if (sel.partIds.size() == 1) {
        if (const domain::Part* p = session_.findPart(sel.partIds[0])) {
            const project::Item* item = session_.project().findItem(sel.itemId);
            text = tr("%1 — %2 (%3): %4 × %5 × %6 mm")
                       .arg(item ? QString::fromStdString(item->name()) : QString(), QString::fromStdString(p->name),
                            roleText(p->role), QString::fromStdString(core::formatLength(p->length)),
                            QString::fromStdString(core::formatLength(p->width)),
                            QString::fromStdString(core::formatLength(p->thickness)));
        }
    } else if (sel.partIds.size() > 1) {
        text = tr("%1 parts selected").arg(sel.partIds.size());
    } else if (const project::Item* item = session_.project().findItem(sel.itemId)) {
        const domain::Assembly* a =
            session_.resolved() ? session_.resolved()->model.findAssembly(domain::AssemblyId(sel.itemId)) : nullptr;
        text = a ? tr("%1: %2 parts").arg(QString::fromStdString(item->name())).arg(a->parts.size())
                 : tr("%1: not generated").arg(QString::fromStdString(item->name()));
    } else {
        text = tr("%1 item(s) in the project").arg(session_.project().items.size());
    }
    selectionLabel_->setText(text);
    const auto& s = diagnostics_->summary();
    validationLabel_->setText(tr("Errors: %1   Warnings: %2").arg(s.errors).arg(s.warnings));
    setTextRole(validationLabel_, s.errors ? TextRole::Error : (s.warnings ? TextRole::Warning : TextRole::Normal));
    validationLabel_->setStyleSheet(s.errors ? QStringLiteral("font-weight: bold;") : QString());
}

void MainWindow::updateUndoRedo() {
    const auto& doc = session_.document();
    const auto undo = doc.undoLabel();
    const auto redo = doc.redoLabel();
    a_.undo->setEnabled(undo.has_value());
    a_.redo->setEnabled(redo.has_value());
    a_.undo->setText(undo ? tr("&Undo %1").arg(commandText(*undo, session_.project())) : tr("&Undo"));
    a_.redo->setText(redo ? tr("&Redo %1").arg(commandText(*redo, session_.project())) : tr("&Redo"));
    const bool item = !session_.selection().itemId.empty();
    a_.deleteItem->setEnabled(item);
    a_.duplicateItem->setEnabled(item);
    a_.saveAsComponent->setEnabled(item);
    const project::Item* selected = item ? session_.project().findItem(session_.selection().itemId) : nullptr;
    a_.editWorktop->setEnabled(selected != nullptr && selected->panel() != nullptr &&
                               selected->panel()->panel.role == domain::PartRole::Worktop);
}

void MainWindow::syncViewportSelection() {
    const Selection& sel = session_.selection();
    std::vector<std::string> parts = sel.partIds;
    if (parts.empty() && !sel.itemId.empty() && session_.resolved())
        if (const auto* a = session_.resolved()->model.findAssembly(domain::AssemblyId(sel.itemId)))
            for (const auto& p : a->parts) parts.push_back(p.id.str());
    if (session_.resolved())
        for (const auto& extra : sel.extraItemIds)
            if (const auto* a = session_.resolved()->model.findAssembly(domain::AssemblyId(extra)))
                for (const auto& p : a->parts) parts.push_back(p.id.str());
    viewport_->setSelection(parts);
}

void MainWindow::updateResizeHandles() {
    const auto target = resizeTarget(session_, session_.selection().itemId);
    if (!target) {
        viewport_->setResizeTarget(std::nullopt);
        return;
    }
    viewport::ResizeTarget v;
    v.itemId = target->itemId;
    v.frame = target->placement;
    v.box = target->box;
    for (const ResizeHandle& h : target->handles) {
        const auto axis = h.axis == ResizeAxis::X   ? viewport::HandleAxis::X
                          : h.axis == ResizeAxis::Y ? viewport::HandleAxis::Y
                                                    : viewport::HandleAxis::Z;
        v.handles.push_back({axis, h.negative, h.value, resizeLabel(h.parameter).toStdString()});
    }
    viewport_->setResizeTarget(v);
}

void MainWindow::showError(const QString& title, const core::Error& error) {
    QMessageBox::critical(this, title, engineText(error.message));
}

bool MainWindow::prepareToClose() {
    if ((batch_ && !batch_->maybeSave()) || !maybeSave()) return false;
    // Leaving deliberately (saved or changes discarded): the recovery copy is no longer needed.
    session_.discardAutosave();
    return true;
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (!prepareToClose()) {
        event->ignore();
        return;
    }
    event->accept();
}

} // namespace fos::app::gui

namespace fos::app::gui {

void MainWindow::updateViewportRoom() {
    std::vector<viewport::RoomDisplaySolid> out;
    const auto& room = session_.project().settings.room;
    if (room) {
        const auto segs = project::roomWallSegments(*room);
        for (auto& s : project::roomSolids(session_.project())) {
            viewport::RoomDisplaySolid d;
            d.mesh = std::move(s.mesh);
            d.color = s.color;
            using Kind = project::RoomSolid::Kind;
            switch (s.kind) {
            case Kind::Floor: d.alpha = 1.0f; break;
            case Kind::Wall: d.alpha = 0.55f; break;
            case Kind::Skirting: d.alpha = 1.0f; break;
            case Kind::Ceiling: d.alpha = 0.25f; break;
            case Kind::Opening: d.alpha = s.surfaceName == "Door" ? 0.6f : 0.35f; break;
            }
            if (s.wall >= 0 && static_cast<std::size_t>(s.wall) < segs.size())
                d.outward = segs[static_cast<std::size_t>(s.wall)].outward;
            out.push_back(std::move(d));
        }
    }
    viewport_->setRoom(std::move(out), a_.hideFacingWalls->isChecked());
}

} // namespace fos::app::gui
