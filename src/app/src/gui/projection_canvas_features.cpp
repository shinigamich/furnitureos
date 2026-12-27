// SPDX-License-Identifier: AGPL-3.0-only
// Projection view: machining and openings of the parts (cache, picking, moving, typed values) and
// the Shape, Machining and Measure tools (painting: projection_canvas_details.cpp, other tools:
// projection_canvas_tools.cpp).
#include "projection_canvas.hpp"

#include "fos/app/engine_text.hpp"
#include "fos/app/session.hpp"
#include "fos/core/units.hpp"
#include "fos/geometry/contour.hpp"
#include "fos/machining/face.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <utility>

namespace fos::app::gui {
namespace {

using geometry::Vec2;

constexpr double kChord = 0.5;        ///< Tessellation of openings, mm (as the parts' outlines).
constexpr double kEdgeZonePixels = 3; ///< This near an edge line the edge is meant, not a hole beside it.
constexpr double kVisiblePixels = 2;  ///< Smaller machining is not drawn and cannot be picked.

QString mm(double v) { return QString::fromStdString(core::formatLength(v)); }

/// Vertices where the outline really turns (more than 20 degrees), without the points of arcs.
void addCorners(const geometry::Polygon2& poly, std::vector<Vec2>& out) {
    const std::size_t n = poly.vertices.size();
    for (std::size_t i = 0; n >= 3 && i < n; ++i) {
        const Vec2 a = poly.vertices[i] - poly.vertices[(i + n - 1) % n], b = poly.vertices[(i + 1) % n] - poly.vertices[i];
        const double la = geometry::length(a), lb = geometry::length(b);
        if (la < 1e-9 || lb < 1e-9) continue;
        if (geometry::dot(a, b) / (la * lb) < std::cos(20.0 * std::numbers::pi / 180.0)) out.push_back(poly.vertices[i]);
    }
}

core::Error lost(const char* what) { return {core::ErrorCode::NotFound, what, {}}; }

/// The corner of the panel `partId` at `point` in the current project.
core::Result<ShapeCorner> cornerNow(const project::Project& project, const project::Resolved& resolved,
                                    ProjectionView view, const std::string& partId, Vec2 point) {
    Projection pr = projectParts(project, resolved, view);
    std::erase_if(pr.parts, [&partId](const ProjectedPart& p) { return p.partId != partId; });
    const auto corner = cornerAt(resolved, pr, point, 0.01);
    if (!corner) return lost("The corner no longer exists.");
    return *corner;
}

} // namespace

double ProjectionMeasure::distance() const noexcept { return std::hypot(du(), dv()); }

double ProjectionMeasure::angle() const noexcept {
    const double a = std::atan2(dv(), du()) * 180.0 / std::numbers::pi;
    return a < -1e-9 ? a + 360.0 : std::fabs(a);
}

// --- cache ----------------------------------------------------------------------------------------

void ProjectionCanvas::updateDetails() const {
    const Projection& pr = projection(); // marks the details stale when it is computed again
    if (!detailsStale_) return;
    detailsStale_ = false;
    ++detailComputations_;
    machining_.clear();
    machiningOfPart_.clear();
    openings_.clear();
    centres_.clear();
    corners_.clear();
    const project::Resolved* r = controller_.visibleResolved();
    if (!r) return;
    machining_ = projectedMachining(controller_.session().project(), *r, view_);
    for (std::size_t i = 0; i < machining_.size(); ++i) {
        machiningOfPart_[machining_[i].partId] = i;
        for (const ProjectedMachining& m : machining_[i].features)
            if (!m.side && m.kind != MachiningKind::Groove) centres_.push_back(m.centre);
    }
    for (const auto& a : r->model.assemblies)
        for (const domain::Part& part : a.parts) {
            if (!part.shape || part.bend) continue;
            const ProjectedPart* seen = pr.findPart(part.id.str());
            if (!seen || seen->aspect != drawings::PanelAspect::FaceOn) continue;
            addCorners(seen->contour, corners_);
            const geometry::Transform world = a.placement * part.placement;
            for (std::size_t k = 0; k < part.shape->cutouts.size(); ++k) {
                ProjectedOpening o{seen->itemId, seen->partId, static_cast<int>(k), {}, {}};
                for (const Vec2 v : geometry::tessellate(part.shape->cutouts[k], kChord).vertices) {
                    o.polygon.vertices.push_back(fos::app::toView(view_, world.applyPoint({v.x, v.y, 0})));
                    o.rect.expand(o.polygon.vertices.back());
                }
                addCorners(o.polygon, corners_);
                centres_.push_back(o.rect.center());
                openings_.push_back(std::move(o));
            }
        }
}

const std::vector<PartMachining>& ProjectionCanvas::machining() const {
    static const std::vector<PartMachining> kNone;
    if (!controller_.showMachining()) return kNone;
    updateDetails();
    return machining_;
}

const std::vector<ProjectedOpening>& ProjectionCanvas::openings() const {
    updateDetails();
    return openings_;
}

const std::vector<Vec2>& ProjectionCanvas::detailPoints(bool centres) const {
    updateDetails();
    return centres ? centres_ : corners_;
}

std::optional<ProjectedMachining> ProjectionCanvas::findMachining(const ProjectionFeatureKey& key) const {
    if (key.cutout >= 0 || machining().empty()) return std::nullopt;
    const auto it = machiningOfPart_.find(key.partId);
    if (it == machiningOfPart_.end()) return std::nullopt;
    for (const ProjectedMachining& m : machining_[it->second].features)
        if (m.operationId == key.operationId) return m;
    return std::nullopt;
}

const ProjectedOpening* ProjectionCanvas::findOpening(const ProjectionFeatureKey& key) const {
    for (const ProjectedOpening& o : openings())
        if (o.partId == key.partId && o.index == key.cutout) return &o;
    return nullptr;
}

std::optional<ProjectedMachining> ProjectionCanvas::selectedMachining() const {
    const auto& key = controller_.selectedFeature();
    return key ? findMachining(*key) : std::nullopt;
}

const ProjectedOpening* ProjectionCanvas::selectedOpening() const {
    const auto& key = controller_.selectedFeature();
    return key && key->cutout >= 0 ? findOpening(*key) : nullptr;
}

std::optional<Vec2> ProjectionCanvas::hoveredCorner() const {
    return corner_ ? std::optional<Vec2>(corner_->point) : std::nullopt;
}

// --- picking --------------------------------------------------------------------------------------

std::optional<ProjectionFeatureKey> ProjectionCanvas::featureAt(QPointF pixel, const ProjectionHit& hit) const {
    if (hit.partId.empty()) return std::nullopt;
    const Vec2 at = toView(pixel);
    const double s = std::max(pixelsPerMm(), 1e-6);
    for (const auto& e : {hit.edge, hit.edge2})
        if (e && std::fabs((isVertical(e->side) ? at.x : at.y) - e->position) * s <= kEdgeZonePixels) return std::nullopt;
    if (!machining().empty())
        if (const auto it = machiningOfPart_.find(hit.partId); it != machiningOfPart_.end()) {
            const PartMachining& part = machining_[it->second];
            const ProjectedMachining* m = machiningAt(part, at, 1.0 / s);
            if (!m && !hit.edge) m = machiningAt(part, at, kEdgeZonePixels / s);
            if (m && std::max(m->rect.width(), m->rect.height()) * s >= kVisiblePixels)
                return ProjectionFeatureKey{hit.itemId, hit.partId, m->operationId, -1};
        }
    for (const ProjectedOpening& o : openings())
        if (o.partId == hit.partId && o.rect.contains(at) &&
            geometry::locatePoint(o.polygon, at) != geometry::PointLocation::Outside)
            return ProjectionFeatureKey{hit.itemId, hit.partId, {}, o.index};
    return std::nullopt;
}

std::optional<ProjectionCanvas::Target> ProjectionCanvas::targetAt(Vec2 point) const {
    const ProjectionHit hit = hitAt(toScreen(point));
    const ProjectedPart* part = hit.partId.empty() ? nullptr : projection().findPart(hit.partId);
    if (!part) return std::nullopt;
    return Target{part->itemId, part->partId, part->rect, part->aspect};
}

std::optional<ProjectionCanvas::Target> ProjectionCanvas::targetOf(const geometry::Rect2& rect) const {
    const auto& parts = projection().parts;
    const auto fits = [&rect](const ProjectedPart& p) {
        return p.aspect == drawings::PanelAspect::FaceOn &&
               std::min(p.rect.max.x, rect.max.x) - std::max(p.rect.min.x, rect.min.x) > 1e-6 &&
               std::min(p.rect.max.y, rect.max.y) - std::max(p.rect.min.y, rect.min.y) > 1e-6;
    };
    const auto make = [](const ProjectedPart& p) { return Target{p.itemId, p.partId, p.rect, p.aspect}; };
    // The selected panel, else the one nearest to the viewer.
    for (auto it = parts.rbegin(); it != parts.rend(); ++it)
        if (isSelected(*it) && fits(*it)) return make(*it);
    for (auto it = parts.rbegin(); it != parts.rend(); ++it)
        if (fits(*it)) return make(*it);
    return std::nullopt;
}

std::optional<ProjectionCanvas::CornerTarget> ProjectionCanvas::cornerTargetAt(Vec2 point) const {
    const project::Resolved* r = controller_.visibleResolved();
    if (!r) return std::nullopt;
    const double tol = ProjectionController::kOsnapPixels / std::max(pixelsPerMm(), 1e-6);
    const auto cornerOf = [&](const ProjectedPart& p) -> std::optional<CornerTarget> {
        if (p.aspect != drawings::PanelAspect::FaceOn || !p.axisAligned || !p.rect.inflated(tol).contains(point))
            return std::nullopt;
        if (!p.cabinetPart) {
            Projection one;
            one.view = view_;
            one.parts.push_back(p);
            if (const auto c = cornerAt(*r, one, point, tol)) return CornerTarget{p.itemId, p.partId, c->point};
            return std::nullopt;
        }
        // A cabinet part becomes a panel when its corner is changed (ProjectionController::editPart).
        std::vector<Vec2> corners;
        if (!p.contour.empty()) addCorners(p.contour, corners);
        else corners = {p.rect.min, {p.rect.max.x, p.rect.min.y}, p.rect.max, {p.rect.min.x, p.rect.max.y}};
        std::optional<CornerTarget> best;
        double bestDistance = tol;
        for (const Vec2 c : corners)
            if (const double d = geometry::length(c - point); d <= bestDistance) {
                bestDistance = d;
                best = CornerTarget{p.itemId, p.partId, c};
            }
        return best;
    };
    const auto& parts = projection().parts;
    for (auto it = parts.rbegin(); it != parts.rend(); ++it)
        if (isSelected(*it))
            if (auto c = cornerOf(*it)) return c;
    for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
        if (auto c = cornerOf(*it)) return c;
        const geometry::Rect2 inside = it->rect.inflated(-tol);
        if (!inside.empty() && inside.contains(point)) return std::nullopt; // covers everything behind it
    }
    return std::nullopt;
}

