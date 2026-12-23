// SPDX-License-Identifier: AGPL-3.0-only
#include "projection_controller.hpp"

#include "fos/app/session.hpp"
#include "projection_canvas.hpp"

#include <QApplication>
#include <QCoreApplication>
#include <QMessageBox>

#include <algorithm>
#include <cmath>
#include <memory>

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
ProjectionToolValues& sessionToolValues() {
    static ProjectionToolValues values;
    return values;
}

bool isCabinet(const Session& session, const std::string& itemId) {
    const project::Item* item = session.project().findItem(itemId);
    return item && item->isCabinet();
}

} // namespace

bool isPointTool(ProjectionTool tool) noexcept {
    switch (tool) {
    case ProjectionTool::Select:
    case ProjectionTool::RoundCorner:
    case ProjectionTool::Chamfer:
    case ProjectionTool::CopyMachining:
    case ProjectionTool::Fill: return false;
    case ProjectionTool::DrawPanel:
    case ProjectionTool::Mirror:
    case ProjectionTool::Scale:
    case ProjectionTool::Stretch:
    case ProjectionTool::Move:
    case ProjectionTool::Copy:
    case ProjectionTool::ArrayBetween:
    case ProjectionTool::Notch:
    case ProjectionTool::OpeningRect:
    case ProjectionTool::OpeningCircle:
    case ProjectionTool::Hole:
    case ProjectionTool::HoleRow:
    case ProjectionTool::Groove:
    case ProjectionTool::Pocket:
    case ProjectionTool::Measure: return true;
    }
    return false;
}

bool isRectangleTool(ProjectionTool tool) noexcept {
    return tool == ProjectionTool::DrawPanel || tool == ProjectionTool::Notch || tool == ProjectionTool::OpeningRect ||
           tool == ProjectionTool::Pocket;
}

bool isCornerTool(ProjectionTool tool) noexcept {
    return tool == ProjectionTool::RoundCorner || tool == ProjectionTool::Chamfer;
}

bool isMachiningTool(ProjectionTool tool) noexcept {
    return tool == ProjectionTool::Hole || tool == ProjectionTool::HoleRow || tool == ProjectionTool::Groove ||
           tool == ProjectionTool::Pocket;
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
        const auto items = session_.selection().allItems();
        const auto selected = [&items](const std::string& id) {
            return std::find(items.begin(), items.end(), id) != items.end();
        };
        if (edge_ && !selected(edge_->itemId)) edge_.reset();
        if (feature_ && !selected(feature_->itemId)) feature_.reset();
        emit changed();
    });
    connect(&session_, &Session::projectChanged, this, [this] {
        visible_.reset();
        if (!feature_) return;
        // An undone or edited part may have lost the selected hole or opening.
        const domain::Part* part = session_.findPart(feature_->partId);
        const auto& id = feature_->operationId;
        const bool there =
            part && (feature_->cutout >= 0
                         ? part->shape && static_cast<std::size_t>(feature_->cutout) < part->shape->cutouts.size()
                         : std::any_of(part->operations.begin(), part->operations.end(),
                                       [&id](const domain::Operation& op) { return op.id.str() == id; }));
        if (!there) feature_.reset();
    });
    connect(&session_, &Session::documentReplaced, this, [this] {
        edge_.reset();
        feature_.reset();
    });
}

void ProjectionController::setTool(ProjectionTool tool) {
    if (tool_ == tool) return;
    tool_ = tool;
    if (tool != ProjectionTool::Select) feature_.reset();
    if (isMachiningTool(tool) || tool == ProjectionTool::CopyMachining) showMachining_ = true; // what is placed must be seen
    emit toolChanged();
    emit changed();
}

void ProjectionController::setSelectedEdge(std::optional<ProjectionEdgeKey> edge) {
    edge_ = std::move(edge);
    feature_.reset();
    emit changed();
}

void ProjectionController::setSelectedFeature(std::optional<ProjectionFeatureKey> feature) {
    feature_ = std::move(feature);
    if (feature_) edge_.reset();
    emit changed();
}

// --- hide / isolate ------------------------------------------------------------------------------

bool ProjectionController::partVisible(const std::string& partId) const {
    if (std::binary_search(hidden_.begin(), hidden_.end(), partId)) return false;
    return isolated_.empty() || std::binary_search(isolated_.begin(), isolated_.end(), partId);
}

int ProjectionController::hiddenPartCount() const {
    if ((hidden_.empty() && isolated_.empty()) || !session_.resolved()) return 0;
    int n = 0;
    for (const auto& a : session_.resolved()->model.assemblies)
        for (const auto& p : a.parts) n += partVisible(p.id.str()) ? 0 : 1;
    return n;
}

