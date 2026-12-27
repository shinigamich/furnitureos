// SPDX-License-Identifier: AGPL-3.0-only
#include "tool_controller.hpp"

#include "icons.hpp"
#include "dimension_edit.hpp"
#include "part_convert.hpp"
#include "tool_face_edit.hpp"
#include "tool_draw_panel.hpp"
#include "tool_move.hpp"
#include "tool_oriented_panel.hpp"
#include "tool_push_pull.hpp"
#include "tool_rotate.hpp"

#include "fos/app/generated_text.hpp"
#include "fos/app/session.hpp"
#include "fos/app/tools3d_edit.hpp"
#include "fos/viewport/viewport_widget.hpp"

#include <QAction>
#include <QActionGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QRubberBand>
#include <QStatusBar>
#include <QToolBar>

#include <cmath>

namespace fos::app::gui {

Tools3dController::Tools3dController(Session& session, viewport::ViewportWidget* viewport, QStatusBar* statusBar,
                                     QAction* measure, QWidget* window, QList<QAction*>& allActions)
    : QObject(window), session_(session), viewport_(viewport), statusBar_(statusBar), measure_(measure), window_(window) {
    group_ = new QActionGroup(this);
    group_->setExclusive(true);
    auto make = [&](const QString& text, const QString& name, QList<QKeySequence> keys, const QString& tip,
                    const QString& icon) {
        auto* a = new QAction(text, window);
        if (hasFosIcon(icon)) setActionIcon(a, icon);
        a->setObjectName(name);
        a->setCheckable(true);
        a->setShortcuts(keys);
        a->setToolTip(tip);
        a->setStatusTip(tip);
        group_->addAction(a);
        window->addAction(a);
        actions_ << a;
        allActions << a;
        return a;
    };
    make(tr("&Select"), QStringLiteral("actionToolSelect"), {QKeySequence(Qt::Key_Q)},
         tr("Select: click, Ctrl+click to add, drag on empty space to box-select"), QStringLiteral("tool-select"))
        ->setChecked(true);
    make(tr("&Move tool"), QStringLiteral("actionToolMove"), {QKeySequence(Qt::Key_M), QKeySequence(Qt::Key_G)},
         tr("Move or copy (Ctrl) the selection in 3D with snapping and typed distances"), QStringLiteral("tool-move"));
    make(tr("R&otate tool"), QStringLiteral("actionToolRotate"), {QKeySequence(Qt::Key_R)},
         tr("Rotate the selection in 90° steps or by a typed angle"), QStringLiteral("tool-rotate"));
    make(tr("Draw &panel"), QStringLiteral("actionToolDrawPanel"), {QKeySequence(Qt::Key_P)},
         tr("Draw a free panel as a rectangle on a face or on the grid plane"), QStringLiteral("tool-draw-panel"));
    make(tr("Panel &between"), QStringLiteral("actionToolPanelBetween"), {QKeySequence(Qt::Key_B)},
         tr("Fill the gap between two facing faces with a panel"), QStringLiteral("tool-panel-between"));
    make(tr("Push/p&ull"), QStringLiteral("actionToolPushPull"), {QKeySequence(Qt::Key_U)},
         tr("Drag a face of a free panel along its normal to resize it"), QStringLiteral("tool-push-pull"));
    // Orientation-first panels (Bazis style). Ctrl+Shift: H / Shift+H / Alt+H, F and V alone are
    // taken (hide, isolate, show all, zoom to selection) and plain letters are typed into tools.
    make(tr("&Horizontal panel"), QStringLiteral("actionToolHorizontalPanel"),
         {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_H)},
         tr("Add a horizontal panel filling the free space under the cursor (Space: base point, type the offset)"),
         QStringLiteral("panel-horizontal"));
    make(tr("&Vertical panel"), QStringLiteral("actionToolVerticalPanel"), {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_V)},
         tr("Add a vertical (side) panel filling the free space under the cursor (Space: base point, type the offset)"),
         QStringLiteral("panel-vertical"));
    make(tr("&Frontal panel"), QStringLiteral("actionToolFrontalPanel"), {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F)},
         tr("Add a frontal panel filling the free space under the cursor (Space: base point, type the offset)"),
         QStringLiteral("panel-frontal"));

    tools_ = {new MoveTool(session_, settings_, this), new RotateTool(session_, settings_, this),
              new DrawPanelTool(session_, settings_, this), new PanelBetweenTool(session_, settings_, this),
              new PushPullTool(session_, settings_, this),
              new OrientedPanelTool(session_, settings_, furniture::PanelOrientation::Horizontal, this),
              new OrientedPanelTool(session_, settings_, furniture::PanelOrientation::VerticalSide, this),
              new OrientedPanelTool(session_, settings_, furniture::PanelOrientation::VerticalFront, this)};
    for (auto* t : tools_) {
        connect(t, &ModelingTool::hintChanged, this, &Tools3dController::showHint);
        connect(t, &ModelingTool::message, this, [this](const QString& text) { statusBar_->showMessage(text, 10000); });
    }
    for (int i = 0; i < actions_.size(); ++i)
        connect(actions_[i], &QAction::triggered, this, [this, i] { activate(i); });

    // Select: Items | Parts | Edges (part_editing.hpp). Edges runs the face tool.
    faceTool_ = new FaceEditTool(session_, settings_, this);
    connect(faceTool_, &ModelingTool::hintChanged, this, &Tools3dController::showHint);
    connect(faceTool_, &ModelingTool::message, this, [this](const QString& text) { statusBar_->showMessage(text, 10000); });
    connect(faceTool_, &FaceEditTool::convertRequested, this,
            [this](const QString& itemId) { offerConvertToPanels(window_, session_, itemId.toStdString()); });
    auto* modes = new QActionGroup(this);
    modes->setExclusive(true);
    const std::pair<SelectMode, const char*> modeNames[] = {
        {SelectMode::Items, "actionSelectItems"}, {SelectMode::Parts, "actionSelectParts"}, {SelectMode::Edges, "actionSelectEdges"}};
    const QString modeTips[] = {
        tr("Select whole items: a click on a part of a group selects the whole group (Tab: next mode)"),
        tr("Select single parts: a click selects the panel or cabinet part under the cursor, also inside a group "
           "(Tab: next mode)"),
        tr("Select faces and edges: drag an edge to resize a panel, a face to move it along its normal; type a "
           "value for exact sizes (Tab: next mode)")};
    const char* const modeIcons[3] = {"cabinet", "panel-vertical", "tool-push-pull"};
    for (int i = 0; i < 3; ++i) {
        auto* a = new QAction(selectModeText(modeNames[i].first), window);
        a->setObjectName(QString::fromLatin1(modeNames[i].second));
        a->setCheckable(true);
        a->setIcon(fosIcon(QString::fromLatin1(modeIcons[i])));
        a->setToolTip(modeTips[i]);
        a->setStatusTip(modeTips[i]);
        modes->addAction(a);
        modeActions_ << a;
        allActions << a;
        const SelectMode mode = modeNames[i].first;
        connect(a, &QAction::triggered, this, [this, mode] { setSelectMode(mode); });
    }
    modeActions_[1]->setChecked(true);

    // The context toolbar of the 3D workspace: the tools and the settings of new panels here;
    // the main window appends measure / section and the view actions (main_window_actions.cpp).
    toolBar_ = new QToolBar(tr("Model"), window);
    toolBar_->setObjectName(QStringLiteral("tools3dToolbar"));
    showShortcutsInToolTips(toolBar_);
    for (QAction* a : actions_)
        if (!a->icon().isNull()) toolBar_->addAction(a); // icon-less tools: menu and shortcut only
    toolBar_->addSeparator();
    toolBar_->addWidget(new QLabel(tr("Select: "), toolBar_));
    for (QAction* a : modeActions_) toolBar_->addAction(a);
    toolBar_->addSeparator();
    toolBar_->addWidget(new QLabel(tr("Material "), toolBar_));
    material_ = new QComboBox(toolBar_);
    material_->setObjectName(QStringLiteral("tools3dMaterial"));
    material_->setToolTip(tr("Material of new panels (its thickness is the panel thickness)"));
    toolBar_->addWidget(material_);
    toolBar_->addWidget(new QLabel(tr(" Grid "), toolBar_));
    grid_ = new QDoubleSpinBox(toolBar_);
    grid_->setObjectName(QStringLiteral("tools3dGrid"));
    grid_->setRange(0, 1000);
    grid_->setDecimals(1);
    grid_->setSuffix(tr(" mm"));
    grid_->setValue(settings_.grid);
    grid_->setToolTip(tr("Grid step for snapping (0 = off)"));
    toolBar_->addWidget(grid_);
    auto* snap = new QCheckBox(tr("Snap"), toolBar_);
    snap->setChecked(true);
    snap->setToolTip(tr("Snap to part corners, edges, midpoints and faces (hold Alt to suspend)"));
    toolBar_->addWidget(snap);
    connect(grid_, &QDoubleSpinBox::valueChanged, this, [this](double v) { settings_.grid = v; });
    connect(snap, &QCheckBox::toggled, this, [this](bool on) { settings_.snap = on; });
    connect(material_, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (i >= 0) settings_.materialId = material_->itemData(i).toString().toStdString();
    });

    hint_ = new QLabel(window);
    hint_->setObjectName(QStringLiteral("tools3dHint"));
    // Never shown / hidden explicitly: QStatusBar hides its normal widgets while a temporary
    // message (a tool's result) is shown and shows them again afterwards; an explicit
    // setVisible() would paint the hint over that message.
    statusBar_->addWidget(hint_, 3);

    // Typed values on resize handles and gap dimensions of the selected free panel.
    dimensions_ = new DimensionEditController(session_, viewport_, settings_, statusBar_, this);
    connect(dimensions_->tool(), &ModelingTool::hintChanged, this, &Tools3dController::showHint);

    connect(&session_, &Session::projectChanged, this, [this] {
        refreshMaterials();
        for (auto* t : tools_) t->reset();
    });
    connect(&session_, &Session::documentReplaced, this, [this] {
        refreshMaterials();
        for (auto* t : tools_) t->reset();
    });
    connect(viewport_, &viewport::ViewportWidget::activeToolChanged, this, [this] {
        syncSelectMode();
        syncActions();
        showHint();
    });
    if (measure_)
        connect(measure_, &QAction::toggled, this, [this](bool on) {
            if (on && viewport_->activeTool()) viewport_->setActiveTool(nullptr);
        });
    viewport_->installEventFilter(this);
    refreshMaterials();
}

