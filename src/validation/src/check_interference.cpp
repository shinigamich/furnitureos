// SPDX-License-Identifier: AGPL-3.0-only
/// Checks 3 (part interference within an assembly, groove engagement) and 4 (between assemblies).
#include "detail.hpp"

#include "fos/machining/face.hpp"
#include "fos/validation/obb.hpp"
#include "shape_interference.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <optional>

namespace fos::validation::detail {
namespace {
using core::Severity;
using geometry::Aabb;
using geometry::Vec3;

struct Item {
    const domain::Assembly* assembly;
    const domain::Part* part;
    std::size_t group; ///< Assembly index (pairs of the same group are skipped in cross mode).
    Obb obb;
    Aabb box;
    bool aligned;
    geometry::Transform frame;     ///< Part frame -> the frame of the test.
    const ShapeSolid* solid = nullptr; ///< Contoured part prepared for the exact test.
    std::vector<Obb> pieces;           ///< Bent part (ADR-0009): one box per tessellated piece.
};

/// Chord tolerance of the pieces of bent parts (mm): each piece box encloses its piece of the bent
/// body exactly on the convex side and by at most the chord sagitta beyond it on the concave side.
constexpr double kBentPieceTolerance = 0.05;

/// Oriented boxes (in the test frame, `toFrame` = part frame -> test frame) covering a bent
/// part: per span between two stations, the box of both end sections and the mid section in the
/// mid section's frame. Empty for parts that are not bent.
std::vector<Obb> bentPieces(const domain::Part& p, const geometry::Transform& toFrame) {
    std::vector<Obb> out;
    if (!domain::isBent(p)) return out;
    const domain::PartBend& b = *p.bend;
    const auto st = domain::bendStations(b, p.length, p.thickness, kBentPieceTolerance);
    for (std::size_t i = 0; i + 1 < st.size(); ++i) {
        const geometry::Transform mid = domain::bendSectionFrame(b, p.length, p.thickness, (st[i] + st[i + 1]) / 2);
        const geometry::Transform inv = mid.inverse();
        Aabb local;
        for (const double s : {st[i], st[i + 1]}) {
            const geometry::Transform f = domain::bendSectionFrame(b, p.length, p.thickness, s);
            for (int k = 0; k < 4; ++k)
                local.expand(inv.applyPoint(f.applyPoint({0, (k & 1) ? p.width : 0.0, (k & 2) ? p.thickness : 0.0})));
        }
        for (int k = 0; k < 4; ++k) local.expand(Vec3{0, (k & 1) ? p.width : 0.0, (k & 2) ? p.thickness : 0.0});
        out.push_back(makeObb(local, toFrame * mid));
    }
    return out;
}

/// Deepest overlap between the pieces of two items (an item without pieces is its own box);
/// `intersects` false when no pair of pieces shares volume.
ObbOverlap bentOverlap(const Item& x, const Item& y, double tol) {
    const std::vector<Obb> ownX{x.obb}, ownY{y.obb};
    const auto& px = x.pieces.empty() ? ownX : x.pieces;
    const auto& py = y.pieces.empty() ? ownY : y.pieces;
    ObbOverlap best;
    for (const Obb& a : px)
        for (const Obb& b : py) {
            const ObbOverlap r = intersectObb(a, b, tol);
            if (r.intersects && (!best.intersects || r.depth > best.depth)) best = r;
        }
    return best;
}

/// Prepared shapes of `parts` (index-aligned), empty when exact shape tests are off.
std::vector<std::optional<ShapeSolid>> prepareShapes(const std::vector<const domain::Part*>& parts, bool enabled) {
    std::vector<std::optional<ShapeSolid>> out(parts.size());
    if (!enabled) return out;
    for (std::size_t i = 0; i < parts.size(); ++i)
        if (parts[i]->shape) out[i] = makeShapeSolid(*parts[i]);
    return out;
}

/// Exact-outline verdict for a box-interfering pair (README, check 3). Returns nullopt when
/// neither part is contoured or the test is undecided (box result stands).
std::optional<ShapeOverlap> refine(const Item& x, const Item& y, double tol, const ObbOverlap& r,
                                   ValidationStats& st) {
    if (!x.solid && !y.solid) return std::nullopt;
    ++st.shapedPairsRefined;
    const ShapeOverlap s = refineShapeOverlap(*x.part, x.frame, x.solid, *y.part, y.frame, y.solid, tol, r.depth);
    if (!s.decided) return std::nullopt;
    if (!s.intersects) ++st.shapedPairsCleared;
    return s;
}

/// "by 10 mm (largest material thickness ...; box test: 118 mm along Z)".
std::string byShape(const ShapeOverlap& s, const ObbOverlap& r) {
    return std::string(s.depthIsLowerBound ? "at least " : "") + num(s.depth) +
           " mm (diameter of the largest ball that fits into the material shared by the exact outlines; box test: " +
           num(r.depth) + " mm along " + axisName(r.axis) + ")";
}

/// Sweep and prune along X. Calls `narrow(a, b)` for every pair whose boxes overlap (by more
/// than `tol` on all three axes); `counted(a, b)` tells which pairs take part at all.
template <class Counted, class Narrow>
void sweep(const std::vector<Item>& items, double tol, std::size_t& broad, Counted counted, Narrow narrow) {
    std::vector<std::size_t> order(items.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(),
                     [&](std::size_t a, std::size_t b) { return items[a].box.min.x < items[b].box.min.x; });
    for (std::size_t k = 0; k < order.size(); ++k) {
        const Item& a = items[order[k]];
        for (std::size_t m = k + 1; m < order.size(); ++m) {
            const Item& b = items[order[m]];
            if (b.box.min.x >= a.box.max.x - tol) break; // sorted: no later box can overlap along X
            if (!counted(a, b)) continue;
            ++broad;
            if (!a.box.overlaps(b.box, tol)) continue;
            // Keep the original part order inside the pair for deterministic messages.
            if (order[k] < order[m]) narrow(a, b);
            else narrow(b, a);
        }
    }
}

/// The part that "penetrates": the one with the larger extent along the penetration axis
/// (a shelf end entering a side panel), ties -> the first of the pair.
std::pair<const Item*, const Item*> penetrator(const Item& a, const Item& b, Vec3 axis) {
    if (projectedExtent(b.obb, axis) > projectedExtent(a.obb, axis) + core::kLengthEps) return {&b, &a};
    return {&a, &b};
}

/// Swept volume of a straight, axis-parallel (in face coordinates) groove, in the assembly
/// frame: centre line +- width/2 across, no extension beyond the end points, depth measured
/// from the face surface. Empty when the groove is not axis-parallel or not well formed.
Aabb grooveBox(const domain::Part& p, const domain::Groove& g) {
    Aabb box;
    const double eps = core::kLengthEps;
    if (!finite(g.u1) || !finite(g.v1) || !finite(g.u2) || !finite(g.v2) || !(g.width > 0) || !(g.depth > 0) ||
        !finite(g.width) || !finite(g.depth))
        return box;
    double u0, u1, v0, v1;
    if (std::fabs(g.v1 - g.v2) <= eps) {
        u0 = std::min(g.u1, g.u2), u1 = std::max(g.u1, g.u2), v0 = g.v1 - g.width / 2, v1 = g.v1 + g.width / 2;
    } else if (std::fabs(g.u1 - g.u2) <= eps) {
        v0 = std::min(g.v1, g.v2), v1 = std::max(g.v1, g.v2), u0 = g.u1 - g.width / 2, u1 = g.u1 + g.width / 2;
    } else {
        return box;
    }
    for (int i = 0; i < 8; ++i)
        box.expand(machining::faceToAssembly(p, g.face, (i & 1) ? u1 : u0, (i & 2) ? v1 : v0, (i & 4) ? g.depth : 0.0));
    return box;
}

struct GrooveMatch {
    bool engaged = false;  ///< The overlap shares volume with a groove of one of the parts.
    bool inside = false;   ///< ... and lies completely inside it (within grooveFitTolerance).
    const Item* carrier = nullptr;
    const domain::Operation* op = nullptr;
    double excess = 0;     ///< Largest protrusion beyond the groove box.
    int excessAxis = 0;
};

GrooveMatch matchGroove(const Item& a, const Item& b, double fitTol) {
    GrooveMatch best;
    if (!a.aligned || !b.aligned) return best;
    Aabb inter;
    inter.min = {std::max(a.box.min.x, b.box.min.x), std::max(a.box.min.y, b.box.min.y),
                 std::max(a.box.min.z, b.box.min.z)};
    inter.max = {std::min(a.box.max.x, b.box.max.x), std::min(a.box.max.y, b.box.max.y),
                 std::min(a.box.max.z, b.box.max.z)};
    for (const Item* carrier : {&a, &b}) {
        for (const auto& op : carrier->part->operations) {
            const auto* g = std::get_if<domain::Groove>(&op.shape);
            if (!g) continue;
            const Aabb gb = grooveBox(*carrier->part, *g);
            if (gb.empty() || !gb.overlaps(inter)) continue;
            const double lo[3] = {gb.min.x - inter.min.x, gb.min.y - inter.min.y, gb.min.z - inter.min.z};
            const double hi[3] = {inter.max.x - gb.max.x, inter.max.y - gb.max.y, inter.max.z - gb.max.z};
            double excess = 0;
            int axis = 0;
            for (int i = 0; i < 3; ++i) {
                const double e = std::max(lo[i], hi[i]);
                if (e > excess) excess = e, axis = i;
            }
            if (!best.engaged || excess < best.excess) {
                best.engaged = true;
                best.carrier = carrier;
                best.op = &op;
                best.excess = excess;
                best.excessAxis = axis;
                best.inside = excess <= fitTol;
            }
        }
    }
    return best;
}

std::string by(const ObbOverlap& r) { return num(r.depth) + " mm along " + axisName(r.axis); }
} // namespace

void checkPartInterference(Context& c) {
    const ValidationOptions& o = c.options;
    ValidationStats& st = c.report.stats;
    const double tol = std::max(o.interferenceTolerance, core::kLengthEps);
    for (const auto& a : c.model.assemblies) {
        const std::size_t n = a.parts.size();
        st.possiblePartPairs += n * (n > 0 ? n - 1 : 0) / 2;
        std::vector<const domain::Part*> usable;
        for (const auto& p : a.parts)
            if (validSize(p) && validPlacement(p.placement)) usable.push_back(&p); // others: part check
        const auto shapes = prepareShapes(usable, o.exactShapeInterference);
        std::vector<Item> items;
        for (std::size_t i = 0; i < usable.size(); ++i) {
            const domain::Part& p = *usable[i];
            items.push_back({&a, &p, 0, makeObb(p.localBounds(), p.placement), p.bounds(),
                             axisAligned(p.placement) && !domain::isBent(p), p.placement,
                             shapes[i] ? &*shapes[i] : nullptr, bentPieces(p, p.placement)});
        }
        auto narrow = [&](const Item& x, const Item& y) {
            ++st.partPairsTested;
            ObbOverlap r = intersectObb(x.obb, y.obb, tol);
            if (!r.intersects) return;
            const bool bent = !x.pieces.empty() || !y.pieces.empty();
            if (bent && !(r = bentOverlap(x, y, tol)).intersects) return; // e.g. a shelf inside the curve
            const auto exact = bent ? std::nullopt : refine(x, y, tol, r, st);
            if (exact && !exact->intersects) return; // e.g. a post passing through a cut-out
            const GrooveMatch g = matchGroove(x, y, std::max(o.grooveFitTolerance, 0.0));
            if (g.inside) {
                ++st.grooveEngagementsAllowed;
                return;
            }
            const std::string aid = a.id.str();
            if (g.engaged) {
                const Item* inGroove = g.carrier == &x ? &y : &x;
                const std::string axis(1, static_cast<char>('X' + g.excessAxis));
                c.add(Severity::Error, "validation.interference.outside_groove",
                      label(*inGroove->part) + " engages groove '" + g.op->id.str() + "' of " + label(*g.carrier->part) +
                          " but sticks out of the groove by " + num(g.excess) + " mm along " + axis +
                          " (groove fit tolerance " + num(o.grooveFitTolerance) + " mm).",
                      inGroove->part->id.str(), aid, inGroove->part->id.str(),
                      {g.carrier->part->id.str(), g.op->id.str()});
                return;
            }
            const auto [pen, other] = penetrator(x, y, r.axis);
            c.add(Severity::Error, "validation.interference.parts",
                  label(*pen->part) + " penetrates " + label(*other->part) + " by " +
                      (exact ? byShape(*exact, r) : by(r)) + ".",
                  pen->part->id.str(),
                  aid, pen->part->id.str(), {other->part->id.str()});
        };
        sweep(items, tol, st.broadPhaseChecks, [](const Item&, const Item&) { return true; }, narrow);
    }
}

void checkAssemblyInterference(Context& c) {
    const ValidationOptions& o = c.options;
    ValidationStats& st = c.report.stats;
    const double tol = std::max(o.interferenceTolerance, core::kLengthEps);
    const auto& as = c.model.assemblies;
    std::size_t before = 0;
    for (const auto& a : as) {
        st.possibleCrossAssemblyPartPairs += before * a.parts.size();
        before += a.parts.size();
    }
    std::vector<const domain::Part*> usable;
    std::vector<std::size_t> owner;
    for (std::size_t ai = 0; ai < as.size(); ++ai) {
        const auto& a = as[ai];
        if (!validPlacement(a.placement)) continue;
        for (const auto& p : a.parts)
            if (validSize(p) && validPlacement(p.placement)) usable.push_back(&p), owner.push_back(ai);
    }
    const auto shapes = prepareShapes(usable, o.exactShapeInterference);
    std::vector<Item> items;
    for (std::size_t i = 0; i < usable.size(); ++i) {
        const auto& a = as[owner[i]];
        const domain::Part& p = *usable[i];
        const geometry::Transform t = a.placement * p.placement;
        items.push_back({&a, &p, owner[i], makeObb(p.localBounds(), t), p.localBounds().transformed(t), false, t,
                         shapes[i] ? &*shapes[i] : nullptr, bentPieces(p, t)});
    }
    auto counted = [](const Item& x, const Item& y) { return x.group != y.group; };
    auto narrow = [&](const Item& x, const Item& y) {
        ++st.crossAssemblyPartPairsTested;
        ObbOverlap r = intersectObb(x.obb, y.obb, tol);
        if (!r.intersects) return;
        const bool bent = !x.pieces.empty() || !y.pieces.empty();
        if (bent && !(r = bentOverlap(x, y, tol)).intersects) return;
        const auto exact = bent ? std::nullopt : refine(x, y, tol, r, st);
        if (exact && !exact->intersects) return;
        const auto [pen, other] = penetrator(x, y, r.axis);
        c.add(o.assemblyInterferenceSeverity, "validation.interference.assemblies",
              label(*pen->part) + " of " + label(*pen->assembly) + " penetrates " + label(*other->part) + " of " +
                  label(*other->assembly) + " by " + (exact ? byShape(*exact, r) : by(r)) + " (project frame).",
              pen->part->id.str(), pen->assembly->id.str(), pen->part->id.str(),
              {other->part->id.str(), other->assembly->id.str()});
    };
    sweep(items, tol, st.crossAssemblyBroadPhaseChecks, counted, narrow);
    checkProfileInterference(c); // ADR-0010: no findings for models without profiles
}

} // namespace fos::validation::detail