void ProjectionController::setVisibility(std::vector<std::string> hidden, std::vector<std::string> isolated,
                                         bool deselect) {
    if (hidden == hidden_ && isolated == isolated_) return;
    hidden_ = std::move(hidden);
    isolated_ = std::move(isolated);
    visible_.reset();
    if (deselect && session_.resolved() && !session_.selection().itemId.empty()) {
        // What cannot be seen must not be moved or deleted by the next key.
        const Selection& sel = session_.selection();
        const auto itemVisible = [this](const std::string& id) {
            const auto* a = session_.resolved()->model.findAssembly(domain::AssemblyId(id));
            return !a || a->parts.empty() ||
                   std::any_of(a->parts.begin(), a->parts.end(), [this](const auto& p) { return partVisible(p.id.str()); });
        };
        Selection next = sel;
        std::erase_if(next.partIds, [this](const std::string& id) { return !partVisible(id); });
        std::erase_if(next.extraItemIds, [&](const std::string& id) { return !itemVisible(id); });
        const bool primaryGone = sel.partIds.empty() ? !itemVisible(sel.itemId) : next.partIds.empty();
        if (primaryGone) {
            session_.selectItems(next.extraItemIds);
        } else if (!(next == sel)) {
            session_.setSelection(next);
        }
        if (feature_ && !partVisible(feature_->partId)) feature_.reset();
        if (edge_ && !edge_->partId.empty() && !partVisible(edge_->partId)) edge_.reset();
    }
    emit visibilityChanged();
    emit changed();
}

Projection ProjectionController::visibleProjection(ProjectionView view) const {
    Projection pr = projectParts(session_, view);
    if (hidden_.empty() && isolated_.empty()) return pr;
    std::erase_if(pr.parts, [this](const ProjectedPart& p) { return !partVisible(p.partId); });
    std::erase_if(pr.outlines, [&pr](const ProjectedOutline& o) {
        return std::none_of(pr.parts.begin(), pr.parts.end(), [&o](const ProjectedPart& p) { return p.itemId == o.itemId; });
    });
    pr.bounds = {};
    for (const ProjectedPart& p : pr.parts) pr.bounds.expand(p.rect);
    return pr;
}

