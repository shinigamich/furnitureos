// SPDX-License-Identifier: AGPL-3.0-only
// Grouping of the items of a model into straight runs (see overview.hpp).
#include "fos/drawings/overview.hpp"
#include "overview_internal.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace fos::drawings {

using geometry::Aabb;
using geometry::Transform;

const char* toString(RunItemClass c) noexcept {
    switch (c) {
    case RunItemClass::Base: return "base";
    case RunItemClass::Tall: return "tall";
    case RunItemClass::Wall: return "wall";
    case RunItemClass::Worktop: return "worktop";
    case RunItemClass::Plinth: return "plinth";
    }
    return "base";
}

namespace detail {

domain::Assembly assemblyIn(const Transform& toFrame, const std::vector<const domain::Assembly*>& assemblies,
                            const std::string& id, const std::string& name) {
    domain::Assembly out;
    out.id = domain::AssemblyId(id);
    out.name = name;
    for (const domain::Assembly* a : assemblies)
        for (const domain::Part& p : a->parts) {
            domain::Part copy = p;
            copy.placement = toFrame * a->placement * p.placement;
            out.parts.push_back(std::move(copy));
        }
    for (const domain::Assembly* a : assemblies)
        for (const domain::ProfilePart& p : a->profiles) { // ADR-0010
            domain::ProfilePart copy = p;
            copy.placement = toFrame * a->placement * p.placement;
            out.profiles.push_back(std::move(copy));
        }
    return out;
}

} // namespace detail

namespace {

bool drawable(const domain::Part& p) noexcept { return p.length > 0 && p.width > 0 && p.thickness > 0; }

double normalizedYaw(const Transform& placement) noexcept {
    double deg = core::radToDeg(std::atan2(placement.xAxis.y, placement.xAxis.x));
    if (deg < 0) deg += 360.0;
    if (deg >= 360.0 - 1e-9) deg = 0;
    return deg;
}

double yawDifference(double a, double b) noexcept {
    double d = std::fabs(a - b);
    if (d > 180.0) d = 360.0 - d;
    return d;
}

/// Bounding box of the drawable parts of `a` after `toFrame * a.placement`.
Aabb boundsIn(const Transform& toFrame, const domain::Assembly& a) {
    Aabb box;
    const Transform t = toFrame * a.placement;
    for (const domain::Part& p : a.parts)
        if (drawable(p)) box.expand(p.localBounds().transformed(t * p.placement));
    return box;
}

struct Candidate {
    const domain::Assembly* assembly = nullptr;
    double yaw = 0;
    double back = 0; ///< Far side along the item's own depth axis (rotated frame, mm).
    bool attached = false; ///< Worktop-only or plinth-only item.
    domain::PartRole role = domain::PartRole::Generic; ///< Role of the attached item's parts.
};

bool onlyRole(const domain::Assembly& a, domain::PartRole role) noexcept {
    bool any = false;
    for (const domain::Part& p : a.parts) {
        if (!drawable(p)) continue;
        if (p.role != role) return false;
        any = true;
    }
    return any;
}

struct Group {
    double yaw = 0;
    double back = 0;
    std::vector<const domain::Assembly*> members;
    std::size_t firstIndex = 0; ///< Model index of the first member (ordering).
};

RunItem makeItem(const Transform& toRun, const domain::Assembly& a, const OverviewOptions& options, bool wornly,
                 domain::PartRole attachedRole) {
    RunItem item;
    item.assemblyId = a.id.str();
    item.name = a.name;
    const Aabb box = boundsIn(toRun, a);
    item.x0 = box.min.x;
    item.x1 = box.max.x;
    item.y0 = box.min.y;
    item.y1 = box.max.y;
    item.z0 = box.min.z;
    item.z1 = box.max.z;
    const Transform t = toRun * a.placement;
    bool hasWorktop = false;
    for (const domain::Part& p : a.parts) {
        if (!drawable(p)) continue;
        const Aabb pb = p.localBounds().transformed(t * p.placement);
        if (p.role == domain::PartRole::Plinth) item.plinthTop = std::max(item.plinthTop, pb.max.z);
        if (p.role == domain::PartRole::Worktop) {
            item.worktopBottom = hasWorktop ? std::min(item.worktopBottom, pb.min.z) : pb.min.z;
            item.worktopTop = hasWorktop ? std::max(item.worktopTop, pb.max.z) : pb.max.z;
            hasWorktop = true;
        }
    }
    if (wornly) item.cls = attachedRole == domain::PartRole::Worktop ? RunItemClass::Worktop : RunItemClass::Plinth;
    else if (item.z0 > options.wallBottomMin) item.cls = RunItemClass::Wall;
    else if (item.z1 > options.tallTopMin) item.cls = RunItemClass::Tall;
    else item.cls = RunItemClass::Base;
    return item;
}

} // namespace

