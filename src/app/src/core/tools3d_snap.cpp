// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/tools3d_snap.hpp"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>
#include <limits>

namespace fos::app {

namespace {

double get(geometry::Vec3 v, int a) { return a == 0 ? v.x : a == 1 ? v.y : v.z; }
void set(geometry::Vec3& v, int a, double value) { (a == 0 ? v.x : a == 1 ? v.y : v.z) = value; }

/// Distance between two boxes (0 when they touch or overlap).
double boxDistance(const geometry::Aabb& a, const geometry::Aabb& b) {
    double sq = 0;
    for (int k = 0; k < 3; ++k) {
        const double gap = std::max({get(b.min, k) - get(a.max, k), get(a.min, k) - get(b.max, k), 0.0});
        sq += gap * gap;
    }
    return std::sqrt(sq);
}

geometry::Aabb shifted(const geometry::Aabb& box, geometry::Vec3 d) { return {box.min + d, box.max + d}; }

double roundToGrid(double value, double grid) { return std::round(value / grid) * grid; }

} // namespace

QString snapTypeText(SnapType type) {
    switch (type) {
    case SnapType::None: return {};
    case SnapType::Grid: return QCoreApplication::translate("fos::app::Snap", "Grid");
    case SnapType::Face: return QCoreApplication::translate("fos::app::Snap", "Face");
    case SnapType::Edge: return QCoreApplication::translate("fos::app::Snap", "Edge");
    case SnapType::Midpoint: return QCoreApplication::translate("fos::app::Snap", "Midpoint");
    case SnapType::Corner: return QCoreApplication::translate("fos::app::Snap", "Corner");
    }
    return {};
}

std::vector<SnapBox> partSnapBoxes(const project::Resolved& resolved, const std::vector<std::string>& excludeItemIds) {
    std::vector<SnapBox> out;
    for (const auto& assembly : resolved.model.assemblies) {
        const std::string itemId = assembly.id.str();
        if (std::find(excludeItemIds.begin(), excludeItemIds.end(), itemId) != excludeItemIds.end()) continue;
        for (const auto& part : assembly.parts) {
            const auto box = part.localBounds().transformed(assembly.placement * part.placement);
            if (box.empty()) continue;
            out.push_back({part.id.str(), itemId, box});
        }
    }
    return out;
}

MoveSnap snapMoveDelta(const geometry::Aabb& moving, geometry::Vec3 rawDelta, const std::vector<SnapBox>& targets,
                       const SnapSettings& settings, std::array<bool, 3> freeAxes) {
    MoveSnap out;
    for (int a = 0; a < 3; ++a)
        if (!freeAxes[static_cast<std::size_t>(a)]) set(rawDelta, a, 0.0);
    out.delta = rawDelta;
    const geometry::Aabb moved = shifted(moving, rawDelta);

    int snapped = 0;
    bool centre = false, gridded = false;
    for (int a = 0; a < 3; ++a) {
        if (!freeAxes[static_cast<std::size_t>(a)]) continue;
        // Moving features in tie-break order: min, max, centre.
        const std::array<double, 3> mine{get(moved.min, a), get(moved.max, a),
                                         (get(moved.min, a) + get(moved.max, a)) / 2};
        double best = std::numeric_limits<double>::infinity();
        std::optional<double> guide;
        bool bestCentre = false;
        const SnapBox* bestTarget = nullptr;
        if (settings.tolerance > 0) {
            for (const auto& t : targets) {
                if (boxDistance(moved, t.box) > settings.tolerance) continue;
                const std::array<double, 3> theirs{get(t.box.min, a), get(t.box.max, a),
                                                   (get(t.box.min, a) + get(t.box.max, a)) / 2};
                for (std::size_t i = 0; i < 3; ++i)
                    for (std::size_t j = 0; j < 3; ++j) {
                        const double corr = theirs[j] - mine[i];
                        if (std::abs(corr) > settings.tolerance || !(std::abs(corr) < std::abs(best))) continue;
                        best = corr;
                        guide = theirs[j];
                        bestCentre = i == 2 || j == 2;
                        bestTarget = &t;
                    }
            }
        }
        if (guide) {
            set(out.delta, a, get(rawDelta, a) + best);
            out.guides[static_cast<std::size_t>(a)] = guide;
            ++snapped;
            centre = centre || bestCentre;
            if (out.partId.empty() && bestTarget) out.partId = bestTarget->partId;
        } else if (settings.grid > 0) {
            const double newMin = roundToGrid(get(moved.min, a), settings.grid);
            set(out.delta, a, newMin - get(moving.min, a));
            gridded = true;
        }
    }
    if (snapped > 0) out.type = centre ? SnapType::Midpoint : snapped == 3 ? SnapType::Corner
                                                             : snapped == 2 ? SnapType::Edge
                                                                            : SnapType::Face;
    else if (gridded) out.type = SnapType::Grid;
    return out;
}

PointSnap snapPlanePoint(geometry::Vec3 raw, int planeAxis, const std::vector<SnapBox>& targets,
                         const SnapSettings& settings) {
    PointSnap out{raw, SnapType::None, {}};
    const double tol = settings.tolerance;
    auto inPlaneDistance = [&](geometry::Vec3 p) {
        double sq = 0;
        for (int k = 0; k < 3; ++k)
            if (k != planeAxis) sq += (get(p, k) - get(raw, k)) * (get(p, k) - get(raw, k));
        return std::sqrt(sq);
    };
    auto onPlane = [&](geometry::Vec3 p) {
        if (planeAxis >= 0 && planeAxis < 3) set(p, planeAxis, get(raw, planeAxis));
        return p;
    };
    if (tol > 0) {
        // 1. Points: corners, then edge midpoints and face centres.
        double best = std::numeric_limits<double>::infinity();
        for (const auto& t : targets) {
            const geometry::Vec3 lo = t.box.min, hi = t.box.max, mid = t.box.center();
            for (int i = 0; i < 27; ++i) {
                const int c[3] = {i % 3, (i / 3) % 3, i / 9}; // 0 = min, 1 = max, 2 = centre
                const int centres = (c[0] == 2) + (c[1] == 2) + (c[2] == 2);
                if (centres == 3) continue; // box centre is not a snap point
                geometry::Vec3 p;
                for (int k = 0; k < 3; ++k) set(p, k, c[k] == 0 ? get(lo, k) : c[k] == 1 ? get(hi, k) : get(mid, k));
                const SnapType type = centres == 0 ? SnapType::Corner : SnapType::Midpoint;
                const double d = inPlaneDistance(p);
                if (d > tol) continue;
                // Any corner in tolerance beats every midpoint (endpoint priority: on an 18 mm
                // edge face the midpoint of the short edge is always close to the corner a
                // user aims at); among points of one type the nearest wins.
                const bool better = (type == SnapType::Corner && out.type != SnapType::Corner) ||
                                    (type == out.type && d < best - 1e-9) || out.type == SnapType::None;
                if (!better) continue;
                best = d;
                out = {onPlane(p), type, t.partId};
            }
        }
        if (out.type != SnapType::None) return out;
        // 2. Alignment with box planes of nearby parts.
        bool aligned = false;
        for (int k = 0; k < 3; ++k) {
            if (k == planeAxis) continue;
            double bestCorr = std::numeric_limits<double>::infinity();
            for (const auto& t : targets) {
                // In-plane nearness (the box projected onto the drawing plane, as the corners
                // above): a panel drawn in a plane away from the others still lines up with
                // their edges.
                geometry::Vec3 q = raw;
                if (planeAxis >= 0 && planeAxis < 3)
                    set(q, planeAxis, std::clamp(get(raw, planeAxis), get(t.box.min, planeAxis), get(t.box.max, planeAxis)));
                if (boxDistance(geometry::Aabb{q, q}, t.box) > tol) continue;
                for (double v : {get(t.box.min, k), get(t.box.max, k)}) {
                    const double corr = v - get(raw, k);
                    if (std::abs(corr) <= tol && std::abs(corr) < std::abs(bestCorr)) {
                        bestCorr = corr;
                        if (out.partId.empty()) out.partId = t.partId;
                    }
                }
            }
            if (std::isfinite(bestCorr)) {
                set(out.point, k, get(raw, k) + bestCorr);
                aligned = true;
            } else if (settings.grid > 0) {
                set(out.point, k, roundToGrid(get(raw, k), settings.grid));
            }
        }
        if (aligned) {
            out.type = SnapType::Edge;
            return out;
        }
        out.partId.clear();
    }
    if (settings.grid > 0) {
        for (int k = 0; k < 3; ++k)
            if (k != planeAxis) set(out.point, k, roundToGrid(get(raw, k), settings.grid));
        out.type = SnapType::Grid;
    }
    return out;
}

} // namespace fos::app
