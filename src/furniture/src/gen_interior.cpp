// SPDX-License-Identifier: AGPL-3.0-only
/// Interior: recursive section tree -> partitions, fixed shelves, adjustable shelves, fronts.
#include "fos/furniture/limits.hpp"
#include "fos/furniture/spacing.hpp"
#include "gen_context.hpp"
#include <algorithm>
#include <cmath>

namespace fos::furniture::detail {
namespace {

core::Error invalid(const std::string& message, const Gen& g) {
    return core::makeError(core::ErrorCode::InvalidArgument, message, g.def.id.str());
}

/// Structural checks that do not depend on dimensions.
/// Inner-drawer checks of a section (`cover` = the front covering it, or nullptr).
core::Result<void> checkInnerDrawers(const Gen& g, const Section& s, const std::string& label, const FrontSpec* cover) {
    const InnerDrawerSpec& d = *s.innerDrawers;
    if (s.split != SplitDirection::None)
        return invalid(label + " is split into child sections and cannot hold inner drawers itself; put them into a "
                               "leaf section.", g);
    if (hasShelves(s) || s.hangingRail)
        return invalid(label + " has inner drawers and " +
                           (s.hangingRail ? std::string("a hanging rail")
                            : s.shelfRule ? std::string("adjustable shelves by rule")
                                          : std::to_string(s.shelfCount) + " adjustable shelves") +
                           "; a section with inner drawers holds nothing else. Split it horizontally to combine both.",
                       g);
    if (d.heights.empty())
        return invalid(label + " has inner drawers without any drawer; add at least one height entry.", g);
    if (!cover)
        return invalid(label + " has inner drawers but no door in front of it; inner drawers stand behind a Door or "
                               "DoorPair (or SlidingDoors). For drawers without a door use a DrawerStack front.", g);
    switch (cover->kind) {
    case FrontKind::Door:
    case FrontKind::DoorPair:
    case FrontKind::SlidingDoors: return {};
    case FrontKind::Flap:
        return invalid(label + " has inner drawers behind a flap; a lift-up flap and its lift mechanisms leave no room "
                               "to pull drawers out. Use a Door or DoorPair.", g);
    case FrontKind::DrawerStack:
        return invalid(label + " has inner drawers behind a drawer stack; a drawer stack already has its own boxes "
                               "(FrontSpec::drawerBox). Use a Door or DoorPair in front of inner drawers.", g);
    case FrontKind::ApplianceNiche:
    case FrontKind::ApplianceFront:
        return invalid(label + " has inner drawers in an appliance housing (front kind " +
                           std::string(toString(cover->kind)) + "); inner drawers need a Door or DoorPair.", g);
    }
    return {};
}

/// Structural checks that do not depend on dimensions. `cover` = the front of an enclosing section.
/// "2 adjustable shelves" / "adjustable shelves by rule" for the messages.
std::string shelvesText(const Section& s) {
    return s.shelfRule ? std::string("adjustable shelves by rule") : std::to_string(s.shelfCount) + " adjustable shelves";
}

core::Result<void> checkTree(const Gen& g, const Section& s, const std::string& path, const FrontSpec* cover) {
    const bool coveredByFront = cover != nullptr;
    const std::string label = "Section '" + sectionLabel(path) + "' of cabinet '" + g.def.id.str() + "'";
    if (s.shelfCount < 0)
        return invalid(label + " has shelf count " + std::to_string(s.shelfCount) + "; it must be 0 or more.", g);
    if (s.shelfRule && s.shelfCount != 0)
        return invalid(label + " has a shelf rule and a shelf count of " + std::to_string(s.shelfCount) +
                           "; give one of the two (set the count to 0 to use the rule).", g);
    if (s.dividerRule && s.split == SplitDirection::None)
        return invalid(label + " has a divider rule but no split direction; set Vertical (partitions) or Horizontal "
                               "(fixed shelves).", g);
    if (s.dividerRule && s.children.size() != 1)
        return invalid(label + " places its dividers by rule and must hold exactly one child section (the compartment "
                               "template); it has " + std::to_string(s.children.size()) + ".", g);
    if (s.front) {
        if (coveredByFront)
            return invalid(label + " has a front, but an enclosing section already has one covering it. Remove one of the "
                                   "two fronts.", g);
        if (s.front->kind != FrontKind::SlidingDoors && s.front->overlay == OverlayKind::Inset &&
            s.split != SplitDirection::None)
            return invalid(label + " is split by dividers and cannot take an inset front (it would collide with the "
                                   "dividers). Put inset fronts on the leaf sections or use a Full / Half overlay.", g);
        if (s.front->kind == FrontKind::SlidingDoors && s.front->sliding.countExpression.empty() &&
            (s.front->sliding.count < kMinSlidingDoors || s.front->sliding.count > kMaxSlidingDoors))
            return invalid(label + " has " + std::to_string(s.front->sliding.count) + " sliding doors; use " +
                               std::to_string(kMinSlidingDoors) + " to " + std::to_string(kMaxSlidingDoors) + ".", g);
        if (s.front->kind == FrontKind::ApplianceNiche && (s.split != SplitDirection::None || hasShelves(s)))
            return invalid(label + " is an appliance niche but " +
                               (s.split != SplitDirection::None ? std::string("is split into child sections")
                                                                : "has " + shelvesText(s)) +
                               "; a niche must be an empty leaf section (the appliance stands on the panel below it).",
                           g);
        if (auto r = checkFrontStyle(g, *s.front, label); !r) return r;
        if (s.front->kind == FrontKind::DrawerStack && s.front->drawerHeights.empty())
            return invalid(label + " has a drawer stack without any drawer front; add at least one height entry.", g);
        if (s.front->kind == FrontKind::DrawerStack && !s.front->drawerBoxes.empty() &&
            s.front->drawerBoxes.size() != s.front->drawerHeights.size())
            return invalid(label + " has " + std::to_string(s.front->drawerBoxes.size()) +
                               " per-drawer box entries but " + std::to_string(s.front->drawerHeights.size()) +
                               " drawer fronts; give one entry per drawer (or none to use the stack-wide drawer box).",
                           g);
    }
    if (s.hangingRail) {
        if (s.split != SplitDirection::None)
            return invalid(label + " is split into child sections and cannot hold a hanging rail itself; put the rail "
                                   "into a leaf section.", g);
        if (hasShelves(s))
            return invalid(label + " has a hanging rail and " + shelvesText(s) +
                               "; a section takes either a hanging rail or shelves. Split it horizontally to combine "
                               "both.", g);
        if (s.front && s.front->kind != FrontKind::Door && s.front->kind != FrontKind::DoorPair &&
            s.front->kind != FrontKind::SlidingDoors)
            return invalid(label + " has a hanging rail and a front of kind " + std::string(toString(s.front->kind)) +
                               "; a hanging rail needs an open section or one behind a Door, DoorPair or SlidingDoors "
                               "front.", g);
        if (!std::isfinite(s.hangingRail->heightFromTop) || s.hangingRail->heightFromTop <= 0)
            return invalid(label + " has a hanging rail " + num(s.hangingRail->heightFromTop) +
                               " mm below the section top; the height must be a positive length.", g);
    }
    if (s.innerDrawers)
        if (auto r = checkInnerDrawers(g, s, label, s.front ? &*s.front : cover); !r) return r;
    if (s.split == SplitDirection::None) {
        if (!s.children.empty())
            return invalid(label + " is a leaf (split 'None') but has " + std::to_string(s.children.size()) +
                               " child sections. Set the split direction or remove the children.", g);
        return {};
    }
    if (!s.dividerRule && s.children.size() < 2)
        return invalid(label + " is split but has " + std::to_string(s.children.size()) +
                           " child section(s); a split needs at least 2.", g);
    if (hasShelves(s))
        return invalid(label + " is split and cannot hold adjustable shelves itself (shelf count " +
                           std::to_string(s.shelfCount) + (s.shelfRule ? ", shelf rule set" : "") +
                           "); put the shelves into its child sections.", g);
    for (std::size_t i = 0; i < s.children.size(); ++i)
        if (auto r = checkTree(g, s.children[i], joinSlot({path, std::to_string(i + 1)}), s.front ? &*s.front : cover); !r)
            return r;
    return {};
}

/// Joint of a divider's edge to `facePart`. `faceShared` = the face part is itself a divider
/// (partition / fixed shelf): it may receive a joint at the same spot from its other face
/// (e.g. fixed shelves at the same height on both sides of a partition), so the job follows
/// the shared-panel rule (gen_hardware.cpp: blind dowels, at most half the board deep).
void corner(Gen& g, std::size_t facePart, std::size_t edgePart, const std::string& edgeSlot, bool faceShared) {
    const JointFastener f = g.def.construction.dividerFastener;
    if (f == JointFastener::None) return;
    Job j;
    j.kind = JobKind::Corner;
    j.instance = "hw.joint." + edgeSlot + "." + g.assembly.parts[facePart].custom.at("furniture.slot");
    j.a = facePart;
    j.b = edgePart;
    j.fastener = f;
    j.sharedPanel = faceShared;
    g.jobs.push_back(std::move(j));
}

core::Result<void> buildShelves(Gen& g, const Section& s, const std::string& path, const Box& box, const Bounds& b) {
    namespace p = param;
    if (!hasShelves(s)) return {};
    const double T = g.v(p::kThickness), clearance = g.v(p::kShelfClearance);
    // INTERIOR DEPTH RULE (sliding doors): shelves start behind the tracks (box.y0) and keep
    // the rear edge of a normal shelf, i.e. they lose the depth taken by the tracks.
    const double setback = std::max(g.v(p::kShelfSetback), box.y0);
    const double shelfDepth = box.y0 > g.v(p::kShelfSetback)
                                  ? std::min(g.v(p::kShelfDepth), g.v(p::kInteriorDepth) - setback)
                                  : g.v(p::kShelfDepth);
    const double height = box.z1 - box.z0, length = box.x1 - box.x0 - 2 * clearance;
    const std::string who = "Section '" + sectionLabel(path) + "' of cabinet '" + g.def.id.str() + "'";
    std::vector<double> offsets; // underside of each shelf above box.z0
    if (s.shelfRule) {
        auto r = spacingOffsets(*s.shelfRule, height, T, limits::kMaxShelvesPerSection,
                                who + " (clear height " + num(height) + " mm, shelves by rule)");
        if (!r) return core::makeError(r.error().code, r.error().message, g.def.id.str());
        offsets = std::move(r).value();
    } else {
        // n shelves of thickness T leave n + 1 equal clear spaces.
        const int n = s.shelfCount;
        const double space = (height - n * T) / (n + 1);
        if (space <= core::kLengthEps)
            return core::makeError(core::ErrorCode::ConstraintViolation,
                                   who + " is " + num(height) + " mm high; " + std::to_string(n) + " shelves of " + num(T) +
                                       " mm need more than " + num(n * T) + " mm. Reduce the shelf count.",
                                   g.def.id.str());
        for (int i = 1; i <= n; ++i) offsets.push_back(i * space + (i - 1) * T);
    }
    if (offsets.empty()) return {};
    if (length <= core::kLengthEps)
        return core::makeError(core::ErrorCode::ConstraintViolation,
                               "Section '" + sectionLabel(path) + "' of cabinet '" + g.def.id.str() + "' is " +
                                   num(box.x1 - box.x0) + " mm wide; with a shelf clearance of " + num(clearance) +
                                   " mm on each side no shelf length remains.",
                               g.def.id.str());
    for (std::size_t k = 0; k < offsets.size(); ++k) {
        const std::string slot = joinSlot({"shelf", path, std::to_string(k + 1)});
        const double z = box.z0 + offsets[k];
        const std::size_t shelf =
            g.addPart(slot, "Shelf", domain::PartRole::Shelf, MaterialRole::Carcass, length, shelfDepth, T,
                      Transform::translation({box.x0 + clearance, setback, z}),
                      Edges{EdgeUse::Visible, EdgeUse::Raw, EdgeUse::Raw, EdgeUse::Raw});
        g.shelfCarriers.emplace_back(shelf, b.left);
        g.shelfCarriers.emplace_back(shelf, b.right);
        if (!g.def.construction.shelfSupports) continue;
        Job j;
        j.kind = JobKind::ShelfPins;
        j.instance = "hw.pins." + slot;
        j.a = shelf;
        j.b = b.left;
        j.c = b.right;
        // Per support: only a divider is limited to the shared-panel depth.
        j.sharedPanel = !b.leftOuter;
        j.sharedC = !b.rightOuter;
        g.jobs.push_back(std::move(j));
    }
    return {};
}

core::Result<void> buildSection(Gen& g, const Section& s, const std::string& path, const Box& outer, const Bounds& b,
                                const Cover& enclosing) {
    namespace p = param;
    Box box = outer;
    if (s.front && s.front->kind == FrontKind::SlidingDoors) {
        auto y0 = buildSlidingDoors(g, *s.front, path, outer, b);
        if (!y0) return y0.error();
        box.y0 = std::max(outer.y0, y0.value());
    } else if (s.front && s.front->kind == FrontKind::ApplianceNiche) {
        if (auto r = buildApplianceNiche(g, *s.front, path, outer, b); !r) return r;
    } else if (s.front) {
        if (auto r = buildFront(g, *s.front, path, outer, b); !r) return r;
    }
    const Cover cover = s.front ? Cover{&*s.front, outer, b, box.y0} : enclosing;
    // Dividers span the usable interior: from box.y0 (0, or behind sliding-door tracks) to the back.
    const double T = g.v(p::kThickness), depth = g.v(p::kInteriorDepth) - box.y0;
    if (s.split == SplitDirection::None) {
        if (s.hangingRail)
            if (auto r = buildHangingRail(g, *s.hangingRail, path, box, b); !r) return r;
        if (s.innerDrawers)
            if (auto r = buildInnerDrawers(g, *s.innerDrawers, path, box, b, cover); !r) return r;
        return buildShelves(g, s, path, box, b);
    }

    const bool vertical = s.split == SplitDirection::Vertical;
    const double extent = vertical ? box.x1 - box.x0 : box.z1 - box.z0;
    std::vector<double> widths; // clear size of each compartment along the split, in order
    if (s.dividerRule) {
        // Dividers by rule: the compartments between them all copy the one template child.
        const std::string what = "Section '" + sectionLabel(path) + "' of cabinet '" + g.def.id.str() + "' (clear " +
                                 (vertical ? "width " : "height ") + num(extent) + " mm, " +
                                 (vertical ? "partitions" : "fixed shelves") + " by rule)";
        auto offsets = spacingOffsets(*s.dividerRule, extent, T, static_cast<int>(limits::kMaxSectionChildren) - 1, what);
        if (!offsets) return core::makeError(offsets.error().code, offsets.error().message, g.def.id.str());
        double start = 0;
        for (const double o : offsets.value()) {
            widths.push_back(o - start);
            start = o + T;
        }
        widths.push_back(extent - start);
    } else {
        const std::size_t count = s.children.size();
        const double available = extent - static_cast<double>(count - 1) * T;
        std::vector<SectionSize> sizes;
        for (const auto& c : s.children) sizes.push_back(c.size);
        const std::string what = "Section '" + sectionLabel(path) + "' of cabinet '" + g.def.id.str() + "' (" +
                                 (vertical ? "width " : "height ") + num(extent) + " mm, " + std::to_string(count - 1) +
                                 (vertical ? " partition(s) of " : " fixed shelf/shelves of ") + num(T) + " mm)";
        if (available <= core::kLengthEps)
            return core::makeError(core::ErrorCode::ConstraintViolation,
                                   what + ": the dividers alone need " + num(static_cast<double>(count - 1) * T) +
                                       " mm; nothing is left for the child sections.",
                                   g.def.id.str());
        auto dist = distribute(g, available, sizes, what);
        if (!dist) return core::makeError(dist.error().code, dist.error().message, g.def.id.str());
        widths = std::move(dist).value();
    }
    const std::size_t n = widths.size();

    // Create all dividers first so that every child knows both of its neighbours.
    std::vector<std::size_t> dividers;
    double pos = vertical ? box.x0 : box.z0;
    std::vector<double> starts;
    for (std::size_t i = 0; i < n; ++i) {
        starts.push_back(pos);
        pos += widths[i];
        if (i + 1 == n) break;
        const std::string k = std::to_string(i + 1);
        if (vertical) {
            const std::string slot = joinSlot({"partition", path, k});
            const std::size_t part =
                g.addPart(slot, "Partition", domain::PartRole::Partition, MaterialRole::Carcass, box.z1 - box.z0, depth, T,
                          Transform::fromAxes(kUp, kBack, {pos + T, box.y0, box.z0}),
                          Edges{EdgeUse::Visible, EdgeUse::Raw, EdgeUse::Raw, EdgeUse::Raw});
            for (const std::size_t f : b.bottom) corner(g, f, part, slot, !b.bottomOuter);
            for (const std::size_t f : b.top) corner(g, f, part, slot, !b.topOuter);
            dividers.push_back(part);
        } else {
            const std::string slot = joinSlot({"fixed_shelf", path, k});
            const std::size_t part =
                g.addPart(slot, "Fixed shelf", domain::PartRole::Shelf, MaterialRole::Carcass, box.x1 - box.x0, depth, T,
                          Transform::translation({box.x0, box.y0, pos}),
                          Edges{EdgeUse::Visible, EdgeUse::Raw, EdgeUse::Raw, EdgeUse::Raw});
            g.shelfCarriers.emplace_back(part, b.left);
            g.shelfCarriers.emplace_back(part, b.right);
            corner(g, b.left, part, slot, !b.leftOuter);
            corner(g, b.right, part, slot, !b.rightOuter);
            dividers.push_back(part);
        }
        pos += T;
    }
    for (std::size_t i = 0; i < n; ++i) {
        Box cb = box;
        Bounds cbnd = b;
        const double a = starts[i], e = starts[i] + widths[i];
        if (vertical) {
            cb.x0 = a;
            cb.x1 = e;
            if (i > 0) { cbnd.left = dividers[i - 1]; cbnd.leftOuter = false; }
            if (i + 1 < n) { cbnd.right = dividers[i]; cbnd.rightOuter = false; }
        } else {
            cb.z0 = a;
            cb.z1 = e;
            if (i > 0) { cbnd.bottom = {dividers[i - 1]}; cbnd.bottomOuter = false; }
            if (i + 1 < n) { cbnd.top = {dividers[i]}; cbnd.topOuter = false; }
        }
        const Section& child = s.dividerRule ? s.children.front() : s.children[i];
        if (auto r = buildSection(g, child, joinSlot({path, std::to_string(i + 1)}), cb, cbnd, cover); !r)
            return r;
    }
    return {};
}

} // namespace

core::Result<void> buildInterior(Gen& g, const Bounds& rootBounds) {
    namespace p = param;
    if (auto r = checkTree(g, g.def.interior, "", nullptr); !r) return r;
    const double T = g.v(p::kThickness);
    const Box box{T, T + g.v(p::kInnerWidth), g.v(p::kInteriorBottom), g.v(p::kInteriorTop)};
    return buildSection(g, g.def.interior, "", box, rootBounds, Cover{});
}

} // namespace fos::furniture::detail