Vec2 ProjectionCanvas::holePoint(const Target& target, Vec2 point) const {
    if (!controller_.toolValues().hole.centreInThickness) return point;
    if (target.aspect == drawings::PanelAspect::EdgeOnVertical) point.x = target.rect.center().x;
    if (target.aspect == drawings::PanelAspect::EdgeOnHorizontal) point.y = target.rect.center().y;
    return point;
}

Vec2 ProjectionCanvas::straightened(Vec2 point) const {
    if (picks_.empty()) return point;
    const Vec2 d = point - picks_.front();
    if (std::fabs(d.x) >= std::fabs(d.y)) return {point.x, picks_.front().y};
    return {picks_.front().x, point.y};
}

void ProjectionCanvas::updateToolHover(QPointF pixel) {
    const ProjectionTool t = tool();
    const Vec2 raw = toView(pixel);
    if (isCornerTool(t)) {
        if (!entryOpen_) corner_ = cornerTargetAt(raw);
    } else if (t == ProjectionTool::CopyMachining) {
        updateCopyTarget(raw);
    } else if (isMachiningTool(t)) {
        if (picks_.empty()) target_ = targetAt(raw);
    } else if (t == ProjectionTool::OpeningCircle && picks_.size() == 1 && entryOpen_) {
        // The circle follows the cursor once it has left the centre; until then the last size shows.
        const double d = geometry::length(toolPoint_ - picks_.front());
        if (d * pixelsPerMm() > ProjectionController::kOsnapPixels) {
            circleDiameter_ = controller_.snapping() ? std::round(2 * d) : 2 * d;
            fields_.setLive(0, circleDiameter_);
        }
    }
}

