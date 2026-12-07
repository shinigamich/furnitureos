// SPDX-License-Identifier: AGPL-3.0-only
// Projection editor: snapping in a view and dimensions between edges.
#include "fos/app/projection_edit.hpp"

#include "edit_tools_detail.hpp"
#include "projection_edit_detail.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fos::app {

using namespace projection_detail;

namespace {

constexpr double kOnLine = 1e-9;

int axisIndex(Axis a) noexcept { return static_cast<int>(a); }

double roundTo(double v, double grid) { return grid > 0 ? std::round(v / grid) * grid : v; }

/// First target whose view rect has a min / max on `value` along u (`vertical`) or v.
const SnapBox* lineAt(const std::vector<SnapBox>& targets, ProjectionView view, double value, bool vertical) {
    for (const auto& t : targets) {
        const auto r = viewRect(view, t.box);
        const double lo = vertical ? r.min.x : r.min.y, hi = vertical ? r.max.x : r.max.y;
        if (std::abs(lo - value) <= kOnLine || std::abs(hi - value) <= kOnLine ||
            std::abs((lo + hi) / 2 - value) <= kOnLine)
            return &t;
    }
    return nullptr;
}

} // namespace

ViewSnap snapPointInView(const project::Resolved& resolved, ProjectionView view, geometry::Vec2 raw,
                         const SnapSettings& settings, const std::vector<std::string>& excludeItemIds) {
    const ViewAxes axes = viewAxes(view);
    const auto targets = partSnapBoxes(resolved, excludeItemIds);
    const PointSnap ps = snapPlanePoint(fromView(view, raw, 0), axisIndex(axes.depthAxis), targets, settings);
    ViewSnap out;
    out.value = toView(view, ps.point);
    out.type = ps.type;
    out.partId = ps.partId;
    if (ps.type != SnapType::None && ps.type != SnapType::Grid) {
        // Guides: the coordinates that lie on a target's edge or centre line.
        if (const SnapBox* t = lineAt(targets, view, out.value.x, true)) {
            out.guideU = out.value.x;
            if (out.partId.empty()) out.partId = t->partId;
        }
        if (const SnapBox* t = lineAt(targets, view, out.value.y, false)) {
            out.guideV = out.value.y;
            if (out.partId.empty()) out.partId = t->partId;
        }
    }
    return out;
}

ViewSnap snapMoveInView(const project::Resolved& resolved, ProjectionView view,
                        const std::vector<std::string>& itemIds, geometry::Vec2 rawDelta,
                        const SnapSettings& settings) {
    ViewSnap out;
    out.value = rawDelta;
    auto box = itemsBounds(resolved, itemIds);
    if (!box) return out;
    const ViewAxes axes = viewAxes(view);
    // The 2D picture decides: stretch the moving box over every depth so targets at any depth
    // are "near" along the depth axis; the depth axis itself is locked.
    geometry::Aabb moving = box.value();
    constexpr double kFar = 1e7;
    switch (axes.depthAxis) {
    case Axis::X: moving.min.x = -kFar; moving.max.x = kFar; break;
    case Axis::Y: moving.min.y = -kFar; moving.max.y = kFar; break;
    case Axis::Z: moving.min.z = -kFar; moving.max.z = kFar; break;
    }
    std::array<bool, 3> free{false, false, false};
    free[static_cast<std::size_t>(axisIndex(axes.uAxis))] = true;
    free[static_cast<std::size_t>(axisIndex(axes.vAxis))] = true;
    const auto targets = partSnapBoxes(resolved, itemIds);
    const MoveSnap ms = snapMoveDelta(moving, viewDeltaToModel(view, rawDelta), targets, settings, free);
    out.value = toView(view, ms.delta);
    out.type = ms.type;
    out.partId = ms.partId;
    if (const auto& g = ms.guides[static_cast<std::size_t>(axisIndex(axes.uAxis))]) out.guideU = axes.uSign * *g;
    if (const auto& g = ms.guides[static_cast<std::size_t>(axisIndex(axes.vAxis))]) out.guideV = axes.vSign * *g;
    return out;
}