Tools3dController::~Tools3dController() {
    // The tools are destroyed with this object: never leave the viewport pointing at one.
    if (!viewport_) return;
    for (auto* t : tools_)
        if (viewport_->activeTool() == static_cast<viewport::ViewportTool*>(t)) viewport_->setActiveTool(nullptr);
    if (viewport_->activeTool() == static_cast<viewport::ViewportTool*>(dimensions_->tool()) ||
        viewport_->activeTool() == static_cast<viewport::ViewportTool*>(faceTool_))
        viewport_->setActiveTool(nullptr);
}

void Tools3dController::populateMenu(QMenu* menu) {
    for (QAction* a : actions_) menu->addAction(a);
    QMenu* modes = menu->addMenu(tr("Select &mode"));
    for (QAction* a : modeActions_) modes->addAction(a);
}

void Tools3dController::setSelectMode(SelectMode mode) {
    selectMode_ = mode;
    modeActions_[static_cast<int>(mode)]->setChecked(true);
    const auto* active = viewport_->activeTool();
    if (mode == SelectMode::Edges) {
        if (measure_ && measure_->isChecked()) measure_->setChecked(false);
        if (active != static_cast<viewport::ViewportTool*>(faceTool_)) viewport_->setActiveTool(faceTool_);
        viewport_->setFocus();
    } else if (active == static_cast<viewport::ViewportTool*>(faceTool_)) {
        viewport_->setActiveTool(nullptr);
    }
    statusBar_->showMessage(tr("Select: %1").arg(selectModeText(mode)), 4000);
    syncActions();
    showHint();
}