// --- selecting, moving and editing features -------------------------------------------------------

void ProjectionCanvas::selectFeature(const ProjectionHit& hit, const ProjectionFeatureKey& key) {
    ProjectionHit part = hit;
    part.kind = HitKind::Part;
    part.edge.reset();
    part.edge2.reset();
    selectFromHit(part, false);
    controller_.setSelectedFeature(key);
}

Vec2 ProjectionCanvas::allowedDelta(const ProjectedMachining& f, Vec2 delta) const {
    const project::Resolved* r = controller_.session().resolved();
    const domain::Assembly* a = r ? r->model.findAssembly(domain::AssemblyId(f.itemId)) : nullptr;
    const domain::Part* part = a ? a->findPart(domain::PartId(f.partId)) : nullptr;
    if (!part) return delta;
    const geometry::Transform world = a->placement * part->placement;
    const auto drop = [&delta](Vec2 axis) {
        if (std::fabs(axis.x) > 0.5) delta.x = 0;
        if (std::fabs(axis.y) > 0.5) delta.y = 0;
    };
    // Never along the tool; an edge hole in the middle of the board stays there while the option is on.
    drop(fos::app::toView(view_, world.applyVector(machining::faceFrame(*part, f.face).toolDir)));
    if (f.kind == MachiningKind::Hole && machining::isEdgeFace(f.face) && !f.side &&
        controller_.toolValues().hole.centreInThickness) {
        const Vec2 across = fos::app::toView(view_, world.applyVector({0, 0, 1}));
        const Vec2 middle = fos::app::toView(
            view_, world.applyPoint({part->length / 2, part->width / 2, part->thickness / 2}));
        if (std::fabs(geometry::dot(f.centre - middle, across)) < 1e-6) drop(across);
    }
    return delta;
}

void ProjectionCanvas::beginFeatureDrag(const ProjectedMachining& feature) {
    dragFeature_ = feature;
    openFeatureMoveEntry();
}

void ProjectionCanvas::beginOpeningDrag(const ProjectedOpening& opening) {
    dragOpening_ = opening;
    openFeatureMoveEntry();
}

void ProjectionCanvas::openFeatureMoveEntry() {
    featureDelta_ = {};
    moveStart_ = toView(pressPos_);
    drag_ = Drag::Feature;
    setCursor(Qt::ClosedHandCursor);
    openEntry(tr("Move"), {{tr("→"), ValueKind::Length, 0.0, {}}, {tr("↑"), ValueKind::Length, 0.0, {}}},
              [this](const std::vector<std::optional<double>>& typed) {
                  Vec2 d = featureDelta_;
                  if (typed.size() == 2 && (typed[0] || typed[1])) d = {typed[0].value_or(d.x), typed[1].value_or(d.y)};
                  finishFeatureDrag(d);
              });
}