const project::Resolved* ProjectionController::visibleResolved() const {
    const project::Resolved* all = session_.resolved();
    if (!all || (hidden_.empty() && isolated_.empty())) return all;
    if (!visible_) {
        visible_ = *all;
        auto& assemblies = visible_->model.assemblies;
        for (auto& a : assemblies) std::erase_if(a.parts, [this](const auto& p) { return !partVisible(p.id.str()); });
        std::erase_if(assemblies, [](const auto& a) { return a.parts.empty(); });
    }
    return &*visible_;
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

void ProjectionController::setShowMachining(bool on) {
    if (showMachining_ == on) return;
    showMachining_ = on;
    if (!on && feature_ && feature_->cutout < 0) feature_.reset();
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

const ProjectionToolValues& ProjectionController::toolValues() const { return sessionToolValues(); }

void ProjectionController::setToolValues(const ProjectionToolValues& values) {
    sessionToolValues() = values;
    emit changed();
}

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
    const bool converts = command && (command.value().label.key == kConvertAndResizeLabel ||
                                      command.value().label.key == kConvertAndEditLabel);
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

bool ProjectionController::editPart(const QString& what, const std::string& itemId, const std::string& partId,
                                    const PanelEdit& edit) {
    const auto* r = session_.resolved();
    if (!r) return false;
    const bool ok = run(what, isCabinet(session_, itemId)
                                  ? convertAndEditCommand(session_.project(), itemId, partId, edit)
                                  : edit(session_.project(), *r, itemId));
    if (!ok) return false;
    Selection sel;
    sel.itemId = session_.itemOfPart(partId);
    if (!sel.itemId.empty()) {
        sel.partIds = {partId};
        if (!(sel == session_.selection())) session_.setSelection(sel);
    }
    return true;
}

namespace {

/// `edit` of `feature` as a PanelEdit; `edited` gets the feature it is applied to. The conversion of a
/// cabinet turns a generated operation into a user operation with an id of its own.
PanelEdit featureEdit(ProjectionView view, const ProjectedMachining& feature, bool convert,
                      const ProjectionController::FeatureEdit& edit, std::shared_ptr<ProjectedMachining> edited) {
    return [feature, view, edit, edited = std::move(edited), convert](
                            const project::Project& prj, const project::Resolved& r,
                            const std::string&) -> core::Result<project::Command> {
        if (!convert) return edit(prj, r, feature);
        const auto same = sameMachining(projectedMachining(prj, r, view), feature);
        if (!same)
            return core::Error{core::ErrorCode::NotFound, "The machining was not found after converting the cabinet.", {}};
        *edited = *same;
        return edit(prj, r, *same);
    };
}

} // namespace

bool ProjectionController::editFeature(const QString& what, ProjectionView view, const ProjectedMachining& feature,
                                       const FeatureEdit& edit) {
    auto edited = std::make_shared<ProjectedMachining>(feature);
    const auto change = featureEdit(view, feature, isCabinet(session_, feature.itemId), edit, edited);
    if (!editPart(what, feature.itemId, feature.partId, change)) return false;
    ProjectionFeatureKey key{session_.itemOfPart(feature.partId), feature.partId, edited->operationId, -1};
    setSelectedFeature(std::move(key));
    return true;
}

bool ProjectionController::addFeature(const QString& what, ProjectionView view, const ProjectedMachining& feature,
                                      const FeaturePlan& plan) {
    const auto id = std::make_shared<std::string>();
    const auto add = [plan, id](const project::Project& prj, const project::Resolved& r,
                                const ProjectedMachining& f) -> core::Result<project::Command> {
        auto made = plan(prj, r, f);
        if (!made) return made.error();
        *id = made.value().userOperationId;
        return std::move(made.value().command);
    };
    const auto change = featureEdit(view, feature, isCabinet(session_, feature.itemId), add,
                                    std::make_shared<ProjectedMachining>());
    if (!editPart(what, feature.itemId, feature.partId, change)) return false;
    if (!session_.resolved()) return true;
    for (const PartMachining& part : projectedMachining(session_.project(), *session_.resolved(), view)) {
        if (part.partId != feature.partId) continue;
        for (const ProjectedMachining& m : part.features)
            if (m.userOperationId == *id) {
                setSelectedFeature(ProjectionFeatureKey{m.itemId, m.partId, m.operationId, -1});
                return true;
            }
    }
    return true;
}

bool ProjectionController::editOpening(const QString& what, const ProjectionFeatureKey& key, const OpeningEdit& edit) {
    const auto index = static_cast<std::size_t>(std::max(0, key.cutout));
    if (!editPart(what, key.itemId, key.partId,
                  [index, edit](const project::Project& prj, const project::Resolved& r, const std::string& id) {
                      return edit(prj, r, ShapeCutout{id, index});
                  }))
        return false;
    setSelectedFeature(ProjectionFeatureKey{session_.itemOfPart(key.partId), key.partId, {}, key.cutout});
    return true;
}

bool ProjectionController::addOpening(const QString& what, const ProjectionFeatureKey& key, const OpeningPlan& plan) {
    const auto added = std::make_shared<std::size_t>(0);
    if (!editOpening(what, key,
                     [plan, added](const project::Project& prj, const project::Resolved& r,
                                   const ShapeCutout& cutout) -> core::Result<project::Command> {
                         auto made = plan(prj, r, cutout);
                         if (!made) return made.error();
                         *added = made.value().index;
                         return std::move(made.value().command);
                     }))
        return false;
    setSelectedFeature(
        ProjectionFeatureKey{session_.itemOfPart(key.partId), key.partId, {}, static_cast<int>(*added)});
    return true;
}

bool ProjectionController::mirrorSelectedFeature(ProjectionView view, ViewMirror mirror) {
    const auto* r = session_.resolved();
    if (!feature_ || !r) {
        emit message(tr("Select a hole, groove, pocket or opening first (tool Select, click it)."), false);
        return false;
    }
    const ProjectionFeatureKey key = *feature_;
    if (key.cutout >= 0)
        return addOpening(tr("Mirror opening"), key,
                          [view, mirror](const project::Project& prj, const project::Resolved& res, const ShapeCutout& c) {
                              return mirrorCutoutCommand(prj, res, view, c, mirror);
                          });
    for (const PartMachining& part : projectedMachining(session_.project(), *r, view)) {
        if (part.partId != key.partId) continue;
        for (const ProjectedMachining& m : part.features)
            if (m.operationId == key.operationId)
                return addFeature(tr("Mirror machining"), view, m,
                                  [view, mirror](const project::Project& prj, const project::Resolved& res,
                                                 const ProjectedMachining& f) {
                                      return mirrorMachiningCommand(prj, res, view, f, mirror);
                                  });
    }
    return false;
}

std::string ProjectionController::selectedPart() const {
    const Selection& sel = session_.selection();
    if (sel.itemId.empty() || !sel.extraItemIds.empty()) return {};
    if (sel.partIds.size() == 1) return sel.partIds.front();
    const project::Item* item = session_.project().findItem(sel.itemId);
    const auto* a = session_.resolved() ? session_.resolved()->model.findAssembly(domain::AssemblyId(sel.itemId)) : nullptr;
    if (sel.partIds.empty() && item && item->panel() && a && a->parts.size() == 1) return a->parts.front().id.str();
    return {};
}

QString ProjectionController::partName(const std::string& partId) const {
    const project::Item* item = session_.project().findItem(session_.itemOfPart(partId));
    if (item && item->panel()) return QString::fromStdString(item->name());
    const domain::Part* part = session_.findPart(partId);
    return part ? QString::fromStdString(part->name) : QString();
}

bool ProjectionController::copyMachining(ProjectionView view, const std::string& sourcePart,
                                         const std::string& targetPart, bool mirrored) {
    const QString what = tr("Copy machining");
    const auto* r = session_.resolved();
    if (!r) return false;
    const auto plan = planMachiningCopy(session_.project(), *r, view, sourcePart, targetPart, mirrored);
    if (!plan || plan.value().operations.empty()) {
        emit message(plan ? tr("“%1” already has all this machining; nothing was copied.").arg(partName(targetPart))
                          : tr("%1 refused: %2").arg(what, QString::fromStdString(plan.error().message)),
                     !plan);
        return false;
    }
    const auto edit = [view, sourcePart, mirrored](const project::Project& prj, const project::Resolved& res,
                                                   const std::string& itemId) {
        return copyMachiningToCommand(prj, res, view, sourcePart, itemId, mirrored);
    };
    if (!editPart(what, session_.itemOfPart(targetPart), targetPart, edit)) return false;
    Selection source;
    source.itemId = session_.itemOfPart(sourcePart);
    source.partIds = {sourcePart};
    session_.setSelection(source);
    const MachiningCopy& made = plan.value();
    QString text = tr("Machining copied from “%1” to “%2”, operations: %3.")
                       .arg(partName(sourcePart), partName(targetPart))
                       .arg(made.operations.size());
    if (made.alreadyThere > 0) text += QLatin1Char(' ') + tr("Already there: %1.").arg(made.alreadyThere);
    emit message(text, false);
    return true;
}

bool ProjectionController::deleteSelectedFeature() {
    if (!feature_ || !session_.resolved()) return false;
    const ProjectionFeatureKey key = *feature_;
    if (key.cutout >= 0) {
        const auto index = static_cast<std::size_t>(key.cutout);
        const bool ok = editPart(tr("Delete opening"), key.itemId, key.partId,
                                 [index](const project::Project& prj, const project::Resolved&, const std::string& id) {
                                     return removeCutoutCommand(prj, ShapeCutout{id, index});
                                 });
        if (ok) setSelectedFeature(std::nullopt);
        return ok;
    }
    for (const PartMachining& part : projectedMachining(session_.project(), *session_.resolved(), ProjectionView::Front)) {
        if (part.partId != key.partId) continue;
        for (const ProjectedMachining& m : part.features) {
            if (m.operationId != key.operationId) continue;
            if (!editFeature(tr("Delete machining"), ProjectionView::Front, m,
                             [](const project::Project& prj, const project::Resolved& r, const ProjectedMachining& f) {
                                 return removeMachiningCommand(prj, r, f);
                             }))
                return false;
            setSelectedFeature(std::nullopt);
            return true;
        }
    }
    setSelectedFeature(std::nullopt);
    return false;
}

bool ProjectionController::resetShape() {
    const auto items = selectedItems();
    if (items.size() != 1) {
        emit message(tr("Select one panel to reset its shape."), false);
        return false;
    }
    if (!run(tr("Reset shape"), resetShapeCommand(session_.project(), items.front()))) return false;
    if (feature_ && feature_->cutout >= 0) setSelectedFeature(std::nullopt);
    return true;
}

bool ProjectionController::moveSelection(ProjectionView view, geometry::Vec2 delta, bool copy) {
    const auto items = selectedItems();
    if (items.empty()) return false;
    return runCopy(copy ? tr("Copy") : tr("Move"), moveInViewCommand(session_.project(), items, view, delta, copy), copy);
}

bool ProjectionController::deleteSelection() {
    if (feature_) return deleteSelectedFeature();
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
    const Projection front = visibleProjection(ProjectionView::Front);
    const Projection top = visibleProjection(ProjectionView::Top);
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
