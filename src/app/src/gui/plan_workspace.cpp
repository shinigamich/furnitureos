// SPDX-License-Identifier: AGPL-3.0-only
#include "plan_workspace.hpp"
#include "fos/app/project_name.hpp"

#include "delete_key.hpp"

#include "flow_layout.hpp"
#include "fos/app/edit_tools.hpp"
#include "fos/app/engine_text.hpp"
#include "fos/app/plan_view.hpp"
#include "fos/app/room_edit.hpp"
#include "fos/app/session.hpp"
#include "fos/geometry/polygon.hpp"
#include "plan_canvas.hpp"
#include "room_dialog.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace fos::app::gui {
namespace {

QDoubleSpinBox* mmBox(double value, double min, QWidget* parent) {
    auto* box = new QDoubleSpinBox(parent);
    box->setRange(min, 100000.0);
    box->setDecimals(1);
    box->setSingleStep(10);
    box->setSuffix(QCoreApplication::translate("fos::app::gui::PlanWorkspace", " mm"));
    box->setValue(value);
    box->setKeyboardTracking(false); // typed values apply on Enter / focus out: one undo step per edit
    return box;
}

} // namespace

PlanWorkspace::PlanWorkspace(Session& session, QWidget* parent) : QWidget(parent), session_(session) {
    setObjectName(QStringLiteral("planWorkspace"));
    canvas_ = new PlanCanvas(this);

    auto button = [this](const QString& text, const QString& tip, const QString& name) {
        auto* b = new QPushButton(text, this);
        b->setToolTip(tip);
        b->setObjectName(name);
        return b;
    };
    auto* fit = button(tr("Fit"), tr("Show all items and the room"), QStringLiteral("planFit"));
    auto* zoomIn = button(tr("Zoom in"), tr("Zoom in (also: mouse wheel)"), QStringLiteral("planZoomIn"));
    auto* zoomOut = button(tr("Zoom out"), tr("Zoom out (also: mouse wheel)"), QStringLiteral("planZoomOut"));
    rotate_ = button(tr("Rotate 90°"), tr("Rotate the selected item 90° counter-clockwise about its centre"),
                     QStringLiteral("planRotate"));
    auto* svg = button(tr("Export SVG…"), tr("Save the plan as an SVG drawing (1 unit = 1 mm)"),
                       QStringLiteral("planExportSvg"));
    connect(fit, &QPushButton::clicked, canvas_, &PlanCanvas::fitToView);
    connect(zoomIn, &QPushButton::clicked, this, [this] { canvas_->zoomBy(1.25); });
    connect(zoomOut, &QPushButton::clicked, this, [this] { canvas_->zoomBy(0.8); });
    connect(rotate_, &QPushButton::clicked, this, &PlanWorkspace::rotateSelected);
    connect(svg, &QPushButton::clicked, this, &PlanWorkspace::exportSvg);

    addRoom_ = button(tr("Add room"), tr("Add a rectangular room to the project (saved with it, undoable)"),
                      QStringLiteral("planAddRoom"));
    removeRoom_ = button(tr("Remove room"), tr("Remove the room from the project (undoable)"),
                         QStringLiteral("planRemoveRoom"));
    roomDialog_ = button(tr("Room…"), tr("Edit all room settings: outline, ceiling, finishes, windows and doors"),
                         QStringLiteral("planRoomDialog"));
    addWindow_ = button(tr("Add window"), tr("Click a wall to place a window (then type its numbers)"),
                        QStringLiteral("planAddWindow"));
    addDoor_ = button(tr("Add door"), tr("Click a wall to place a door (then type its numbers)"),
                      QStringLiteral("planAddDoor"));
    editOpening_ = button(tr("Edit opening…"), tr("Edit the selected window or door (also: double-click it)"),
                          QStringLiteral("planEditOpening"));
    removeOpening_ = button(tr("Remove opening"), tr("Remove the selected window or door"),
                            QStringLiteral("planRemoveOpening"));
    for (QPushButton* b : {addWindow_, addDoor_}) b->setCheckable(true);
    connect(roomDialog_, &QPushButton::clicked, this, &PlanWorkspace::editRoomDialog);
    connect(addWindow_, &QPushButton::toggled, this,
            [this](bool on) { armOpening(project::RoomOpening::Kind::Window, on); });
    connect(addDoor_, &QPushButton::toggled, this, [this](bool on) { armOpening(project::RoomOpening::Kind::Door, on); });
    connect(editOpening_, &QPushButton::clicked, this,
            [this] { editOpening(QString::fromStdString(canvas_->selectedOpening())); });
    new DeleteKeyFilter(canvas_, removeOpening_, true); // no opening selected: the selected cabinet
    connect(removeOpening_, &QPushButton::clicked, this, [this] {
        const auto r = applyRemoveOpening(session_, canvas_->selectedOpening());
        showMessage(r ? QString() : tr("Opening refused: %1").arg(engineText(r.error().message)));
    });
    connect(canvas_, &PlanCanvas::wallClicked, this, &PlanWorkspace::addOpeningAt);
    connect(canvas_, &PlanCanvas::openingSelected, this, [this] { syncOpeningButtons(); });
    connect(canvas_, &PlanCanvas::openingDoubleClicked, this, &PlanWorkspace::editOpening);
    connect(canvas_, &PlanCanvas::openingMoveRequested, this, [this](const QString& id, double offset) {
        const auto r = applyMoveOpening(session_, id.toStdString(), offset);
        showMessage(r ? QString() : tr("Opening refused: %1").arg(engineText(r.error().message)));
    });
    connect(canvas_, &PlanCanvas::wallSelected, this, [this](int) {
        syncOpeningButtons();
        showMessage(QString());
    });
    connect(canvas_, &PlanCanvas::wallMoveRequested, this, [this](int wall, double distance) {
        const auto before = planRoom(session_);
        const auto r = applyMoveWall(session_, wall, distance);
        reportRoomEdit(r, before, tr("Wall %1 moved.").arg(wall + 1));
    });
    connect(canvas_, &PlanCanvas::dimensionEntered, this,
            [this](PlanDimension::Kind kind, int wall, const QString& opening, double value) {
                const auto before = planRoom(session_);
                const std::string id = opening.toStdString();
                switch (kind) {
                case PlanDimension::Kind::WallLength:
                    reportRoomEdit(applySetWallLength(session_, wall, value), before,
                                   tr("Wall %1 is now %2 long.").arg(wall + 1).arg(planLengthText(value)));
                    break;
                case PlanDimension::Kind::OpeningWidth:
                    reportRoomEdit(applySetOpeningWidth(session_, id, value), before, QString());
                    break;
                case PlanDimension::Kind::OpeningStart:
                case PlanDimension::Kind::OpeningEnd:
                    reportRoomEdit(applySetOpeningDistance(session_, id, kind == PlanDimension::Kind::OpeningEnd, value),
                                   before, QString());
                    break;
                }
            });
    connect(canvas_, &PlanCanvas::dimensionRejected, this,
            [this](const QString& text) { showMessage(tr("'%1' is not a length in mm.").arg(text)); });
    roomWidth_ = mmBox(3000, 1, this);
    roomDepth_ = mmBox(2000, 1, this);
    roomHeight_ = mmBox(0, 0, this);
    roomHeight_->setSpecialValueText(tr("not set"));
    roomWall_ = mmBox(100, 0, this);
    roomX_ = mmBox(0, -100000, this);
    roomY_ = mmBox(0, -100000, this);
    roomWidth_->setToolTip(tr("Inner room width along X"));
    roomDepth_->setToolTip(tr("Inner room depth along Y"));
    roomHeight_->setToolTip(tr("Floor to ceiling height (0 = not set)"));
    roomWall_->setToolTip(tr("Wall thickness (drawing only)"));
    roomX_->setToolTip(tr("X of the inner left wall"));
    roomY_->setToolTip(tr("Y of the inner front wall"));
    for (QDoubleSpinBox* box : {roomWidth_, roomDepth_, roomHeight_, roomWall_, roomX_, roomY_})
        connect(box, &QDoubleSpinBox::valueChanged, this, &PlanWorkspace::applyRoomFields);
    connect(addRoom_, &QPushButton::clicked, this, &PlanWorkspace::applyRoomFields);
    connect(removeRoom_, &QPushButton::clicked, this, [this] {
        const auto r = applyPlanRoom(session_, std::nullopt);
        showMessage(r ? QString() : tr("Room refused: %1").arg(engineText(r.error().message)));
    });

    // Wrapping rows: the controls never force the main window wider.
    auto* tools = new FlowLayout;
    tools->addWidget(flowGroup(this, {}, {fit, zoomIn, zoomOut, rotate_, svg}));
    auto* room = new FlowLayout;
    room->addWidget(flowGroup(this, {}, {addRoom_, removeRoom_, roomDialog_}));
    room->addWidget(flowGroup(this, {}, {addWindow_, addDoor_, editOpening_, removeOpening_}));
    room->addWidget(flowGroup(this, tr("W"), {roomWidth_}));
    room->addWidget(flowGroup(this, tr("D"), {roomDepth_}));
    room->addWidget(flowGroup(this, tr("H"), {roomHeight_}));
    room->addWidget(flowGroup(this, tr("Wall"), {roomWall_}));
    room->addWidget(flowGroup(this, tr("X"), {roomX_}));
    room->addWidget(flowGroup(this, tr("Y"), {roomY_}));

    message_ = new QLabel(this);
    message_->setObjectName(QStringLiteral("planMessage"));
    message_->setWordWrap(true);
    auto* hint = new QLabel(tr("Drag an item to move it (snaps to item edges and walls); wheel zooms, middle or "
                               "right button pans. Ctrl+click selects several items; arrow keys move the selection by 1 mm (Shift: "
                               "10 mm). Each move or rotation is one undo step. Windows and doors: use Add window / Add door and click a wall, "
                               "then drag them along the wall or double-click to type their numbers. Walls: drag one to move it (10 mm steps, "
                               "Alt: free, Esc: cancel) or click it and type its length."),
                            this);
    hint->setWordWrap(true);

    auto* layout = new QVBoxLayout(this);
    layout->addLayout(tools);
    layout->addLayout(room);
    layout->addWidget(canvas_, 1);
    layout->addWidget(message_);
    layout->addWidget(hint);

    connect(canvas_, &PlanCanvas::itemClicked, this, [this](const QString& id) {
        session_.selectItem(id.toStdString());
    });
    connect(canvas_, &PlanCanvas::itemToggled, this,
            [this](const QString& id) { session_.toggleItemSelected(id.toStdString()); });
    connect(canvas_, &PlanCanvas::nudgeRequested, this, [this](double dx, double dy) {
        if (session_.selection().itemId.empty()) return;
        const auto r = nudgeSelectedItems(session_, {dx, dy, 0});
        showMessage(r ? QString() : tr("Move refused: %1").arg(engineText(r.error().message)));
    });
    connect(canvas_, &PlanCanvas::moveRequested, this, [this](const QString& id, double dx, double dy) {
        // Dragging an item of a multi-selection moves the whole selection (one undo step).
        const auto all = session_.selection().allItems();
        const bool group = all.size() > 1 && std::find(all.begin(), all.end(), id.toStdString()) != all.end();
        const auto r = group ? nudgeSelectedItems(session_, {dx, dy, 0}) : applyPlanMove(session_, id.toStdString(), {dx, dy});
        showMessage(r ? QString() : tr("Move refused: %1").arg(engineText(r.error().message)));
    });
    connect(&session_, &Session::projectChanged, this, [this] {
        syncRoom();
        stale_ = true;
        if (isVisible()) refresh();
    });
    connect(&session_, &Session::selectionChanged, this, [this] {
        canvas_->setSelectedItem(session_.selection().itemId);
        canvas_->setExtraSelectedItems(session_.selection().extraItemIds);
        updateButtons();
    });
    syncRoom();
    updateButtons();
}