std::vector<Run> detectRuns(const domain::Model& model, const OverviewOptions& options) {
    const std::set<std::string> wanted(options.assemblyIds.begin(), options.assemblyIds.end());
    std::vector<Candidate> cands;
    std::size_t index = 0;
    std::vector<std::size_t> indices;
    for (const domain::Assembly& a : model.assemblies) {
        const std::size_t modelIndex = index++;
        if (!wanted.empty() && !wanted.contains(a.id.str())) continue;
        if (std::none_of(a.parts.begin(), a.parts.end(), drawable)) continue;
        Candidate c;
        c.assembly = &a;
        c.yaw = normalizedYaw(a.placement);
        const Transform unrotate = Transform::rotationZ(-c.yaw);
        const Aabb box = boundsIn(unrotate, a);
        c.back = box.max.y;
        if (onlyRole(a, domain::PartRole::Worktop)) {
            c.attached = true;
            c.role = domain::PartRole::Worktop;
        } else if (onlyRole(a, domain::PartRole::Plinth)) {
            c.attached = true;
            c.role = domain::PartRole::Plinth;
        }
        cands.push_back(c);
        indices.push_back(modelIndex);
    }

    std::vector<Group> groups;
    for (std::size_t i = 0; i < cands.size(); ++i) {
        const Candidate& c = cands[i];
        if (c.attached) continue;
        Group* target = nullptr;
        for (Group& g : groups)
            if (yawDifference(g.yaw, c.yaw) <= options.yawToleranceDeg && std::fabs(g.back - c.back) <= options.backTolerance) {
                target = &g;
                break;
            }
        if (target == nullptr) {
            groups.push_back({c.yaw, c.back, {}, indices[i]});
            target = &groups.back();
        }
        target->members.push_back(c.assembly);
    }
    // Worktop / plinth strips join the group of equal rotation that they overlap most along the run.
    std::vector<std::pair<const domain::Assembly*, std::pair<double, domain::PartRole>>> strays;
    for (std::size_t i = 0; i < cands.size(); ++i) {
        const Candidate& c = cands[i];
        if (!c.attached) continue;
        const Transform unrotate = Transform::rotationZ(-c.yaw);
        const Aabb strip = boundsIn(unrotate, *c.assembly);
        Group* best = nullptr;
        double bestOverlap = 0;
        for (Group& g : groups) {
            if (yawDifference(g.yaw, c.yaw) > options.yawToleranceDeg) continue;
            Aabb span;
            for (const domain::Assembly* m : g.members) span.expand(boundsIn(unrotate, *m));
            const double overlap = std::min(strip.max.x, span.max.x) - std::max(strip.min.x, span.min.x);
            if (overlap > bestOverlap + 1e-9) {
                bestOverlap = overlap;
                best = &g;
            }
        }
        if (best == nullptr) {
            groups.push_back({c.yaw, c.back, {}, indices[i]});
            best = &groups.back();
        }
        best->members.push_back(c.assembly);
    }
    std::stable_sort(groups.begin(), groups.end(),
                     [](const Group& l, const Group& r) { return l.firstIndex < r.firstIndex; });

    std::vector<Run> runs;
    for (const Group& g : groups) {
        Run run;
        run.id = "run." + std::to_string(runs.size() + 1);
        run.yawDeg = g.yaw;
        // Run frame: rotate the group's direction onto +X, then shift so that it starts at (0, 0).
        const Transform unrotate = Transform::rotationZ(-g.yaw);
        Aabb box;
        for (const domain::Assembly* m : g.members) box.expand(boundsIn(unrotate, *m));
        run.toRun = Transform::translation({-box.min.x, -box.min.y, 0}) * unrotate;
        for (const domain::Assembly* m : g.members) {
            const Candidate* c = nullptr;
            for (const Candidate& k : cands)
                if (k.assembly == m) c = &k;
            RunItem item = makeItem(run.toRun, *m, options, c != nullptr && c->attached,
                                    c != nullptr ? c->role : domain::PartRole::Generic);
            run.bounds.expand(Vec3{item.x0, item.y0, item.z0});
            run.bounds.expand(Vec3{item.x1, item.y1, item.z1});
            run.items.push_back(std::move(item));
        }
        std::stable_sort(run.items.begin(), run.items.end(),
                         [](const RunItem& l, const RunItem& r) { return l.x0 < r.x0; });
        runs.push_back(std::move(run));
    }
    return runs;
}

domain::Assembly runAssembly(const domain::Model& model, const Run& run) {
    std::vector<const domain::Assembly*> list;
    for (const RunItem& item : run.items)
        if (const domain::Assembly* a = model.findAssembly(domain::AssemblyId(item.assemblyId))) list.push_back(a);
    return detail::assemblyIn(run.toRun, list, run.id, run.id);
}

namespace detail {

std::vector<Span> floorSpans(const Run& run) {
    std::vector<Span> out;
    for (const RunItem& i : run.items)
        if (i.cls == RunItemClass::Base || i.cls == RunItemClass::Tall) out.push_back({i.assemblyId, i.x0, i.x1});
    return out;
}

std::vector<Span> wallSpans(const Run& run) {
    std::vector<Span> out;
    for (const RunItem& i : run.items)
        if (i.cls == RunItemClass::Wall) out.push_back({i.assemblyId, i.x0, i.x1});
    return out;
}

} // namespace detail

} // namespace fos::drawings