void Tools3dController::syncSelectMode() {
    const auto* active = viewport_->activeTool();
    if (active == static_cast<viewport::ViewportTool*>(faceTool_)) selectMode_ = SelectMode::Edges;
    else if (selectMode_ == SelectMode::Edges && active == nullptr) selectMode_ = SelectMode::Parts;
    modeActions_[static_cast<int>(selectMode_)]->setChecked(true);
}

QList<QAction*> Tools3dController::actions() const { return actions_; }

ModelingTool* Tools3dController::tool(int index) const {
    return index >= 1 && index <= static_cast<int>(tools_.size()) ? tools_[static_cast<std::size_t>(index - 1)] : nullptr;
}

void Tools3dController::activate(int index) {
    // Moving / rotating / pulling ONE part of a template cabinet needs free panels: offer them.
    if ((index == 1 || index == 2 || index == 5) && selectMode_ != SelectMode::Items) {
        if (const auto part = selectedTemplatePart(session_))
            offerConvertToPanels(window_, session_, part->itemId);
    }
    ModelingTool* t = tool(index);
    if (t) {
        if (measure_ && measure_->isChecked()) measure_->setChecked(false);
        viewport_->setFocus();
    }
    if (viewport_->activeTool() != t) viewport_->setActiveTool(t);
    syncActions();
    showHint();
}