void PlanWorkspace::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (stale_) refresh();
}

void PlanWorkspace::refresh() {
    stale_ = false;
    canvas_->setFootprints(planFootprints(session_));
    canvas_->setSelectedItem(session_.selection().itemId);
    canvas_->setExtraSelectedItems(session_.selection().extraItemIds);
    if (session_.resolved() == nullptr)
        showMessage(tr("The project could not be resolved: %1").arg(QString::fromStdString(session_.resolveError())));
    updateButtons();
}

void PlanWorkspace::applyRoomFields() {
    // Editing the fields of a project without a room changes nothing until "Add room".
    if (!planRoom(session_) && sender() != addRoom_) return;
    project::RoomSettings room = planRoom(session_).value_or(project::RoomSettings{});
    room.width = roomWidth_->value();
    room.depth = roomDepth_->value();
    if (roomHeight_->value() > 0) room.height = roomHeight_->value();
    room.wallThickness = roomWall_->value();
    room.origin = {roomX_->value(), roomY_->value()};
    if (!room.outline.empty()) { // polygon room: the extent follows the outline (edited in the Room dialog)
        room.width = planRoom(session_)->width;
        room.depth = planRoom(session_)->depth;
        room.origin = planRoom(session_)->origin;
    }
    if (room.ceiling && !room.height) room.ceiling = false;
    const auto r = applyPlanRoom(session_, room);
    showMessage(r ? QString() : tr("Room refused: %1").arg(engineText(r.error().message)));
    if (!r) syncRoom(); // back to the project's values
}

