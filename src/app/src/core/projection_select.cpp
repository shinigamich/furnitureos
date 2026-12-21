// SPDX-License-Identifier: AGPL-3.0-only
// Projection editor: box selection (window / crossing) and stretch.
#include "fos/app/projection_select.hpp"

#include "projection_edit_detail.hpp"

#include <algorithm>
#include <cmath>

namespace fos::app {

using namespace projection_detail;

namespace {

constexpr double kTol = 1e-9;

bool finiteRect(const geometry::Rect2& r) {
    return std::isfinite(r.min.x) && std::isfinite(r.min.y) && std::isfinite(r.max.x) && std::isfinite(r.max.y);
}

geometry::Rect2 normalised(const geometry::Rect2& r) { return geometry::Rect2::fromCorners(r.min, r.max); }

bool inside(const geometry::Rect2& r, const geometry::Rect2& box) {
    return r.min.x >= box.min.x - kTol && r.max.x <= box.max.x + kTol && r.min.y >= box.min.y - kTol &&
           r.max.y <= box.max.y + kTol;
}

bool touches(const geometry::Rect2& r, const geometry::Rect2& box) {
    return r.min.x <= box.max.x + kTol && r.max.x >= box.min.x - kTol && r.min.y <= box.max.y + kTol &&
           r.max.y >= box.min.y - kTol;
}

/// The edge lies inside the box: its position within the box along its normal and its extent
/// overlapping the box along the edge.
bool edgeInBox(const ProjectionEdge& e, const geometry::Rect2& box) {
    const double posLo = isVertical(e.side) ? box.min.x : box.min.y;
    const double posHi = isVertical(e.side) ? box.max.x : box.max.y;
    const double extLo = isVertical(e.side) ? box.min.y : box.min.x;
    const double extHi = isVertical(e.side) ? box.max.y : box.max.x;
    return e.position >= posLo - kTol && e.position <= posHi + kTol && e.extentMax >= extLo - kTol &&
           e.extentMin <= extHi + kTol;
}

void addUnique(std::vector<std::string>& v, const std::string& s) {
    if (std::find(v.begin(), v.end(), s) == v.end()) v.push_back(s);
}

/// One piece of work on an item.
struct Step {
    enum class Kind { Move, Translate, Edge } kind = Kind::Move;
    std::string itemId;
    ViewSide side = ViewSide::Left;  ///< Edge: the side; Translate: Left (u) or Bottom (v).
    bool outline = false;
    std::string partId;
};

std::string stepText(const Step& s) { return s.itemId + "/" + std::string(sideName(s.side)); }

} // namespace

ProjectionBoxHits selectInWindow(const Projection& projection, geometry::Rect2 box, bool crossing) {
    ProjectionBoxHits hits;
    if (!finiteRect(box)) return hits;
    box = normalised(box);
    const auto hit = [&](const geometry::Rect2& r) { return crossing ? touches(r, box) : inside(r, box); };
    for (const auto& p : projection.parts)
        if (hit(p.rect)) {
            addUnique(hits.itemIds, p.itemId);
            addUnique(hits.partIds, p.partId);
        }
    for (const auto& o : projection.outlines)
        if (hit(o.rect)) addUnique(hits.itemIds, o.itemId);
    return hits;
}

core::Result<StretchPlan> stretchInViewCommand(const project::Project& project, const project::Resolved& resolved,
                                               ProjectionView view, geometry::Rect2 box, geometry::Vec2 delta) {
    if (!std::isfinite(delta.x) || !std::isfinite(delta.y)) return invalid("The stretch distance is not a finite number.");
    if (std::abs(delta.x) <= kTol && std::abs(delta.y) <= kTol)
        return invalid("The stretch distance is zero: nothing to change.");
    if (!finiteRect(box)) return invalid("The stretch box is not a finite rectangle.");
    box = normalised(box);
    if (box.width() <= kTol && box.height() <= kTol) return invalid("The stretch box is empty.");

    const Projection projection = projectParts(project, resolved, view);

    // 1. Plan the steps. Free panels: their single part; cabinets: their outline.
    std::vector<Step> steps;
    const auto planRect = [&](const std::string& itemId, const geometry::Rect2& rect, bool outline,
                              const std::string& partId, const std::array<ProjectionEdge, 4>& edges) {
        if (inside(rect, box)) {
            steps.push_back({Step::Kind::Move, itemId, ViewSide::Left, outline, partId});
            return;
        }
        if (!touches(rect, box)) return;
        const auto wanted = [&](ViewSide s) {
            const double d = isVertical(s) ? delta.x : delta.y;
            return std::abs(d) > kTol && edgeInBox(edges[static_cast<std::size_t>(s)], box);
        };
        for (const auto& [a, b] : {std::pair{ViewSide::Left, ViewSide::Right}, std::pair{ViewSide::Bottom, ViewSide::Top}}) {
            const bool wa = wanted(a), wb = wanted(b);
            if (wa && wb) steps.push_back({Step::Kind::Translate, itemId, a, outline, partId});
            else if (wa) steps.push_back({Step::Kind::Edge, itemId, a, outline, partId});
            else if (wb) steps.push_back({Step::Kind::Edge, itemId, b, outline, partId});
        }
    };
    for (const auto& p : projection.parts)
        if (!p.cabinetPart) planRect(p.itemId, p.rect, false, p.partId, p.edges);
    for (const auto& o : projection.outlines) planRect(o.itemId, o.rect, true, {}, o.edges);

    if (steps.empty()) return invalid("Nothing inside or crossed by the box can be stretched by this distance.");

    // 2. Build every command against a working copy so later steps see earlier ones.
    project::Project work = project;
    project::Resolved current = resolved;
    std::vector<std::string> dirty;
    std::vector<project::Command> commands;
    StretchPlan plan;
    const auto push = [&](core::Result<project::Command> c, const Step& s) -> core::Result<void> {
        if (!c) return core::Error(c.error());
        auto applied = c.value().apply(work);
        if (!applied) return applied.error();
        commands.push_back(std::move(c).value());
        addUnique(dirty, s.itemId);
        return {};
    };
    for (const Step& s : steps) {
        core::Result<void> r;
        if (s.kind == Step::Kind::Move || s.kind == Step::Kind::Translate) {
            const geometry::Vec2 d = s.kind == Step::Kind::Move ? delta
                                     : isVertical(s.side)       ? geometry::Vec2{delta.x, 0}
                                                                : geometry::Vec2{0, delta.y};
            auto moved = translateItemsCommand(work, {s.itemId}, viewDeltaToModel(view, d));
            r = push(std::move(moved), s);
            if (r) addUnique(plan.movedItemIds, s.itemId);
        } else {
            if (std::find(dirty.begin(), dirty.end(), s.itemId) != dirty.end()) {
                auto fresh = project::resolve(work);
                if (!fresh) return fresh.error();
                current = std::move(fresh).value();
                dirty.clear();
            }
            const Projection now = projectParts(work, current, view);
            const ProjectionEdge* edge = nullptr;
            if (s.outline) {
                if (const auto* o = now.findOutline(s.itemId)) edge = &o->edge(s.side);
            } else if (const auto* p = now.findPart(s.partId)) {
                edge = &p->edge(s.side);
            }
            if (!edge) return core::makeError(core::ErrorCode::NotFound, "Item '" + s.itemId + "' is no longer in the view.", s.itemId);
            r = push(moveEdgeByCommand(work, *edge, isVertical(s.side) ? delta.x : delta.y), s);
            if (r) addUnique(plan.stretchedItemIds, s.itemId);
        }
        if (!r) {
            auto err = r.error();
            err.message = "Stretch refused (" + stepText(s) + "): " + err.message;
            return err;
        }
    }

    // An item that was both translated along one axis and resized along the other counts as stretched
    // only; "moved" lists items moved without any resizing, plus those translated.
    std::vector<std::string> all = plan.movedItemIds;
    for (const auto& id : plan.stretchedItemIds) addUnique(all, id);
    plan.command = groupCommands(all.size() == 1 ? project::CommandLabel{"Stretch {0}", {all[0]}}
                                                 : project::CommandLabel{"Stretch {0} items", {std::to_string(all.size())}},
                                 std::move(commands));
    return plan;
}

} // namespace fos::app