EdgeSnap snapEdgePosition(const Projection& projection, const ProjectionEdge& edge, double rawPosition,
                          const SnapSettings& settings, std::optional<double> typedValue) {
    EdgeSnap out;
    if (typedValue) {
        out.position = *typedValue;
        return out;
    }
    out.position = rawPosition;
    const bool vertical = isVertical(edge.side);
    double best = std::numeric_limits<double>::infinity();
    if (settings.tolerance > 0) {
        // Pass 0: min / max lines (Edge); pass 1: centre lines (Midpoint).
        for (int pass = 0; pass < 2; ++pass) {
            for (const auto& p : projection.parts) {
                if (p.itemId == edge.itemId) continue;
                const double lo = vertical ? p.rect.min.x : p.rect.min.y;
                const double hi = vertical ? p.rect.max.x : p.rect.max.y;
                const std::array<double, 2> lines = pass == 0 ? std::array<double, 2>{lo, hi}
                                                              : std::array<double, 2>{(lo + hi) / 2, (lo + hi) / 2};
                for (double line : lines) {
                    const double d = std::abs(line - rawPosition);
                    if (d <= settings.tolerance && d < best - 1e-12) {
                        best = d;
                        out.position = line;
                        out.guide = line;
                        out.type = pass == 0 ? SnapType::Edge : SnapType::Midpoint;
                        out.partId = p.partId;
                    }
                }
            }
        }
    }
    if (out.type == SnapType::None && settings.grid > 0) {
        out.position = roundTo(rawPosition, settings.grid);
        out.type = SnapType::Grid;
    }
    return out;
}

// --- dimensions --------------------------------------------------------------------------------

core::Result<EdgeDistance> edgeDistance(const ProjectionEdge& a, const ProjectionEdge& b) {
    if (a.view != b.view) return invalid("The two edges are in different views.");
    if (isVertical(a.side) != isVertical(b.side))
        return invalid("The two edges are not parallel: pick two vertical or two horizontal edges.");
    EdgeDistance out;
    out.distance = std::abs(b.position - a.position);
    const double lo = std::max(a.extentMin, b.extentMin), hi = std::min(a.extentMax, b.extentMax);
    double along = 0;
    if (lo <= hi) along = (lo + hi) / 2;
    else along = (std::min(a.extentMax, b.extentMax) + std::max(a.extentMin, b.extentMin)) / 2;
    if (isVertical(a.side)) {
        out.from = {a.position, along};
        out.to = {b.position, along};
    } else {
        out.from = {along, a.position};
        out.to = {along, b.position};
    }
    return out;
}

core::Result<project::Command> setEdgeDistanceCommand(const project::Project& project, const ProjectionEdge& moving,
                                                      const ProjectionEdge& fixed, double distance) {
    if (moving.view != fixed.view) return invalid("The two edges are in different views.");
    if (isVertical(moving.side) != isVertical(fixed.side))
        return invalid("The two edges are not parallel: pick two vertical or two horizontal edges.");
    if (moving.itemId == fixed.itemId)
        return invalid("Both edges belong to '" + moving.itemId + "': type its size on the edge instead.", moving.itemId);
    if (!std::isfinite(distance) || distance < 0)
        return invalid("The distance must be a number of mm >= 0 (typed " + mmText(distance) + ").", moving.itemId);
    const double current = moving.position - fixed.position;
    const double side = current > 0 ? 1.0 : current < 0 ? -1.0 : static_cast<double>(outwardSign(fixed.side));
    const double shift = fixed.position + side * distance - moving.position;
    const geometry::Vec2 d = isVertical(moving.side) ? geometry::Vec2{shift, 0} : geometry::Vec2{0, shift};
    return translateItemsCommand(project, {moving.itemId}, viewDeltaToModel(moving.view, d));
}

std::vector<ViewGap> viewGaps(const project::Resolved& resolved, ProjectionView view, const std::string& itemId) {
    const ViewAxes axes = viewAxes(view);
    std::vector<ViewGap> out;
    for (const auto& g : gapDimensions(resolved, itemId)) {
        if (g.axis == axes.depthAxis) continue;
        ViewGap v;
        v.gap = g;
        v.from = toView(view, g.from);
        v.to = toView(view, g.to);
        v.vertical = g.axis == axes.vAxis;
        out.push_back(std::move(v));
    }
    return out;
}

} // namespace fos::app