void PlanWorkspace::syncRoom() {
    const auto& room = planRoom(session_);
    if (room) {
        const std::initializer_list<std::pair<QDoubleSpinBox*, double>> values{
            {roomWidth_, room->width},
            {roomDepth_, room->depth},
            {roomHeight_, room->height.value_or(0.0)},
            {roomWall_, room->wallThickness},
            {roomX_, room->origin.x},
            {roomY_, room->origin.y}};
        for (const auto& [box, value] : values) {
            const QSignalBlocker block(box);
            box->setValue(value);
        }
    }
    for (QDoubleSpinBox* box : {roomWidth_, roomDepth_, roomHeight_, roomWall_, roomX_, roomY_})
        box->setEnabled(room.has_value());
    if (room && !room->outline.empty())
        for (QDoubleSpinBox* box : {roomWidth_, roomDepth_, roomX_, roomY_}) box->setEnabled(false);
    roomDialog_->setEnabled(true);
    if (!room && canvas_->addOpeningMode()) armOpening(*canvas_->addOpeningMode(), false);
    addRoom_->setEnabled(!room);
    removeRoom_->setEnabled(room.has_value());
    canvas_->setRoom(room);
    if (!room || !std::any_of(room->openings.begin(), room->openings.end(),
                              [&](const auto& o) { return o.id == canvas_->selectedOpening(); }))
        canvas_->setSelectedOpening({});
    syncOpeningButtons();
}

