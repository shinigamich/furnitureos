// SPDX-License-Identifier: AGPL-3.0-only
#include "projection_controller.hpp"

#include "fos/app/session.hpp"
#include "projection_canvas.hpp"

#include <QApplication>
#include <QCoreApplication>
#include <QMessageBox>

#include <algorithm>
#include <cmath>

namespace fos::app::gui {
namespace {

/// Tool options remembered for the whole application session (every project tab).
FillOptions& sessionFillOptions() {
    static FillOptions options;
    return options;
}
int& sessionArrayCount() {
    static int count = 3;
    return count;
}

} // namespace

bool isPointTool(ProjectionTool tool) noexcept {
    switch (tool) {
    case ProjectionTool::Select:
    case ProjectionTool::Fill: return false;
    case ProjectionTool::DrawPanel:
    case ProjectionTool::Mirror:
    case ProjectionTool::Scale:
    case ProjectionTool::Stretch:
    case ProjectionTool::Move:
    case ProjectionTool::Copy:
    case ProjectionTool::ArrayBetween: return true;
    }
    return false;
}

void ProjectionCamera::set(double scale, geometry::Vec3 centre) {
    scale = std::clamp(std::isfinite(scale) ? scale : scale_, kMinScale, kMaxScale);
    if (!std::isfinite(centre.x) || !std::isfinite(centre.y) || !std::isfinite(centre.z)) centre = centre_;
    if (scale == scale_ && centre.x == centre_.x && centre.y == centre_.y && centre.z == centre_.z) return;
    scale_ = scale;
    centre_ = centre;
    emit changed();
}

QString projectionViewName(ProjectionView view) {
    switch (view) {
    case ProjectionView::Front: return QCoreApplication::translate("fos::app::gui::ProjectionWorkspace", "Front");
    case ProjectionView::Back: return QCoreApplication::translate("fos::app::gui::ProjectionWorkspace", "Back");
    case ProjectionView::Left: return QCoreApplication::translate("fos::app::gui::ProjectionWorkspace", "Left");
    case ProjectionView::Right: return QCoreApplication::translate("fos::app::gui::ProjectionWorkspace", "Right");
    case ProjectionView::Top: return QCoreApplication::translate("fos::app::gui::ProjectionWorkspace", "Top");
    case ProjectionView::Bottom: return QCoreApplication::translate("fos::app::gui::ProjectionWorkspace", "Bottom");
    }
    return {};
}

ProjectionController::ProjectionController(Session& session, QObject* parent)
    : QObject(parent), session_(session), camera_(this) {
    connect(&camera_, &ProjectionCamera::changed, this, &ProjectionController::changed);
    connect(&session_, &Session::selectionChanged, this, [this] {
        if (edge_) {
            const auto items = session_.selection().allItems();
            if (std::find(items.begin(), items.end(), edge_->itemId) == items.end()) edge_.reset();
        }
        emit changed();
    });
    connect(&session_, &Session::documentReplaced, this, [this] { edge_.reset(); });
}

void ProjectionController::setTool(ProjectionTool tool) {
    if (tool_ == tool) return;
    tool_ = tool;
    emit toolChanged();
    emit changed();
}

void ProjectionController::setSelectedEdge(std::optional<ProjectionEdgeKey> edge) {
    edge_ = std::move(edge);
    emit changed();
}

SnapSettings ProjectionController::snapSettings(double pixelsPerMm) const {
    SnapSettings s;
    s.tolerance = snapping_ ? ProjectionCanvas::kSnapPixels / std::max(pixelsPerMm, 1e-6) : 0.0;
    s.grid = snapping_ ? grid_ : 0.0;
    return s;
}

void ProjectionController::setSnapping(bool on) {
    snapping_ = on;
    emit changed();
}

void ProjectionController::setGrid(double mm) {
    grid_ = std::max(0.0, mm);
    emit changed();
}

void ProjectionController::setShowHidden(bool on) {
    showHidden_ = on;
    emit changed();
}

void ProjectionController::setColouring(ProjectionColouring colouring) {
    colouring_ = colouring;
    emit changed();
}

void ProjectionController::setOsnapEnabled(bool on) {
    if (osnap_ == on) return;
    osnap_ = on;
    emit osnapChanged();
    emit message(on ? tr("Object snap on (F3)") : tr("Object snap off (F3)"), false);
    emit changed();
}

void ProjectionController::setOsnapModes(OsnapModes modes) {
    if (osnapModes_.bits == modes.bits) return;
    osnapModes_ = modes;
    emit osnapChanged();
    emit changed();
}

double ProjectionController::osnapTolerance(double pixelsPerMm) const {
    return kOsnapPixels / std::max(pixelsPerMm, 1e-6);
}

FillOptions ProjectionController::fillOptions() const { return sessionFillOptions(); }

void ProjectionController::setFillOptions(const FillOptions& options) {
    sessionFillOptions() = options;
    emit changed();
}

int ProjectionController::arrayCount() const { return sessionArrayCount(); }

void ProjectionController::setArrayCount(int count) { sessionArrayCount() = std::clamp(count, 1, 500); }

void ProjectionController::setHint(const QString& text, bool error) {
    if (text == hint_ && error == hintError_) return;
    hint_ = text;
    hintError_ = error;
    emit hintChanged(hint_, hintError_);
}

geometry::Rect2 ProjectionController::selectionRect(ProjectionView view) const {
    geometry::Rect2 box;
    if (!session_.resolved()) return box;
    const auto items = selectedItems();
    for (const auto& part : projectParts(session_, view).parts)
        if (std::find(items.begin(), items.end(), part.itemId) != items.end()) box.expand(part.rect);
    return box;
}

bool ProjectionController::rotateSelection(ProjectionView view, int quarterTurns) {
    const auto items = selectedItems();
    const auto* r = session_.resolved();
    if (items.empty() || !r) {
        emit message(tr("Select the items to rotate first."), false);
        return false;
    }
    const geometry::Rect2 box = selectionRect(view);
    if (box.empty()) return false;
    return run(tr("Rotate"), rotateInViewCommand(session_.project(), *r, view, items, box.center(), quarterTurns));
}

bool ProjectionController::alignSelection(ProjectionView view, ViewAlign edge) {
    const auto items = selectedItems();
    const auto* r = session_.resolved();
    if (items.size() < 2 || !r) {
        emit message(tr("Select at least two items: the first selected one stays, the others are aligned to it."),
                     false);
        return false;
    }
    return run(tr("Align"), alignInViewCommand(session_.project(), *r, view, items, edge));
}

bool ProjectionController::distributeSelection(ProjectionView view, bool alongU) {
    const auto items = selectedItems();
    const auto* r = session_.resolved();
    if (items.size() < 3 || !r) {
        emit message(tr("Select at least three items to distribute (the outer ones stay)."), false);
        return false;
    }
    return run(tr("Distribute"), distributeInViewCommand(session_.project(), *r, view, items, alongU));
}

bool ProjectionController::arraySelection(ProjectionView view, int count, geometry::Vec2 step) {
    const auto items = selectedItems();
    if (items.empty()) {
        emit message(tr("Select the items to array first."), false);
        return false;
    }
    setArrayCount(count);
    return runCopy(tr("Array"), arrayInViewCommand(session_.project(), view, items, count, step), true);
}

bool ProjectionController::arraySelectionBetween(ProjectionView view, geometry::Vec2 total, int count) {
    const auto items = selectedItems();
    if (items.empty()) {
        emit message(tr("Select the items to array first."), false);
        return false;
    }
    setArrayCount(count);
    return runCopy(tr("Array"), arrayBetweenCommand(session_.project(), view, items, total, count), true);
}

std::string ProjectionController::newPanelMaterial() const {
    if (materialProvider_) {
        std::string id = materialProvider_();
        if (!id.empty()) return id;
    }
    if (const auto* r = session_.resolved(); r && !r->model.materials.empty()) return r->model.materials.front().id.str();
    return {};
}

void ProjectionController::showContextMenu(QWidget* parent, const QPoint& global, const std::string& partId) {
    if (contextMenu_) contextMenu_(parent, global, partId);
}

std::vector<std::string> ProjectionController::selectedItems() const { return session_.selection().allItems(); }

bool ProjectionController::run(const QString& what, const core::Result<project::Command>& command) {
    const bool converts = command && command.value().label.key == kConvertAndResizeLabel;
    if (converts && !convertConfirmed_) {
        const auto& args = command.value().label.args;
        const QString text =
            tr("“%1” is made by cabinet “%2”. To change it on its own, the cabinet is converted to free panels "
               "with the same sizes, edge bands and machining; its template parameters are no longer available "
               "(Undo brings them back). Convert and change the part?")
                .arg(QString::fromStdString(args.size() > 1 ? args[1] : std::string{}),
                     QString::fromStdString(args.empty() ? std::string{} : args[0]));
        bool ok = false;
        if (confirmConvert_) {
            ok = confirmConvert_(text);
        } else {
            QMessageBox box(QMessageBox::Question, tr("Convert to panels"), text, QMessageBox::Yes | QMessageBox::No,
                            QApplication::activeWindow());
            box.setObjectName(QStringLiteral("projectionConvertOffer"));
            box.setInformativeText(tr("You are asked once; later edits of cabinet parts convert without asking."));
            box.setDefaultButton(QMessageBox::Yes);
            ok = box.exec() == QMessageBox::Yes;
        }
        if (!ok) {
            emit message(tr("%1 cancelled: the cabinet was not converted.").arg(what), false);
            return false;
        }
        convertConfirmed_ = true;
    }
    const auto r = applyItemsCommand(session_, command);
    if (!r) {
        emit message(tr("%1 refused: %2").arg(what, QString::fromStdString(r.error().message)), true);
        return false;
    }
    if (converts)
        emit message(tr("Cabinet “%1” converted to panels.")
                         .arg(QString::fromStdString(command.value().label.args.empty() ? std::string{}
                                                                                       : command.value().label.args[0])),
                     false);
    else
        emit message(QString(), false);
    return true;
}

bool ProjectionController::runCopy(const QString& what, const core::Result<CopyPlan>& plan, bool selectCopies) {
    if (!plan) {
        emit message(tr("%1 refused: %2").arg(what, QString::fromStdString(plan.error().message)), true);
        return false;
    }
    if (!selectCopies) return run(what, plan.value().command);
    const auto r = applyCopyPlan(session_, plan);
    if (!r) {
        emit message(tr("%1 refused: %2").arg(what, QString::fromStdString(r.error().message)), true);
        return false;
    }
    if (!plan.value().notReflected.empty())
        emit message(tr("%1: %2 copy(ies) placed mirrored without reflecting their content (cabinets, shaped or "
                        "rotated panels).")
                         .arg(what)
                         .arg(plan.value().notReflected.size()),
                     false);
    else
        emit message(QString(), false);
    return true;
}

bool ProjectionController::moveSelection(ProjectionView view, geometry::Vec2 delta, bool copy) {
    const auto items = selectedItems();
    if (items.empty()) return false;
    return runCopy(copy ? tr("Copy") : tr("Move"), moveInViewCommand(session_.project(), items, view, delta, copy), copy);
}

bool ProjectionController::deleteSelection() {
    const auto items = selectedItems();
    if (items.empty()) {
        emit message(tr("Select the parts to delete first."), false);
        return false;
    }
    const auto r = deleteSelectedItems(session_);
    if (!r) {
        emit message(tr("Delete refused: %1").arg(QString::fromStdString(r.error().message)), true);
        return false;
    }
    edge_.reset();
    emit message(QString(), false);
    return true;
}

bool ProjectionController::fit(const std::vector<ProjectionCanvas*>& canvases) {
    if (!session_.resolved()) return false;
    // Model box from two views: Front gives X and Z, Top gives X and Y.
    const Projection front = projectParts(session_, ProjectionView::Front);
    const Projection top = projectParts(session_, ProjectionView::Top);
    if (front.bounds.empty() || top.bounds.empty()) return false;
    geometry::Aabb box;
    box.expand(geometry::Vec3{front.bounds.min.x, top.bounds.min.y, front.bounds.min.y});
    box.expand(geometry::Vec3{front.bounds.max.x, top.bounds.max.y, front.bounds.max.y});
    double scale = ProjectionCamera::kMaxScale;
    bool any = false;
    for (const ProjectionCanvas* c : canvases) {
        if (!c || c->width() <= 0 || c->height() <= 0) continue;
        const geometry::Rect2 r = viewRect(c->view(), box);
        constexpr double margin = 56; // px: room for the overall dimensions
        const double w = std::max(r.width(), 1.0), h = std::max(r.height(), 1.0);
        const double s = std::min((c->width() - 2 * margin) / w, (c->height() - 2 * margin) / h);
        scale = std::min(scale, std::max(s, ProjectionCamera::kMinScale));
        any = true;
    }
    if (any) camera_.set(scale, box.center());
    return any;
}

} // namespace fos::app::gui
