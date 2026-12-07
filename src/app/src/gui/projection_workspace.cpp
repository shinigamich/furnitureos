// SPDX-License-Identifier: AGPL-3.0-only
#include "projection_workspace.hpp"

#include "fos/app/session.hpp"
#include "icons.hpp"
#include "projection_canvas.hpp"
#include "projection_controller.hpp"

#include <QAction>
#include <QActionGroup>
#include <QGridLayout>
#include <QLabel>
#include <QMenu>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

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

    auto* hint = new QLabel(tr("S select · R draw panel · M mirror (Shift: horizontal line, Ctrl: move instead of "
                               "copy) · K scale · Del delete · Ctrl+1..6 views · Ctrl+0 three views · Esc cancels"),
                            this);
    hint->setObjectName(QStringLiteral("projectionHint"));
    hint->setWordWrap(true);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    layout->addLayout(grid_, 1);
    layout->addWidget(hint);

    for (ProjectionCanvas* c : {main_, front_, top_, side_})
        connect(c, &ProjectionCanvas::fitRequested, this, &ProjectionWorkspace::fit);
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
        Qt::Key key;
        QString tip;
    } toolDefs[] = {
        {ProjectionTool::Select, tr("Select"), "actionProjSelect", "tool-select", Qt::Key_S,
         tr("Select parts and edges; drag edges to resize, parts to move (Ctrl: copy)")},
        {ProjectionTool::DrawPanel, tr("Draw panel"), "actionProjDrawPanel", "proj-draw-rect", Qt::Key_R,
         tr("Draw a new panel as a rectangle in the view (type 600x400 Enter for an exact size)")},
        {ProjectionTool::Mirror, tr("Mirror"), "actionProjMirror", "tool-mirror", Qt::Key_M,
         tr("Mirror copies of the selection about a vertical line through the clicked point (Shift: horizontal "
            "line, Ctrl: mirror without keeping the originals)")},
        {ProjectionTool::Scale, tr("Scale"), "actionProjScale", "tool-scale", Qt::Key_K,
         tr("Scale the selected free panels: click the base point, type the new width and / or height")},
    };
    for (const auto& d : toolDefs) {
        QAction* a = make(d.text, d.name, d.icon, d.tip);
        a->setCheckable(true);
        a->setShortcut(QKeySequence(d.key));
        a->setShortcutContext(Qt::WidgetShortcut); // never fires: the focused view handles the key
        tools->addAction(a);
        toolBar_->addAction(a);
        toolActions_.push_back(a);
        connect(a, &QAction::triggered, this, [this, t = d.tool] { controller_->setTool(t); });
    }
    QAction* del = make(tr("Delete"), "actionProjDelete", "delete", tr("Delete the selected items (one undo step)"));
    connect(del, &QAction::triggered, this, [this] { controller_->deleteSelection(); });
    toolBar_->addAction(del);
    toolBar_->addSeparator();

    // View switcher (Ctrl+1..6 while the workspace has the focus).
    auto* viewButton = new QToolButton(toolBar_);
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

    QAction* hidden = make(tr("Hidden edges"), "actionProjHidden", "proj-hidden",
                           tr("Show the edges of parts behind other parts as dashed lines"));
    hidden->setCheckable(true);
    connect(hidden, &QAction::toggled, controller_, &ProjectionController::setShowHidden);
    toolBar_->addAction(hidden);
    QAction* snap = make(tr("Snap"), "actionProjSnap", "proj-snap",
                         tr("Snap to the other parts' edges and the 10 mm grid (hold Alt while dragging to turn it off)"));
    snap->setCheckable(true);
    snap->setChecked(true);
    connect(snap, &QAction::toggled, controller_, &ProjectionController::setSnapping);
    toolBar_->addAction(snap);
    QAction* colours = make(tr("Material colours"), "actionProjMaterialColours", "proj-material",
                            tr("Fill parts with their material colour instead of the colour of their role"));
    colours->setCheckable(true);
    connect(colours, &QAction::toggled, this, [this](bool on) {
        controller_->setColouring(on ? ProjectionColouring::Material : ProjectionColouring::Role);
    });
    toolBar_->addAction(colours);
    QAction* fitAction = make(tr("Fit"), "actionProjFit", "zoom-extents", tr("Fit the model into the views (Home)"));
    connect(fitAction, &QAction::triggered, this, &ProjectionWorkspace::fit);
    toolBar_->addAction(fitAction);
    showShortcutsInToolTips(toolBar_);
    syncActions();
}

void ProjectionWorkspace::syncActions() {
    const auto t = static_cast<std::size_t>(controller_->tool());
    if (t < toolActions_.size()) toolActions_[t]->setChecked(true);
    const ProjectionView v = currentView();
    for (QAction* a : viewActions_) a->setChecked(!threeViews_ && a->data().toInt() == static_cast<int>(v));
    if (threeAction_ && threeAction_->isChecked() != threeViews_) threeAction_->setChecked(threeViews_);
}

std::vector<ProjectionCanvas*> ProjectionWorkspace::visibleCanvases() const {
    if (threeViews_) return {top_, front_, side_};
    return {main_};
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