void PlanWorkspace::reportRoomEdit(const core::Result<void>& result,
                                   const std::optional<project::RoomSettings>& before, const QString& done) {
    if (!result) {
        showMessage(tr("Room refused: %1").arg(engineText(result.error().message)));
        return;
    }
    const auto& room = planRoom(session_);
    QStringList text;
    if (!done.isEmpty()) text << done;
    if (room) {
        const auto footprints = planFootprints(session_);
        QStringList names;
        for (const auto& o : itemsOverlappingWalls(*room, footprints)) names << QString::fromStdString(o.name);
        if (!names.isEmpty())
            text << tr("Warning: furniture now runs into a wall: %1.").arg(names.join(QStringLiteral(", ")));
        // A wall moved inwards can jump right over an item: that is not an overlap, but worth saying.
        if (before) {
            QStringList outside;
            const geometry::Polygon2 was{before->interior()}, now{room->interior()};
            for (const auto& f : footprints) {
                const auto c = f.bounds.center();
                if (geometry::locatePoint(was, c) == geometry::PointLocation::Inside &&
                    geometry::locatePoint(now, c) == geometry::PointLocation::Outside &&
                    !names.contains(QString::fromStdString(f.name)))
                    outside << QString::fromStdString(f.name);
            }
            if (!outside.isEmpty())
                text << tr("Warning: furniture is now outside the room: %1.").arg(outside.join(QStringLiteral(", ")));
        }
    }
    showMessage(text.join(QLatin1Char(' ')));
}

void PlanWorkspace::syncOpeningButtons() {
    const bool room = planRoom(session_).has_value();
    addWindow_->setEnabled(room);
    addDoor_->setEnabled(room);
    const bool selected = !canvas_->selectedOpening().empty();
    editOpening_->setEnabled(selected);
    removeOpening_->setEnabled(selected);
}