void ProjectionCanvas::updateFeatureDrag(QPointF pixel, bool noSnap) {
    if (!dragFeature_ && !dragOpening_) return;
    if (dragOpening_) {
        // A round opening snaps by its centre, any other one by its lower left corner.
        const auto* r = controller_.session().resolved();
        const auto now = r ? cutoutOffsets(controller_.session().project(), *r, view_, dragOpening_->partId,
                                           static_cast<std::size_t>(dragOpening_->index))
                           : core::Result<CutoutOffsets>(lost("The opening no longer exists."));
        const Vec2 anchor = now && now.value().form == CutoutForm::Circle ? now.value().rect.center() : dragOpening_->rect.min;
        featureDelta_ = snapPoint(anchor + (toView(pixel) - moveStart_), noSnap) - anchor;
    } else {
        const Vec2 raw = dragFeature_->centre + (toView(pixel) - moveStart_);
        featureDelta_ = allowedDelta(*dragFeature_, snapPoint(raw, noSnap) - dragFeature_->centre);
    }
    caption_ = featureCopy_ ? tr("Copy") : tr("Move");
    fields_.setLive(0, featureDelta_.x);
    fields_.setLive(1, featureDelta_.y);
    entryAnchor_ = pixel;
    update();
}

void ProjectionCanvas::finishFeatureDrag(Vec2 delta) {
    if (!dragFeature_ && !dragOpening_) return;
    const auto dragged = std::exchange(dragFeature_, std::nullopt);
    const auto opening = std::exchange(dragOpening_, std::nullopt);
    const bool copy = std::exchange(featureCopy_, false);
    drag_ = Drag::None;
    if (entryOpen_) closeEntry();
    update();
    if (geometry::length(delta) < 1e-9) return;
    if (opening) {
        const ProjectionFeatureKey key{opening->itemId, opening->partId, {}, opening->index};
        if (copy)
            controller_.addOpening(tr("Copy opening"), key,
                                   [view = view_, delta](const project::Project& prj, const project::Resolved& r,
                                                         const ShapeCutout& c) {
                                       return copyCutoutCommand(prj, r, view, c, delta);
                                   });
        else
            controller_.editOpening(tr("Move opening"), key,
                                    [view = view_, delta](const project::Project& prj, const project::Resolved& r,
                                                          const ShapeCutout& c) {
                                        return moveCutoutCommand(prj, r, view, c, delta);
                                    });
        return;
    }
    const ProjectedMachining& feature = *dragged;
    if (copy) {
        controller_.addFeature(tr("Copy machining"), view_, feature,
                               [view = view_, delta](const project::Project& prj, const project::Resolved& r,
                                                     const ProjectedMachining& f) {
                                   return copyMachiningCommand(prj, r, view, f, delta);
                               });
        return;
    }
    controller_.editFeature(tr("Move machining"), view_, feature,
                            [view = view_, delta](const project::Project& prj, const project::Resolved& r,
                                                  const ProjectedMachining& f) {
                                return moveMachiningCommand(prj, r, view, f, delta);
                            });
}

void ProjectionCanvas::nudgeFeature(Vec2 delta) {
    const auto& key = controller_.selectedFeature();
    if (key && key->cutout >= 0) {
        controller_.editOpening(tr("Move opening"), ProjectionFeatureKey(*key),
                                [view = view_, delta](const project::Project& prj, const project::Resolved& r,
                                                      const ShapeCutout& c) {
                                    return moveCutoutCommand(prj, r, view, c, delta);
                                });
        return;
    }
    const auto m = selectedMachining();
    if (!m) return;
    controller_.editFeature(tr("Move machining"), view_, *m,
                            [view = view_, delta](const project::Project& prj, const project::Resolved& r,
                                                  const ProjectedMachining& f) {
                                return moveMachiningCommand(prj, r, view, f, delta);
                            });
}