void Tools3dController::syncActions() {
    const auto* active = viewport_->activeTool();
    int index = 0;
    for (std::size_t i = 0; i < tools_.size(); ++i)
        if (static_cast<const viewport::ViewportTool*>(tools_[i]) == active) index = static_cast<int>(i) + 1;
    actions_[index]->setChecked(true);
}

void Tools3dController::showHint() {
    const auto* active = viewport_->activeTool();
    QString text;
    for (auto* t : tools_)
        if (static_cast<const viewport::ViewportTool*>(t) == active) text = t->hint();
    if (static_cast<const viewport::ViewportTool*>(dimensions_->tool()) == active) text = dimensions_->tool()->hint();
    if (static_cast<const viewport::ViewportTool*>(faceTool_) == active) text = faceTool_->hint();
    hint_->setText(text);
}

void Tools3dController::refreshMaterials() {
    const QString current = material_->currentData().toString();
    QSignalBlocker block(material_);
    material_->clear();
    for (const auto& m : session_.project().libraries.materials)
        material_->addItem(QStringLiteral("%1 (%2 mm)").arg(generatedText(m.name)).arg(m.thickness),
                           QString::fromStdString(m.id.str()));
    int index = material_->findData(current);
    if (index < 0) index = material_->findData(QString::fromLatin1(project::defaults::kParticleboard18));
    if (index < 0 && material_->count() > 0) index = 0;
    material_->setCurrentIndex(index);
    settings_.materialId = index >= 0 ? material_->itemData(index).toString().toStdString() : std::string{};
}

bool Tools3dController::eventFilter(QObject* watched, QEvent* event) {
    if (watched != viewport_) return QObject::eventFilter(watched, event);
    if (event->type() == QEvent::KeyPress && viewport_->activeTool()) {
        // Tab / Shift+Tab would move the keyboard focus (QWidget::event) before the tool sees
        // them: hand them to the tool first (value box fields, draw plane, orientation).
        auto* k = static_cast<QKeyEvent*>(event);
        if ((k->key() == Qt::Key_Tab || k->key() == Qt::Key_Backtab) &&
            !(k->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
            viewport::ToolContext ctx(*viewport_, viewport_->camera(), viewport_->scene());
            if (viewport_->activeTool()->keyPress(ctx, *k)) {
                viewport_->update();
                return true;
            }
        }
    }
    if (event->type() == QEvent::KeyPress) {
        // Tab with the Select tool (or the Edges face tool idle): next selection mode.
        auto* k = static_cast<QKeyEvent*>(event);
        const auto* active = viewport_->activeTool();
        if (k->key() == Qt::Key_Tab && !(k->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) &&
            !viewport_->measureMode() && (active == nullptr || active == static_cast<viewport::ViewportTool*>(faceTool_))) {
            setSelectMode(nextSelectMode(selectMode_));
            return true;
        }
    }
    if (event->type() == QEvent::ShortcutOverride && viewport_->activeTool()) {
        // Keys a tool types (numbers, axis letters, Enter) must reach it instead of the window's
        // single-key shortcuts (1-4 display modes, P draw panel, ...).
        auto* k = static_cast<QKeyEvent*>(event);
        if (k->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))
            return QObject::eventFilter(watched, event);
        const int key = k->key();
        const bool rotate = viewport_->activeTool() == static_cast<viewport::ViewportTool*>(tool(2));
        const bool numeric = (key >= Qt::Key_0 && key <= Qt::Key_9) || key == Qt::Key_Period || key == Qt::Key_Comma ||
                             key == Qt::Key_Minus || key == Qt::Key_Plus || key == Qt::Key_Asterisk ||
                             key == Qt::Key_Backspace || key == Qt::Key_Return || key == Qt::Key_Enter ||
                             key == Qt::Key_Tab || key == Qt::Key_Space;
        const bool letters = key == Qt::Key_X || key == Qt::Key_Y || key == Qt::Key_Z ||
                             (rotate && (key == Qt::Key_P || key == Qt::Key_C));
        if (numeric || letters) event->accept();
        return QObject::eventFilter(watched, event);
    }
    if (!viewport_->activeTool() && !viewport_->measureMode() && boxSelectEvent(event)) return true;
    return QObject::eventFilter(watched, event);
}