void PlanWorkspace::armOpening(project::RoomOpening::Kind kind, bool on) {
    const bool window = kind == project::RoomOpening::Kind::Window;
    QPushButton* own = window ? addWindow_ : addDoor_;
    QPushButton* other = window ? addDoor_ : addWindow_;
    if (!on && canvas_->addOpeningMode() != kind) return; // the other kind is armed: leave it
    {
        const QSignalBlocker b(own), b2(other);
        own->setChecked(on);
        if (on) other->setChecked(false);
    }
    canvas_->setAddOpeningMode(on ? std::optional<project::RoomOpening::Kind>(kind) : std::nullopt);
    if (on) showMessage(window ? tr("Click a wall to place the window.") : tr("Click a wall to place the door."));
}

void PlanWorkspace::addOpeningAt(int wall, double offset) {
    const auto& room = planRoom(session_);
    const auto kind = canvas_->addOpeningMode();
    if (!room || !kind) return;
    armOpening(*kind, false);
    project::RoomOpening o = defaultOpening(*room, *kind, wall, offset);
    OpeningDialog dialog(o, *room, this);
    if (dialog.exec() != QDialog::Accepted) return;
    const auto r = applyAddOpening(session_, dialog.opening());
    showMessage(r ? QString() : tr("Opening refused: %1").arg(engineText(r.error().message)));
    if (r) canvas_->setSelectedOpening(dialog.opening().id);
    syncOpeningButtons();
}

void PlanWorkspace::editOpening(const QString& id) {
    const auto& room = planRoom(session_);
    if (!room) return;
    const auto it = std::find_if(room->openings.begin(), room->openings.end(),
                                 [&](const auto& o) { return o.id == id.toStdString(); });
    if (it == room->openings.end()) return;
    OpeningDialog dialog(*it, *room, this);
    if (dialog.exec() != QDialog::Accepted) return;
    const auto r = applyReplaceOpening(session_, dialog.opening());
    showMessage(r ? QString() : tr("Opening refused: %1").arg(engineText(r.error().message)));
}

void PlanWorkspace::editRoomDialog() {
    RoomDialog dialog(planRoom(session_), this);
    if (dialog.exec() != QDialog::Accepted) return;
    const auto r = applyRoomSettings(session_, dialog.removeRequested() ? std::nullopt
                                                                          : std::optional(dialog.room()));
    showMessage(r ? QString() : tr("Room refused: %1").arg(engineText(r.error().message)));
}

void PlanWorkspace::updateButtons() {
    const std::string& id = session_.selection().itemId;
    const auto& fp = canvas_->footprints();
    rotate_->setEnabled(!id.empty() && std::any_of(fp.begin(), fp.end(),
                                                   [&](const PlanFootprint& f) { return f.itemId == id; }));
}

void PlanWorkspace::showMessage(const QString& text) { message_->setText(text); }

void PlanWorkspace::rotateSelected() {
    const std::string id = session_.selection().itemId;
    if (id.empty()) return;
    const auto r = applyPlanRotate(session_, id);
    showMessage(r ? QString() : tr("Rotation refused: %1").arg(engineText(r.error().message)));
}

void PlanWorkspace::exportSvg() {
    if (stale_) refresh();
    if (canvas_->footprints().empty()) {
        QMessageBox::information(this, tr("Export plan"), tr("There are no generated items to export."));
        return;
    }
    QString base = QString::fromStdString(session_.filePath().stem().string());
    if (base.isEmpty()) base = tr("plan");
    const QString path = QFileDialog::getSaveFileName(this, tr("Export plan as SVG"), exportPath(QString::fromStdString(session_.filePath().string()), base + QStringLiteral("-plan.svg")),
                                                      tr("SVG drawing (*.svg)"));
    if (path.isEmpty()) return;
    const QString title = QString::fromStdString(session_.project().metadata.name);
    if (!canvas_->exportSvg(path, title.isEmpty() ? tr("Plan") : title))
        QMessageBox::warning(this, tr("Export plan"), tr("Could not write %1.").arg(QDir::toNativeSeparators(path)));
}

} // namespace fos::app::gui