void ProjectionCanvas::openFeatureEntry(const ProjectedMachining& feature) {
    const double depth = feature.through ? 0.0 : feature.depth;
    const QString depthLabel = tr("Depth (0 = through)");
    std::vector<ValueField> fields;
    QString caption;
    bool row = false;
    switch (feature.kind) {
    case MachiningKind::Hole: {
        caption = tr("Hole");
        fields = {{tr("Ø"), ValueKind::Length, feature.diameter, {}}, {depthLabel, ValueKind::Length, depth, {}}};
        const project::Item* item = controller_.session().project().findItem(feature.itemId);
        if (feature.rowIndex >= 0 && item && item->panel())
            for (const auto& op : item->panel()->operations)
                if (const auto* h = std::get_if<project::HoleRow>(&op.shape); h && op.id == feature.userOperationId) {
                    row = true;
                    caption = tr("Hole row");
                    fields.push_back({tr("Pitch"), ValueKind::Length, h->pitch, {}});
                    fields.push_back({tr("Count"), ValueKind::Count, double(h->count), {}});
                }
        break;
    }
    case MachiningKind::Groove:
        caption = tr("Groove");
        fields = {{tr("Width"), ValueKind::Length, feature.width, {}}, {tr("Depth"), ValueKind::Length, depth, {}}};
        break;
    case MachiningKind::Pocket:
        caption = tr("Pocket");
        fields = {{depthLabel, ValueKind::Length, depth, {}}, {tr("Corner radius"), ValueKind::Length, 0.0, {}}};
        if (const project::Item* item = controller_.session().project().findItem(feature.itemId); item && item->panel())
            for (const auto& op : item->panel()->operations)
                if (const auto* k = std::get_if<project::RectPocket>(&op.shape); k && op.id == feature.userOperationId)
                    fields[1].live = k->cornerRadius;
        break;
    }
    openEntry(caption, std::move(fields), [this, feature, row](const std::vector<std::optional<double>>& typed) {
        const auto at = [&typed](std::size_t i) { return i < typed.size() ? typed[i] : std::optional<double>{}; };
        MachiningValues v;
        std::optional<double> depthTyped;
        if (feature.kind == MachiningKind::Hole) v.diameter = at(0), depthTyped = at(1);
        else if (feature.kind == MachiningKind::Groove) v.width = at(0), v.depth = at(1);
        else depthTyped = at(0), v.cornerRadius = at(1);
        if (depthTyped) {
            v.through = *depthTyped == 0.0;
            if (*depthTyped != 0.0) v.depth = depthTyped;
        }
        if (row) {
            v.pitch = at(2);
            if (const auto n = at(3)) {
                if (*n < 1 || *n > project::kMaxHoleRowCount || std::fabs(*n - std::round(*n)) > 1e-9) {
                    controller_.report(tr("Change machining refused: the number of holes must be a whole number from 1 "
                                          "to %1.")
                                           .arg(project::kMaxHoleRowCount),
                                       true);
                    return;
                }
                v.count = static_cast<int>(std::lround(*n));
            }
        }
        if (std::none_of(typed.begin(), typed.end(), [](const auto& t) { return t.has_value(); })) return;
        controller_.editFeature(tr("Change machining"), view_, feature,
                                [v](const project::Project& prj, const project::Resolved& r, const ProjectedMachining& f) {
                                    return setMachiningCommand(prj, r, f, v);
                                });
    });
}

void ProjectionCanvas::openOpeningEntry(const ProjectionFeatureKey& key) {
    const auto* r = controller_.session().resolved();
    if (!r || key.cutout < 0) return;
    const auto now = cutoutOffsets(controller_.session().project(), *r, view_, key.partId,
                                   static_cast<std::size_t>(key.cutout));
    if (!now) {
        controller_.report(engineText(now.error().message), true);
        return;
    }
    const CutoutOffsets& o = now.value();
    if (o.form == CutoutForm::Other) {
        controller_.report(tr("This opening has a free outline: it can be moved, but it has no size to type."));
        return;
    }
    const bool circle = o.form == CutoutForm::Circle;
    std::vector<ValueField> fields;
    if (circle)
        fields = {{tr("Ø"), ValueKind::Length, o.rect.width(), {}}};
    else
        fields = {{tr("Width"), ValueKind::Length, o.rect.width(), {}},
                  {tr("Height"), ValueKind::Length, o.rect.height(), {}},
                  {tr("Corner radius"), ValueKind::Length, o.cornerRadius, {}}};
    openEntry(tr("Opening"), std::move(fields), [this, key, circle](const std::vector<std::optional<double>>& typed) {
        const auto at = [&typed](std::size_t i) { return i < typed.size() ? typed[i] : std::optional<double>{}; };
        CutoutSize size;
        if (circle) size.diameter = at(0);
        else size.width = at(0), size.height = at(1), size.cornerRadius = at(2);
        if (std::none_of(typed.begin(), typed.end(), [](const auto& t) { return t.has_value(); })) return;
        controller_.editOpening(tr("Change opening"), key,
                                [view = view_, size](const project::Project& prj, const project::Resolved& res,
                                                     const ShapeCutout& c) {
                                    return setCutoutSizeCommand(prj, res, view, c, size);
                                });
    });
}

// --- copy machining to another panel ---------------------------------------------------------------

std::optional<ProjectionCanvas::Target> ProjectionCanvas::copyTargetAt(Vec2 point, const std::string& source) const {
    const ProjectedPart* from = projection().findPart(source);
    const double tol = kPickPixels / std::max(pixelsPerMm(), 1e-6);
    const auto make = [](const ProjectedPart& p) { return Target{p.itemId, p.partId, p.rect, p.aspect}; };
    // Only a panel seen the same way can take the machining: such a one wins over parts in front of
    // it (the far side of a cabinet behind the shelves), and one under the point over one beside it.
    const auto& parts = projection().parts;
    for (const bool alike : {true, false})
        for (const double t : {0.0, tol})
            for (auto it = parts.rbegin(); it != parts.rend(); ++it)
                if (it->partId != source && (!alike || (from && it->aspect == from->aspect)) &&
                    it->rect.inflated(t).contains(point))
                    return make(*it);
    return std::nullopt;
}

void ProjectionCanvas::updateCopyTarget(Vec2 point) {
    const std::string source = controller_.selectedPart();
    const auto* r = controller_.session().resolved();
    copyTarget_ = source.empty() || !r ? std::nullopt : copyTargetAt(point, source);
    const bool mirrored = controller_.toolValues().copyMirrored;
    const std::string key = copyTarget_ ? source + '\n' + copyTarget_->partId + (mirrored ? "\nm" : "\n") +
                                              std::to_string(controller_.session().revision())
                                        : std::string{};
    if (key == copyKey_) return;
    copyKey_ = key;
    copyPlan_.reset();
    copyError_.clear();
    if (!copyTarget_) return;
    auto plan = planMachiningCopy(controller_.session().project(), *r, view_, source, copyTarget_->partId, mirrored);
    if (plan) copyPlan_ = std::move(plan.value());
    else copyError_ = engineText(plan.error().message);
}