bool Tools3dController::boxSelectEvent(QEvent* event) {
    switch (event->type()) {
    case QEvent::MouseButtonPress: {
        auto* m = static_cast<QMouseEvent*>(event);
        if (m->button() != Qt::LeftButton || (m->modifiers() & Qt::ShiftModifier)) return false;
        const QPoint p = m->position().toPoint();
        if (!viewport_->partAt(p).empty() || viewport_->handleAt(p) || viewport_->dimensionAt(p)) return false;
        bandPressed_ = true;
        bandStart_ = m->position();
        return true;
    }
    case QEvent::MouseMove: {
        if (!bandPressed_) return false;
        auto* m = static_cast<QMouseEvent*>(event);
        const QPointF d = m->position() - bandStart_;
        if (!band_ && std::hypot(d.x(), d.y()) >= 4) band_ = new QRubberBand(QRubberBand::Rectangle, viewport_);
        if (band_) {
            band_->setGeometry(QRect(bandStart_.toPoint(), m->position().toPoint()).normalized());
            band_->show();
        }
        return true;
    }
    case QEvent::MouseButtonRelease: {
        auto* m = static_cast<QMouseEvent*>(event);
        if (!bandPressed_ || m->button() != Qt::LeftButton) return false;
        bandPressed_ = false;
        const bool additive = m->modifiers() & Qt::ControlModifier;
        if (band_) {
            band_->deleteLater();
            band_ = nullptr;
            finishBoxSelect(bandStart_, m->position(), additive);
        } else if (!additive) {
            session_.setSelection({}); // click on empty space clears the selection
        }
        return true;
    }
    default: return false;
    }
}

void Tools3dController::finishBoxSelect(QPointF from, QPointF to, bool additive) {
    const auto& scene = viewport_->scene();
    const auto& camera = viewport_->camera();
    std::vector<ScreenPart> boxes;
    for (std::size_t i = 0; i < scene.parts().size(); ++i) {
        if (!scene.isVisible(i)) continue;
        const auto& part = scene.parts()[i];
        if (session_.itemOfPart(part.id).empty()) continue;
        ScreenPart b{part.id, {1e300, 1e300}, {-1e300, -1e300}};
        bool ok = true;
        const geometry::Aabb lb = scene.localBounds(i); // bent parts (ADR-0009): the bent box
        for (int c = 0; c < 8 && ok; ++c) {
            const geometry::Vec3 local{(c & 1) ? lb.max.x : lb.min.x, (c & 2) ? lb.max.y : lb.min.y,
                                       (c & 4) ? lb.max.z : lb.min.z};
            const auto px = camera.projectToPixel(part.world.applyPoint(local));
            if (!px) ok = false;
            else {
                b.min = {std::min(b.min.x, px->x), std::min(b.min.y, px->y)};
                b.max = {std::max(b.max.x, px->x), std::max(b.max.y, px->y)};
            }
        }
        if (ok) boxes.push_back(std::move(b));
    }
    // Items mode selects whole items (and groups), Parts / Edges single parts (part_editing.hpp).
    const auto parts = boxSelectParts(boxes, {from.x(), from.y()}, {to.x(), to.y()});
    session_.setSelection(boxSelection(session_, selectMode_, parts, additive));
    const Selection& sel = session_.selection();
    if (!sel.partIds.empty() && sel.extraItemIds.empty())
        statusBar_->showMessage(tr("%n part(s) selected", nullptr, static_cast<int>(sel.partIds.size())), 5000);
    else
        statusBar_->showMessage(tr("%1 item(s) selected").arg(sel.allItems().size()), 5000);
}

} // namespace fos::app::gui
