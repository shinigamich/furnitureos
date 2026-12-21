// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/projection_fill.hpp"

#include "fos/project/group.hpp"
#include "fos/project/group_commands.hpp"

#include "fos/app/templates.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

namespace fos::app {
namespace {

constexpr double kEps = 1e-6;
constexpr int kMaxCount = 200;

core::Error invalid(std::string message) {
    return core::makeError(core::ErrorCode::InvalidArgument, std::move(message));
}

std::string mm(double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1f", v);
    return buf;
}

double get(const geometry::Vec3& v, Axis a) { return a == Axis::X ? v.x : a == Axis::Y ? v.y : v.z; }
void set(geometry::Vec3& v, Axis a, double value) { (a == Axis::X ? v.x : a == Axis::Y ? v.y : v.z) = value; }

const char* sideText(ViewSide s) {
    switch (s) {
    case ViewSide::Left: return "on the left";
    case ViewSide::Right: return "on the right";
    case ViewSide::Bottom: return "at the bottom";
    case ViewSide::Top: return "at the top";
    }
    return "";
}

bool bounds(const ProjectedPart& p) { return p.axisAligned && p.aspect != drawings::PanelAspect::FaceOn; }

Axis normalOf(FillOrientation o) {
    return o == FillOrientation::Horizontal ? Axis::Z : o == FillOrientation::Vertical ? Axis::X : Axis::Y;
}

} // namespace

core::Result<Opening> openingAt(const Projection& projection, geometry::Vec2 point) {
    if (!std::isfinite(point.x) || !std::isfinite(point.y)) return invalid("The picked point is not finite.");
    std::array<const ProjectedPart*, 4> best{};
    auto edgeOf = [](ViewSide s, const ProjectedPart& p) {
        switch (s) {
        case ViewSide::Left: return p.rect.max.x;
        case ViewSide::Right: return p.rect.min.x;
        case ViewSide::Bottom: return p.rect.max.y;
        case ViewSide::Top: return p.rect.min.y;
        }
        return 0.0;
    };
    for (const ProjectedPart& p : projection.parts) {
        if (!bounds(p)) continue;
        const auto& r = p.rect;
        if (point.x >= r.min.x && point.x <= r.max.x && point.y >= r.min.y && point.y <= r.max.y)
            return invalid("The picked point is on part '" + p.name + "', not in an opening.");
        const bool inRow = point.y > r.min.y && point.y < r.max.y;
        const bool inCol = point.x > r.min.x && point.x < r.max.x;
        for (ViewSide s : kViewSides) {
            const bool ok = s == ViewSide::Left    ? inRow && r.max.x <= point.x
                            : s == ViewSide::Right ? inRow && r.min.x >= point.x
                            : s == ViewSide::Bottom ? inCol && r.max.y <= point.y
                                                    : inCol && r.min.y >= point.y;
            if (!ok) continue;
            const ProjectedPart*& cur = best[static_cast<std::size_t>(s)];
            if (!cur) { cur = &p; continue; }
            const double d = std::abs(edgeOf(s, p) - (isVertical(s) ? point.x : point.y));
            const double dc = std::abs(edgeOf(s, *cur) - (isVertical(s) ? point.x : point.y));
            if (d < dc - kEps || (std::abs(d - dc) <= kEps && p.depthNear - p.depthFar > cur->depthNear - cur->depthFar))
                cur = &p;
        }
    }
    for (ViewSide s : kViewSides)
        if (!best[static_cast<std::size_t>(s)]) return invalid(std::string("The opening is open ") + sideText(s) + ".");
    Opening o;
    o.view = projection.view;
    o.rect = {{edgeOf(ViewSide::Left, *best[0]), edgeOf(ViewSide::Bottom, *best[2])},
              {edgeOf(ViewSide::Right, *best[1]), edgeOf(ViewSide::Top, *best[3])}};
    o.depthMin = -1e300;
    o.depthMax = 1e300;
    for (std::size_t i = 0; i < 4; ++i) {
        o.partIds[i] = best[i]->partId;
        o.itemIds[i] = best[i]->itemId;
        o.depthMin = std::max(o.depthMin, best[i]->depthFar);
        o.depthMax = std::min(o.depthMax, best[i]->depthNear);
    }
    if (!(o.depthMax - o.depthMin > kEps))
        return invalid("The parts around the opening do not share any depth, so no panel fits between them.");
    return o;
}

core::Result<OpeningDimensions> openingDimensions(const Projection& projection, geometry::Vec2 point) {
    auto o = openingAt(projection, point);
    if (!o) return o.error();
    return OpeningDimensions{o.value().rect.width(), o.value().rect.height(), o.value().depthMax - o.value().depthMin};
}

core::Result<FillPlan> fillOpeningCommand(const project::Project& project, const project::Resolved& resolved,
                                          ProjectionView view, geometry::Vec2 point, const FillOptions& options) {
    if (options.count < 1 || options.count > kMaxCount)
        return invalid("The number of panels is " + std::to_string(options.count) + "; it must be between 1 and " +
                       std::to_string(kMaxCount) + ".");
    for (double v : {options.frontSetback, options.backSetback, options.sideClearance})
        if (!std::isfinite(v) || v < 0)
            return invalid("Setbacks and side clearance must be finite numbers of at least 0 mm.");
    const Projection projection = projectParts(project, resolved, view);
    auto opening = openingAt(projection, point);
    if (!opening) return opening.error();
    const Opening& op = opening.value();

    std::string materialId = options.materialId;
    if (materialId.empty()) {
        for (const std::string& partId : op.partIds) {
            for (const auto& a : resolved.model.assemblies)
                if (const auto* p = a.findPart(domain::PartId(partId))) { materialId = p->material.str(); break; }
            if (!materialId.empty()) break;
        }
    }
    if (materialId.empty() && !resolved.model.materials.empty()) materialId = resolved.model.materials.front().id.str();
    const domain::Material* material = project.libraries.findMaterial(domain::MaterialId(materialId));
    if (!material)
        return core::makeError(core::ErrorCode::NotFound,
                               "Material '" + materialId + "' is not in the project library.");
    const double t = material->thickness;

    // The opening as a project-frame box, then the options applied per axis.
    const geometry::Vec3 a = fromView(view, op.rect.min, op.depthMin);
    const geometry::Vec3 b = fromView(view, op.rect.max, op.depthMax);
    geometry::Vec3 lo{std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
    geometry::Vec3 hi{std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
    const Axis n = normalOf(options.orientation);
    lo.y += options.frontSetback;
    hi.y -= options.backSetback;
    for (Axis ax : {Axis::X, Axis::Z})
        if (ax != n) {
            set(lo, ax, get(lo, ax) + options.sideClearance);
            set(hi, ax, get(hi, ax) - options.sideClearance);
        }
    const double extent = get(hi, n) - get(lo, n);
    const double needed = options.count * t;
    if (extent < needed - kEps)
        return invalid("The opening is " + mm(extent) + " mm along the panel thickness, thinner than " +
                       std::to_string(options.count) + " x " + mm(t) + " mm of material.");
    for (Axis ax : {Axis::X, Axis::Y, Axis::Z})
        if (ax != n && get(hi, ax) - get(lo, ax) < 1.0)
            return invalid("The panel would be " + mm(get(hi, ax) - get(lo, ax)) +
                           " mm in one direction after the setbacks; it must be at least 1 mm.");

    FillPlan plan;
    plan.opening = op;
    plan.thickness = t;
    plan.gap = (extent - needed) / (options.count + 1);

    std::set<std::string> names;
    for (const auto& item : project.items) names.insert(item.name());
    const char* base = options.orientation == FillOrientation::Horizontal ? "Shelf"
                       : options.orientation == FillOrientation::Vertical ? "Partition" : "Back panel";
    std::set<std::string> usedIds;
    std::vector<project::Command> commands;
    for (int i = 0; i < options.count; ++i) {
        DrawPlane dp;
        dp.axis = n;
        dp.growPositive = true;
        dp.offset = get(lo, n) + plan.gap * (i + 1) + t * i;
        geometry::Vec3 c0 = lo, c1 = hi;
        set(c0, n, dp.offset);
        set(c1, n, dp.offset);
        auto panel = planRectanglePanel(project, dp, c0, c1, materialId);
        if (!panel) return panel.error();
        std::string id;
        for (int k = 1;; ++k) {
            id = "panel" + std::to_string(k);
            if (!project.findItem(id) && !usedIds.count(id)) break;
        }
        usedIds.insert(id);
        std::string name = base;
        for (int k = 2; names.count(name); ++k) name = std::string(base) + " " + std::to_string(k);
        names.insert(name);
        panel.value().request.name = name;
        auto item = makePanelItem(project, id, panel.value().request, panel.value().plan);
        if (!item) return item.error();
        commands.push_back(project::commands::addItem(std::move(item).value()));
        plan.newItemIds.push_back(id);
    }

    // Group membership: all bounding items inside one group (directly, else the same outermost one).
    std::string group;
    bool same = true;
    for (const std::string& id : op.itemIds) {
        const std::string g = project::parentGroupOf(project, id);
        if (g.empty() || (!group.empty() && g != group)) { same = false; break; }
        group = g;
    }
    if (!same) {
        group.clear();
        for (const std::string& id : op.itemIds) {
            const std::string g = project::topLevelGroupOf(project, id);
            if (g.empty() || (!group.empty() && g != group)) { group.clear(); break; }
            group = g;
        }
    }
    if (!group.empty()) {
        commands.push_back(project::commands::addGroupMembers(group, plan.newItemIds));
        plan.groupId = group;
    }
    plan.command = groupCommands(options.count == 1
                                     ? project::CommandLabel{"Fill opening with {0}", {plan.newItemIds.front()}}
                                     : project::CommandLabel{"Fill opening with {0} panels",
                                                             {std::to_string(options.count)}},
                                 std::move(commands));
    return plan;
}

} // namespace fos::app