void ProjectionCanvas::clickCopyTarget(Vec2 point) {
    const std::string source = controller_.selectedPart();
    if (source.empty()) {
        ProjectionHit hit = hitAt(toScreen(point));
        if (hit.partId.empty()) {
            controller_.report(tr("Click the panel whose machining is to be copied."));
            return;
        }
        hit.kind = HitKind::Part;
        hit.edge.reset();
        hit.edge2.reset();
        selectFromHit(hit, false);
    } else if (const auto target = copyTargetAt(point, source)) {
        controller_.copyMachining(view_, source, target->partId, controller_.toolValues().copyMirrored);
    } else {
        controller_.report(tr("Click another panel: it gets the machining of the selected one."));
    }
    updateCopyTarget(point);
    updateHint();
    update();
}

// --- shape tools ----------------------------------------------------------------------------------

void ProjectionCanvas::pickCorner(Vec2 point) {
    corner_ = cornerTargetAt(point);
    if (!corner_) {
        controller_.report(tr("Point at a corner of a panel seen face-on (it is highlighted), then click."));
        return;
    }
    const CornerTarget c = *corner_;
    const ProjectionToolValues values = controller_.toolValues();
    if (tool() == ProjectionTool::RoundCorner) {
        openEntry(tr("Round corner"), {{tr("Radius"), ValueKind::Length, values.cornerRadius, {}}},
                  [this, c](const std::vector<std::optional<double>>& typed) {
                      ProjectionToolValues v = controller_.toolValues();
                      const double radius = typed.empty() ? v.cornerRadius : typed[0].value_or(v.cornerRadius);
                      const auto edit = [view = view_, c, radius](const project::Project& prj, const project::Resolved& r,
                                                                  const std::string&) -> core::Result<project::Command> {
                          const auto corner = cornerNow(prj, r, view, c.partId, c.point);
                          if (!corner) return corner.error();
                          return roundCornerCommand(prj, r, view, corner.value(), radius);
                      };
                      if (controller_.editPart(tr("Round corner"), c.itemId, c.partId, edit)) {
                          v.cornerRadius = radius;
                          controller_.setToolValues(v);
                      }
                      corner_.reset();
                      updateHint();
                  });
    } else {
        openEntry(tr("Chamfer"),
                  {{tr("↔"), ValueKind::Length, values.chamferA, {}}, {tr("↕"), ValueKind::Length, values.chamferB, {}}},
                  [this, c](const std::vector<std::optional<double>>& typed) {
                      ProjectionToolValues v = controller_.toolValues();
                      const auto at = [&typed](std::size_t i) { return i < typed.size() ? typed[i] : std::optional<double>{}; };
                      // One typed value means an equal chamfer.
                      const double a = at(0) ? *at(0) : at(1).value_or(v.chamferA);
                      const double b = at(1) ? *at(1) : at(0).value_or(v.chamferB);
                      const auto edit = [view = view_, c, a, b](const project::Project& prj, const project::Resolved& r,
                                                                const std::string&) -> core::Result<project::Command> {
                          const auto corner = cornerNow(prj, r, view, c.partId, c.point);
                          if (!corner) return corner.error();
                          return chamferCornerCommand(prj, r, view, corner.value(), a, b);
                      };
                      if (controller_.editPart(tr("Chamfer"), c.itemId, c.partId, edit)) {
                          v.chamferA = a;
                          v.chamferB = b;
                          controller_.setToolValues(v);
                      }
                      corner_.reset();
                      updateHint();
                  });
    }
    entryAnchor_ = toScreen(c.point);
    updateHint();
}

void ProjectionCanvas::finishOpeningCircle(double diameter) {
    if (picks_.empty()) return;
    const Vec2 c = picks_.front();
    if (entryOpen_) closeEntry();
    resetPicks();
    update();
    const double radius = diameter / 2;
    const auto target = targetOf({{c.x - std::max(radius, 0.01), c.y - std::max(radius, 0.01)},
                                  {c.x + std::max(radius, 0.01), c.y + std::max(radius, 0.01)}});
    if (!target) {
        controller_.report(tr("Opening refused: no panel is seen face-on there."), true);
        return;
    }
    if (controller_.editPart(tr("Opening"), target->itemId, target->partId,
                             [view = view_, c, radius](const project::Project& prj, const project::Resolved& r,
                                                       const std::string& id) {
                                 return cutoutCircleCommand(prj, r, view, id, c, radius);
                             })) {
        ProjectionToolValues v = controller_.toolValues();
        v.openingDiameter = diameter;
        controller_.setToolValues(v);
    }
}

void ProjectionCanvas::finishRectangle(const geometry::Rect2& rect) {
    const auto target = targetOf(rect);
    const QString what = tool() == ProjectionTool::Notch    ? tr("Notch")
                         : tool() == ProjectionTool::Pocket ? tr("Pocket")
                                                            : tr("Opening");
    if (!target) {
        controller_.report(tr("%1 refused: no panel is seen face-on there.").arg(what), true);
        return;
    }
    const ProjectionView view = view_;
    if (tool() == ProjectionTool::Pocket) {
        placeMachining(what, *target,
                       [view, rect, options = controller_.toolValues().pocket](
                           const project::Project& prj, const project::Resolved& r, const std::string& id) {
                           return addPocketCommand(prj, r, view, id, rect, options);
                       });
    } else if (tool() == ProjectionTool::Notch) {
        controller_.editPart(what, target->itemId, target->partId,
                             [view, rect](const project::Project& prj, const project::Resolved& r, const std::string& id) {
                                 return notchCommand(prj, r, view, id, rect);
                             });
    } else {
        controller_.editPart(what, target->itemId, target->partId,
                             [view, rect, radius = controller_.toolValues().openingRadius](
                                 const project::Project& prj, const project::Resolved& r, const std::string& id) {
                                 return cutoutRectCommand(prj, r, view, id, rect, radius);
                             });
    }
}

// --- machining tools ------------------------------------------------------------------------------

void ProjectionCanvas::placeMachining(
    const QString& what, const Target& target,
    const std::function<core::Result<MachiningPlan>(const project::Project&, const project::Resolved&,
                                                    const std::string&)>& plan) {
    const auto id = std::make_shared<std::string>();
    const auto edit = [plan, id](const project::Project& prj, const project::Resolved& r,
                                 const std::string& itemId) -> core::Result<project::Command> {
        auto made = plan(prj, r, itemId);
        if (!made) return made.error();
        *id = made.value().userOperationId;
        return std::move(made.value().command);
    };
    if (!controller_.editPart(what, target.itemId, target.partId, edit)) return;
    // The new feature is selected: its distances show, and Esc (Select) makes them clickable.
    for (const PartMachining& part : machining())
        if (part.partId == target.partId)
            for (const ProjectedMachining& m : part.features)
                if (m.userOperationId == *id) {
                    controller_.setSelectedFeature(ProjectionFeatureKey{m.itemId, m.partId, m.operationId, -1});
                    return;
                }
}

/// Points of the circle opening, hole, hole row, groove and measure tools.
void ProjectionCanvas::pickShapePoint(Vec2 point) {
    const ProjectionView view = view_;
    const ProjectionToolValues values = controller_.toolValues();
    const ProjectionTool t = tool();
    if (t == ProjectionTool::Measure) {
        measure_.reset();
        picks_.push_back(point);
        if (picks_.size() < 2) return;
        const ProjectionMeasure m{picks_[0], picks_[1]};
        if (m.distance() < 1e-9) {
            picks_.pop_back(); // the same point again: keep waiting for the second one
            return;
        }
        picks_.clear();
        measure_ = m;
        return;
    }
    if (t == ProjectionTool::OpeningCircle) {
        if (picks_.empty()) {
            picks_.push_back(point);
            openEntry(tr("Opening"), {{tr("Ø"), ValueKind::Length, values.openingDiameter, {}}},
                      [this](const std::vector<std::optional<double>>& typed) {
                          // The box is closed by now: the shown size is the typed or the followed one.
                          finishOpeningCircle(typed.empty() || !typed[0] ? circleDiameter_ : *typed[0]);
                      });
            circleDiameter_ = values.openingDiameter;
            return;
        }
        // The clicked point is on the circle, unless a diameter was typed; a click on the centre
        // keeps the size shown.
        double diameter = circleDiameter_;
        const double d = geometry::length(point - picks_.front());
        if (d * pixelsPerMm() > ProjectionController::kOsnapPixels)
            diameter = controller_.snapping() ? std::round(2 * d) : 2 * d;
        if (entryOpen_)
            if (const auto typed = fields_.typedValues(); typed && !typed.value().empty() && typed.value().front())
                diameter = *typed.value().front();
        finishOpeningCircle(diameter);
        return;
    }
    // Machining: the panel is the one under the first point.
    if (picks_.empty() && !target_) target_ = targetAt(point);
    if (!target_) {
        controller_.report(tr("Point at a panel first: machining goes into the face or edge you look at."));
        return;
    }
    const Target target = *target_;
    if (t == ProjectionTool::Hole) {
        placeMachining(tr("Hole"), target,
                       [view, point, options = values.hole](const project::Project& prj, const project::Resolved& r,
                                                            const std::string& id) {
                           return addHoleCommand(prj, r, view, id, point, options);
                       });
        target_.reset();
        return;
    }
    if (picks_.empty()) {
        picks_.push_back(t == ProjectionTool::HoleRow ? holePoint(target, point) : point);
        return;
    }
    const Vec2 from = picks_.front(), to = straightened(point);
    if (geometry::length(to - from) < 1e-9) return; // the same point: keep waiting for the direction
    resetPicks();
    target_.reset();
    if (t == ProjectionTool::HoleRow)
        placeMachining(tr("Hole row"), target,
                       [view, from, to, values](const project::Project& prj, const project::Resolved& r,
                                                const std::string& id) {
                           return addHoleRowCommand(prj, r, view, id, from, to, values.pitch, values.count, values.hole);
                       });
    else
        placeMachining(tr("Groove"), target,
                       [view, from, to, options = values.groove](const project::Project& prj, const project::Resolved& r,
                                                                 const std::string& id) {
                           return addGrooveCommand(prj, r, view, id, from, to, options);
                       });
}

std::optional<ProjectionMeasure> ProjectionCanvas::measurement() const {
    if (tool() != ProjectionTool::Measure) return std::nullopt;
    if (measure_) return measure_;
    if (picks_.size() == 1) return ProjectionMeasure{picks_.front(), toolPoint_};
    return std::nullopt;
}

// --- texts ----------------------------------------------------------------------------------------

QString ProjectionCanvas::featureText(const ProjectionFeatureKey& key) const {
    if (key.cutout >= 0) {
        const ProjectedOpening* o = findOpening(key);
        return o ? tr("Opening %1 × %2 mm").arg(mm(o->rect.width()), mm(o->rect.height())) : QString();
    }
    const auto m = findMachining(key);
    if (!m) return {};
    const QString depth = m->through ? tr("through") : tr("%1 mm deep").arg(mm(m->depth));
    switch (m->kind) {
    case MachiningKind::Hole:
        return (m->rowIndex >= 0 ? tr("Hole row Ø%1, %2") : tr("Hole Ø%1, %2")).arg(mm(m->diameter), depth);
    case MachiningKind::Groove: return tr("Groove %1 mm wide, %2").arg(mm(m->width), depth);
    case MachiningKind::Pocket: return tr("Pocket, %1").arg(depth);
    }
    return {};
}

QString ProjectionCanvas::featureStepHint() const {
    const QString esc = QStringLiteral(" · ") + tr("Esc cancels");
    const bool first = picks_.empty() && drag_ != Drag::Draw;
    switch (tool()) {
    case ProjectionTool::RoundCorner:
        if (entryOpen_) return tr("Round corner: type the radius, Enter") + esc;
        return tr("Round corner: click a corner of a panel seen face-on") + esc;
    case ProjectionTool::Chamfer:
        if (entryOpen_)
            return tr("Chamfer: type the size along the horizontal side, Tab, along the vertical side (one value: both "
                      "equal), Enter") + esc;
        return tr("Chamfer: click a corner of a panel seen face-on") + esc;
    case ProjectionTool::Notch:
        return (first ? tr("Notch: drag a rectangle over a side or corner of the panel (or click its first corner)")
                      : tr("Notch: click the opposite corner or type the size (100x50 Enter)")) + esc;
    case ProjectionTool::OpeningRect:
        return (first ? tr("Opening rectangle: drag it inside the panel (or click its first corner)")
                      : tr("Opening rectangle: click the opposite corner or type the size (400x300 Enter)")) + esc;
    case ProjectionTool::OpeningCircle:
        return (first ? tr("Opening circle: click the centre or type x,y")
                      : tr("Opening circle: type the diameter, Enter (or click a point of the circle)")) + esc;
    case ProjectionTool::Hole:
        return tr("Hole: click the place on the face or edge you look at (values in the toolbar) · Esc: Select, then "
                  "click a distance to type it");
    case ProjectionTool::HoleRow:
        return (first ? tr("Hole row: click the first hole (diameter, count and pitch in the toolbar)")
                      : tr("Hole row: click the direction, along a panel edge")) + esc;
    case ProjectionTool::Groove:
        return (first ? tr("Groove: click where its centre line starts (width and depth in the toolbar)")
                      : tr("Groove: click where it ends, along a panel edge")) + esc;
    case ProjectionTool::Pocket:
        return (first ? tr("Pocket: drag a rectangle on the panel face (or click its first corner)")
                      : tr("Pocket: click the opposite corner or type the size (100x60 Enter)")) + esc;
    case ProjectionTool::Measure:
        if (measure_) return tr("Measure: click the next first point · Esc clears");
        return (first ? tr("Measure: click the first point or type x,y") : tr("Measure: click the second point")) + esc;
    case ProjectionTool::CopyMachining: {
        const std::string source = controller_.selectedPart();
        if (source.empty()) return tr("Copy machining to: click the panel whose machining is to be copied") + esc;
        if (!copyTarget_ || !copyPlan_)
            return tr("Copy machining of “%1” to: click another panel seen the same way (“mirrored” in the toolbar: a "
                      "left and a right side, a pair of doors)")
                       .arg(controller_.partName(source)) + esc;
        const QString name = controller_.partName(copyTarget_->partId);
        if (copyPlan_->operations.empty()) return tr("“%1” already has all this machining").arg(name) + esc;
        const ViewAxes axes = viewAxes(view_);
        const QString text = !copyPlan_->mirrorAxis ? tr("Click copies the machining to “%1”, distances from the lower left corner")
                             : *copyPlan_->mirrorAxis == axes.uAxis
                                 ? tr("Click copies the machining to “%1”, mirrored left to right")
                             : *copyPlan_->mirrorAxis == axes.vAxis
                                 ? tr("Click copies the machining to “%1”, mirrored top to bottom")
                                 : tr("Click copies the machining to “%1”: same places, on the opposite face");
        return text.arg(name) + esc;
    }
    default: return {};
    }
}

} // namespace fos::app::gui
