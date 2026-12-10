// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/drawings/drafting_modify.hpp"

#include "drafting_internal.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <type_traits>

namespace fos::drawings {
namespace {

constexpr double kEps = 1e-9;
constexpr double kLenEps = 1e-6; ///< Paper mm: pieces shorter than this are dropped.
constexpr double kAngEps = 1e-7; ///< Degrees.

core::Error invalid(std::string message) { return core::makeError(core::ErrorCode::InvalidArgument, std::move(message)); }

double norm360(double a) noexcept {
    a = std::fmod(a, 360.0);
    if (a < 0) a += 360.0;
    if (a >= 360.0) a -= 360.0;
    return a;
}
/// Counter-clockwise sweep of an arc (0 means a full turn, as in the renderer).
double sweepOf(double startDeg, double endDeg) noexcept {
    const double s = norm360(endDeg - startDeg);
    return s <= 1e-12 ? 360.0 : s;
}
/// Counter-clockwise angle from the arc start to `angleDeg`, in [0, 360).
double alongArc(double angleDeg, double startDeg) noexcept { return norm360(angleDeg - startDeg); }
bool onArcSweep(double angleDeg, double startDeg, double endDeg) noexcept {
    return alongArc(angleDeg, startDeg) <= sweepOf(startDeg, endDeg) + kAngEps;
}

Vec2 unit(Vec2 v) noexcept {
    const double l = length(v);
    return l > kEps ? v * (1.0 / l) : Vec2{};
}
Vec2 leftNormal(Vec2 d) noexcept { return {-d.y, d.x}; }

DraftPoint freePoint(Vec2 p) { return DraftPoint{p, std::nullopt}; }

/// Parameters t of the points p + t * d (t unrestricted) that lie on a cutting edge.
std::vector<double> lineHits(Vec2 p, Vec2 d, const DraftSheetRender& render, const std::string& skipId) {
    std::vector<double> out;
    for (const SnapSegment& s : render.segments) {
        if (!skipId.empty() && s.entityId == skipId) continue;
        const Vec2 e = s.b - s.a;
        const double denom = cross(d, e);
        if (std::abs(denom) < kEps * std::max(1.0, length(d) * length(e))) continue;
        const double t = cross(s.a - p, e) / denom;
        const double u = cross(s.a - p, d) / denom;
        if (u >= -kEps && u <= 1.0 + kEps) out.push_back(t);
    }
    const double dd = dot(d, d);
    if (dd < kEps) return out;
    for (const SnapCircle& c : render.circles) {
        if (!skipId.empty() && c.entityId == skipId) continue;
        const Vec2 f = p - c.center;
        const double b = 2.0 * dot(f, d);
        const double cc = dot(f, f) - c.radius * c.radius;
        const double disc = b * b - 4.0 * dd * cc;
        if (disc < -kEps) continue;
        const double sq = std::sqrt(std::max(0.0, disc));
        for (const double t : {(-b - sq) / (2.0 * dd), (-b + sq) / (2.0 * dd)}) {
            const Vec2 q = p + d * t;
            if (!c.full && !onArcSweep(detail::angleDegOf(q - c.center), c.startDeg, c.endDeg)) continue;
            out.push_back(t);
            if (sq <= 0) break;
        }
    }
    return out;
}

/// Angles (degrees, [0, 360)) of the points of circle (centre, radius) on a cutting edge.
std::vector<double> circleHits(Vec2 centre, double radius, const DraftSheetRender& render, const std::string& skipId) {
    std::vector<double> out;
    for (const SnapSegment& s : render.segments) {
        if (!skipId.empty() && s.entityId == skipId) continue;
        const Vec2 d = s.b - s.a;
        const double dd = dot(d, d);
        if (dd < kEps) continue;
        const Vec2 f = s.a - centre;
        const double b = 2.0 * dot(f, d);
        const double cc = dot(f, f) - radius * radius;
        const double disc = b * b - 4.0 * dd * cc;
        if (disc < -kEps) continue;
        const double sq = std::sqrt(std::max(0.0, disc));
        for (const double t : {(-b - sq) / (2.0 * dd), (-b + sq) / (2.0 * dd)}) {
            if (t < -kEps || t > 1.0 + kEps) continue;
            out.push_back(norm360(detail::angleDegOf(s.a + d * t - centre)));
            if (sq <= 0) break;
        }
    }
    for (const SnapCircle& c : render.circles) {
        if (!skipId.empty() && c.entityId == skipId) continue;
        const Vec2 between = c.center - centre;
        const double dist = length(between);
        if (dist < kEps) continue; // concentric: no crossing
        if (dist > radius + c.radius + kEps || dist < std::abs(radius - c.radius) - kEps) continue;
        const double a = (radius * radius - c.radius * c.radius + dist * dist) / (2.0 * dist);
        const double h = std::sqrt(std::max(0.0, radius * radius - a * a));
        const Vec2 ux = between * (1.0 / dist);
        const Vec2 base = centre + ux * a;
        for (const double sign : {1.0, -1.0}) {
            const Vec2 q = base + leftNormal(ux) * (sign * h);
            if (!c.full && !onArcSweep(detail::angleDegOf(q - c.center), c.startDeg, c.endDeg)) continue;
            out.push_back(norm360(detail::angleDegOf(q - centre)));
            if (h <= 0) break;
        }
    }
    return out;
}

struct Located {
    DraftSheet* sheet = nullptr;
    DraftEntity* entity = nullptr;
};

core::Result<Located> locate(DraftDocument& doc, std::size_t sheetIndex, const std::string& id) {
    if (sheetIndex >= doc.sheets.size())
        return core::makeError(core::ErrorCode::NotFound, "No drawing sheet " + std::to_string(sheetIndex + 1));
    DraftSheet& sheet = doc.sheets[sheetIndex];
    DraftEntity* e = findEntity(sheet, id);
    if (e == nullptr) return core::makeError(core::ErrorCode::NotFound, "No drawing object '" + id + "'");
    return Located{&sheet, e};
}

/// Appends a new entity (style of `like`) and records it.
std::string appendLike(DraftDocument& doc, DraftSheet& sheet, const DraftStyle& style, DraftShape shape,
                       ModifyResult& result) {
    DraftEntity e{nextId(doc, "e"), style, std::move(shape)};
    const std::string id = e.id;
    // `sheet` belongs to `doc`; push after computing the id so nextId sees the earlier ones.
    sheet.entities.push_back(std::move(e));
    result.added.push_back(id);
    return id;
}

/// Resolved polyline points.
std::vector<Vec2> resolvedPoints(const DraftPolyline& pl, const DraftSheetRender& render) {
    std::vector<Vec2> out;
    out.reserve(pl.points.size());
    for (const DraftPoint& p : pl.points) out.push_back(resolvedPoint(p, render));
    return out;
}

std::size_t segmentCount(const DraftPolyline& pl) noexcept {
    const std::size_t n = pl.points.size();
    if (n < 2) return 0;
    return pl.closed && n > 2 ? n : n - 1;
}

/// Index of the polyline segment nearest to `p` and the parameter of the foot point on it.
std::pair<std::size_t, double> nearestSegment(const std::vector<Vec2>& pts, std::size_t segments, Vec2 p) {
    std::size_t best = 0;
    double bestD = std::numeric_limits<double>::infinity(), bestT = 0;
    for (std::size_t i = 0; i < segments; ++i) {
        const Vec2 a = pts[i], b = pts[(i + 1) % pts.size()];
        const Vec2 d = b - a;
        const double dd = dot(d, d);
        const double t = dd < kEps ? 0.0 : std::clamp(dot(p - a, d) / dd, 0.0, 1.0);
        const double dist = length(a + d * t - p);
        if (dist < bestD - 1e-12) {
            bestD = dist;
            best = i;
            bestT = t;
        }
    }
    return {best, bestT};
}

/// Intersection of the infinite lines p + s*u and q + t*v.
std::optional<Vec2> lineLine(Vec2 p, Vec2 u, Vec2 q, Vec2 v) noexcept {
    const double denom = cross(u, v);
    if (std::abs(denom) < 1e-12) return std::nullopt;
    const double s = cross(q - p, v) / denom;
    return p + u * s;
}

// --- offset --------------------------------------------------------------------------------

std::vector<Vec2> offsetPolyline(const std::vector<Vec2>& pts, bool closed, double signedDist) {
    const std::size_t n = pts.size();
    const std::size_t segs = closed && n > 2 ? n : n - 1;
    struct Seg {
        Vec2 a, b, d;
    };
    std::vector<Seg> off;
    off.reserve(segs);
    for (std::size_t i = 0; i < segs; ++i) {
        const Vec2 a = pts[i], b = pts[(i + 1) % n];
        const Vec2 d = unit(b - a);
        const Vec2 o = leftNormal(d) * signedDist;
        off.push_back({a + o, b + o, d});
    }
    auto join = [&](const Seg& s1, const Seg& s2) {
        if (s1.d == Vec2{} ) return s2.a;
        if (s2.d == Vec2{}) return s1.b;
        if (const auto x = lineLine(s1.a, s1.d, s2.a, s2.d)) return *x;
        return s1.b; // parallel (collinear) neighbours
    };
    std::vector<Vec2> out(n);
    if (closed && n > 2) {
        for (std::size_t i = 0; i < n; ++i) out[i] = join(off[(i + segs - 1) % segs], off[i]);
    } else {
        out[0] = off.front().a;
        out[n - 1] = off.back().b;
        for (std::size_t i = 1; i + 1 < n; ++i) out[i] = join(off[i - 1], off[i]);
    }
    return out;
}

// --- trim ----------------------------------------------------------------------------------

/// Neighbours of `x` among sorted unique values `hits`: the largest < x and smallest > x.
std::pair<std::optional<double>, std::optional<double>> around(const std::vector<double>& hits, double x, double eps) {
    std::optional<double> lo, hi;
    for (const double h : hits) {
        if (h < x - eps && (!lo || h > *lo)) lo = h;
        if (h > x + eps && (!hi || h < *hi)) hi = h;
    }
    return {lo, hi};
}

std::vector<double> sortedUnique(std::vector<double> v, double eps) {
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end(), [eps](double a, double b) { return std::abs(a - b) <= eps; }), v.end());
    return v;
}

/// Points of a polyline path between path parameters [from, to] (segment index + fraction).
std::vector<Vec2> pathPiece(const std::vector<Vec2>& pts, double from, double to) {
    const std::size_t n = pts.size();
    auto at = [&](double param) {
        const std::size_t i = std::min<std::size_t>(static_cast<std::size_t>(std::floor(param)), n - 1);
        const double f = param - static_cast<double>(i);
        if (f <= 0) return pts[i % n];
        return pts[i % n] + (pts[(i + 1) % n] - pts[i % n]) * f;
    };
    std::vector<Vec2> out{at(from)};
    for (double k = std::floor(from) + 1; k < to - 1e-12; k += 1.0) out.push_back(pts[static_cast<std::size_t>(k) % n]);
    out.push_back(at(to));
    return out;
}

double pathLength(const std::vector<Vec2>& piece) {
    double l = 0;
    for (std::size_t i = 0; i + 1 < piece.size(); ++i) l += length(piece[i + 1] - piece[i]);
    return l;
}

DraftPolyline freePolyline(const std::vector<Vec2>& pts, bool closed) {
    DraftPolyline pl;
    pl.closed = closed;
    for (const Vec2& p : pts) pl.points.push_back(freePoint(p));
    return pl;
}

} // namespace

// =============================================================================================

core::Result<ModifyResult> offsetEntity(DraftDocument& doc, std::size_t sheetIndex, const DraftSheetRender& render,
                                        const std::string& entityId, double distance, Vec2 sidePoint) {
    if (!std::isfinite(distance) || distance <= 0) return invalid("Offset distance must be greater than 0");
    auto loc = locate(doc, sheetIndex, entityId);
    if (!loc) return loc.error();
    const DraftEntity& e = *loc.value().entity;
    std::optional<DraftShape> shape;
    if (const auto* l = std::get_if<DraftLine>(&e.shape)) {
        const Vec2 a = resolvedPoint(l->a, render), b = resolvedPoint(l->b, render);
        const Vec2 d = unit(b - a);
        if (d == Vec2{}) return invalid("The line has no length");
        const Vec2 n = leftNormal(d);
        const double side = dot(sidePoint - a, n) >= 0 ? 1.0 : -1.0;
        const Vec2 o = n * (side * distance);
        shape = DraftLine{freePoint(a + o), freePoint(b + o)};
    } else if (const auto* pl = std::get_if<DraftPolyline>(&e.shape)) {
        const std::vector<Vec2> pts = resolvedPoints(*pl, render);
        const std::size_t segs = segmentCount(*pl);
        if (segs == 0) return invalid("The polyline has no segments");
        const auto [i, t] = nearestSegment(pts, segs, sidePoint);
        (void)t;
        const Vec2 d = unit(pts[(i + 1) % pts.size()] - pts[i]);
        const double side = dot(sidePoint - pts[i], leftNormal(d)) >= 0 ? 1.0 : -1.0;
        shape = freePolyline(offsetPolyline(pts, pl->closed, side * distance), pl->closed);
    } else if (const auto* c = std::get_if<DraftCircle>(&e.shape)) {
        const Vec2 ctr = resolvedPoint(c->center, render);
        const double r = length(sidePoint - ctr) < c->radius ? c->radius - distance : c->radius + distance;
        if (r <= kLenEps) return invalid("The offset distance is larger than the radius");
        shape = DraftCircle{c->center, r};
    } else if (const auto* a = std::get_if<DraftArc>(&e.shape)) {
        const Vec2 ctr = resolvedPoint(a->center, render);
        const double r = length(sidePoint - ctr) < a->radius ? a->radius - distance : a->radius + distance;
        if (r <= kLenEps) return invalid("The offset distance is larger than the radius");
        shape = DraftArc{a->center, r, a->startDeg, a->endDeg};
    } else {
        return invalid("Only lines, polylines, circles and arcs can be offset");
    }
    ModifyResult result;
    const DraftStyle style = e.style;
    appendLike(doc, *loc.value().sheet, style, std::move(*shape), result);
    return result;
}

core::Result<ModifyResult> trimEntity(DraftDocument& doc, std::size_t sheetIndex, const DraftSheetRender& render,
                                      const std::string& entityId, Vec2 pick) {
    auto loc = locate(doc, sheetIndex, entityId);
    if (!loc) return loc.error();
    DraftSheet& sheet = *loc.value().sheet;
    DraftEntity& e = *loc.value().entity;
    const DraftStyle style = e.style;
    ModifyResult result;
    const std::string noCrossing = "Nothing crosses this object: there is nothing to trim to";

    if (auto* l = std::get_if<DraftLine>(&e.shape)) {
        const Vec2 a = resolvedPoint(l->a, render), b = resolvedPoint(l->b, render);
        const Vec2 d = b - a;
        const double dd = dot(d, d);
        if (dd < kEps) return invalid("The line has no length");
        std::vector<double> hits;
        for (const double t : lineHits(a, d, render, e.id))
            if (t > kLenEps / std::sqrt(dd) && t < 1.0 - kLenEps / std::sqrt(dd)) hits.push_back(t);
        hits = sortedUnique(std::move(hits), 1e-9);
        if (hits.empty()) return invalid(noCrossing);
        const double tp = std::clamp(dot(pick - a, d) / dd, 0.0, 1.0);
        const auto [lo, hi] = around(hits, tp, 0.0);
        if (lo && hi) {
            const DraftPoint endB = l->b;
            l->b = freePoint(a + d * *lo);
            result.changed.push_back(e.id);
            appendLike(doc, sheet, style, DraftLine{freePoint(a + d * *hi), endB}, result);
        } else if (lo) {
            l->b = freePoint(a + d * *lo);
            result.changed.push_back(e.id);
        } else if (hi) {
            l->a = freePoint(a + d * *hi);
            result.changed.push_back(e.id);
        } else {
            return invalid(noCrossing);
        }
        return result;
    }

    if (auto* c = std::get_if<DraftCircle>(&e.shape)) {
        const Vec2 ctr = resolvedPoint(c->center, render);
        const std::vector<double> hits = sortedUnique(circleHits(ctr, c->radius, render, e.id), kAngEps);
        if (hits.size() < 2) return invalid("A circle needs two crossings to be trimmed");
        const double ap = norm360(detail::angleDegOf(pick - ctr));
        // The removed piece runs from the last crossing at or before the pick to the first one
        // after it (counter-clockwise, wrapping); the arc that stays is the rest of the circle.
        double before = hits.back(), after = hits.front();
        for (const double h : hits)
            if (h <= ap) before = h;
        for (auto it = hits.rbegin(); it != hits.rend(); ++it)
            if (*it > ap) after = *it;
        DraftArc arc{c->center, c->radius, norm360(after), norm360(before)};
        e.shape = arc;
        result.changed.push_back(e.id);
        return result;
    }

    if (auto* a = std::get_if<DraftArc>(&e.shape)) {
        const Vec2 ctr = resolvedPoint(a->center, render);
        const double sweep = sweepOf(a->startDeg, a->endDeg);
        std::vector<double> hits; // counter-clockwise angle from the start
        for (const double h : circleHits(ctr, a->radius, render, e.id)) {
            const double s = alongArc(h, a->startDeg);
            if (s > kAngEps && s < sweep - kAngEps) hits.push_back(s);
        }
        hits = sortedUnique(std::move(hits), kAngEps);
        if (hits.empty()) return invalid(noCrossing);
        double sp = alongArc(norm360(detail::angleDegOf(pick - ctr)), a->startDeg);
        if (sp > sweep) sp = sp - sweep < 360.0 - sp ? sweep : 0.0; // pick beyond an end
        const auto [lo, hi] = around(hits, sp, 0.0);
        const double start = a->startDeg;
        if (lo && hi) {
            const double end = a->endDeg;
            a->endDeg = norm360(start + *lo);
            result.changed.push_back(e.id);
            appendLike(doc, sheet, style, DraftArc{a->center, a->radius, norm360(start + *hi), end}, result);
        } else if (lo) {
            a->endDeg = norm360(start + *lo);
            result.changed.push_back(e.id);
        } else if (hi) {
            a->startDeg = norm360(start + *hi);
            result.changed.push_back(e.id);
        } else {
            return invalid(noCrossing);
        }
        return result;
    }

    if (auto* pl = std::get_if<DraftPolyline>(&e.shape)) {
        const std::vector<Vec2> pts = resolvedPoints(*pl, render);
        const std::size_t segs = segmentCount(*pl);
        if (segs == 0) return invalid("The polyline has no segments");
        const std::size_t n = pts.size();
        std::vector<double> hits; // path parameters: segment index + fraction
        for (std::size_t i = 0; i < segs; ++i) {
            const Vec2 sa = pts[i], d = pts[(i + 1) % n] - sa;
            const double len = length(d);
            if (len < kEps) continue;
            for (const double t : lineHits(sa, d, render, e.id))
                if (t >= -kEps && t <= 1.0 + kEps) hits.push_back(static_cast<double>(i) + std::clamp(t, 0.0, 1.0));
        }
        const double total = static_cast<double>(segs);
        const bool closed = pl->closed && n > 2;
        if (!closed) std::erase_if(hits, [&](double h) { return h <= 1e-9 || h >= total - 1e-9; });
        hits = sortedUnique(std::move(hits), 1e-9);
        if (closed && !hits.empty() && hits.front() + total - hits.back() <= 1e-9) hits.pop_back();
        const auto [seg, tSeg] = nearestSegment(pts, segs, pick);
        const double pp = static_cast<double>(seg) + tSeg;
        if (!closed) {
            const auto [lo, hi] = around(hits, pp, 0.0);
            if (!lo && !hi) return invalid(noCrossing);
            // Keep the anchors of the untouched ends.
            auto rebuild = [&](const std::vector<Vec2>& piece, bool firstIsOriginal) {
                DraftPolyline out = freePolyline(piece, false);
                if (firstIsOriginal) out.points.front() = pl->points.front();
                else out.points.back() = pl->points.back();
                return out;
            };
            std::vector<DraftPolyline> outs;
            if (lo) {
                const auto piece = pathPiece(pts, 0.0, *lo);
                if (piece.size() >= 2 && pathLength(piece) > kLenEps) outs.push_back(rebuild(piece, true));
            }
            if (hi) {
                const auto piece = pathPiece(pts, *hi, total);
                if (piece.size() >= 2 && pathLength(piece) > kLenEps) outs.push_back(rebuild(piece, false));
            }
            if (outs.empty()) {
                std::erase_if(sheet.entities, [&](const DraftEntity& x) { return x.id == entityId; });
                result.removed.push_back(entityId);
                return result;
            }
            e.shape = outs.front();
            result.changed.push_back(entityId);
            if (outs.size() > 1) appendLike(doc, sheet, style, outs[1], result);
            return result;
        }
        if (hits.size() < 2) return invalid("A closed polyline needs two crossings to be trimmed");
        double before = hits.back(), after = hits.front();
        for (const double h : hits)
            if (h <= pp) before = h;
        for (auto it = hits.rbegin(); it != hits.rend(); ++it)
            if (*it > pp) after = *it;
        // Remaining piece: from `after` forward round the closed path to `before`.
        const double from = after;
        double to = before;
        if (to <= from + 1e-12) to += total;
        // The closed path unrolled over three turns, so pathPiece() can walk past the start.
        std::vector<Vec2> twice = pts;
        twice.insert(twice.end(), pts.begin(), pts.end());
        twice.insert(twice.end(), pts.begin(), pts.end());
        std::vector<Vec2> piece = pathPiece(twice, from, to);
        e.shape = freePolyline(piece, false);
        result.changed.push_back(e.id);
        return result;
    }
    return invalid("Only lines, polylines, circles and arcs can be trimmed");
}

core::Result<ModifyResult> extendEntity(DraftDocument& doc, std::size_t sheetIndex, const DraftSheetRender& render,
                                        const std::string& entityId, Vec2 pick) {
    auto loc = locate(doc, sheetIndex, entityId);
    if (!loc) return loc.error();
    DraftEntity& e = *loc.value().entity;
    ModifyResult result;
    const std::string nothing = "Nothing lies in that direction to extend to";

    // Extends the end `end` of segment (other -> end); returns the new end point.
    auto extendEnd = [&](Vec2 other, Vec2 end) -> std::optional<Vec2> {
        const Vec2 d = end - other;
        if (dot(d, d) < kEps) return std::nullopt;
        std::optional<double> best;
        const double minT = 1.0 + kLenEps / length(d);
        for (const double t : lineHits(other, d, render, e.id))
            if (t > minT && (!best || t < *best)) best = t;
        if (!best) return std::nullopt;
        return other + d * *best;
    };

    if (auto* l = std::get_if<DraftLine>(&e.shape)) {
        const Vec2 a = resolvedPoint(l->a, render), b = resolvedPoint(l->b, render);
        const bool atB = length(pick - b) <= length(pick - a);
        const auto p = atB ? extendEnd(a, b) : extendEnd(b, a);
        if (!p) return invalid(nothing);
        (atB ? l->b : l->a) = freePoint(*p);
        result.changed.push_back(e.id);
        return result;
    }
    if (auto* pl = std::get_if<DraftPolyline>(&e.shape)) {
        if (pl->closed) return invalid("A closed polyline has no free end to extend");
        const std::vector<Vec2> pts = resolvedPoints(*pl, render);
        const std::size_t n = pts.size();
        if (n < 2) return invalid("The polyline has no segments");
        const bool atLast = length(pick - pts.back()) <= length(pick - pts.front());
        const auto p = atLast ? extendEnd(pts[n - 2], pts[n - 1]) : extendEnd(pts[1], pts[0]);
        if (!p) return invalid(nothing);
        (atLast ? pl->points.back() : pl->points.front()) = freePoint(*p);
        result.changed.push_back(e.id);
        return result;
    }
    if (auto* a = std::get_if<DraftArc>(&e.shape)) {
        const Vec2 ctr = resolvedPoint(a->center, render);
        const Vec2 ps = ctr + detail::unitAt(a->startDeg) * a->radius;
        const Vec2 pe = ctr + detail::unitAt(a->endDeg) * a->radius;
        const bool atEnd = length(pick - pe) <= length(pick - ps);
        const double sweep = sweepOf(a->startDeg, a->endDeg);
        if (sweep >= 360.0 - kAngEps) return invalid("A full arc cannot be extended");
        std::optional<double> best; // degrees beyond the end being extended
        for (const double h : circleHits(ctr, a->radius, render, e.id)) {
            const double beyond = atEnd ? norm360(h - a->endDeg) : norm360(a->startDeg - h);
            if (beyond > kAngEps && beyond < 360.0 - sweep - kAngEps && (!best || beyond < *best)) best = beyond;
        }
        if (!best) return invalid(nothing);
        if (atEnd) a->endDeg = norm360(a->endDeg + *best);
        else a->startDeg = norm360(a->startDeg - *best);
        result.changed.push_back(e.id);
        return result;
    }
    return invalid("Only lines, open polylines and arcs can be extended");
}

namespace {

struct Corner {
    DraftLine* a = nullptr;
    DraftLine* b = nullptr;
    Vec2 x;            ///< Intersection of the two infinite lines.
    Vec2 ua, ub;       ///< Unit directions from x towards the kept parts.
    bool keepA_b = false, keepB_b = false; ///< The kept far end is point b of the line.
    double reachA = 0, reachB = 0;         ///< Distance from x to the kept far end.
};

core::Result<Corner> corner(DraftDocument& doc, std::size_t sheetIndex, const DraftSheetRender& render,
                            const std::string& idA, Vec2 pickA, const std::string& idB, Vec2 pickB) {
    if (idA == idB) return invalid("Pick two different lines");
    auto la = locate(doc, sheetIndex, idA);
    if (!la) return la.error();
    auto lb = locate(doc, sheetIndex, idB);
    if (!lb) return lb.error();
    auto* A = std::get_if<DraftLine>(&la.value().entity->shape);
    auto* B = std::get_if<DraftLine>(&lb.value().entity->shape);
    if (A == nullptr || B == nullptr) return invalid("Fillet and chamfer work on lines (explode a polyline first)");
    const Vec2 a0 = resolvedPoint(A->a, render), a1 = resolvedPoint(A->b, render);
    const Vec2 b0 = resolvedPoint(B->a, render), b1 = resolvedPoint(B->b, render);
    const Vec2 da = unit(a1 - a0), db = unit(b1 - b0);
    if (da == Vec2{} || db == Vec2{}) return invalid("A line has no length");
    const auto x = lineLine(a0, da, b0, db);
    if (!x) return invalid("The lines are parallel");
    Corner c;
    c.a = A;
    c.b = B;
    c.x = *x;
    auto side = [&](Vec2 p0, Vec2 p1, Vec2 d, Vec2 pick, Vec2& u, bool& keepB, double& reach) {
        // Kept direction: towards the pick point (its projection) as seen from x; when the pick
        // projects onto x itself, towards the farther end point.
        double s = dot(pick - *x, d);
        if (std::abs(s) < kLenEps) s = std::abs(dot(p1 - *x, d)) >= std::abs(dot(p0 - *x, d)) ? dot(p1 - *x, d) : dot(p0 - *x, d);
        u = s >= 0 ? d : -d;
        const double r0 = dot(p0 - *x, u), r1 = dot(p1 - *x, u);
        keepB = r1 >= r0;
        reach = std::max(r0, r1);
    };
    side(a0, a1, da, pickA, c.ua, c.keepA_b, c.reachA);
    side(b0, b1, db, pickB, c.ub, c.keepB_b, c.reachB);
    return c;
}

/// Moves the near end of the corner's line so that it ends at `p` (keeps the far end).
void cutTo(DraftLine& line, bool keepB, Vec2 p) { (keepB ? line.a : line.b) = freePoint(p); }

} // namespace

core::Result<ModifyResult> filletLines(DraftDocument& doc, std::size_t sheetIndex, const DraftSheetRender& render,
                                       const std::string& lineA, Vec2 pickA, const std::string& lineB, Vec2 pickB,
                                       double radius) {
    if (!std::isfinite(radius) || radius < 0) return invalid("The fillet radius must be 0 or more");
    auto c = corner(doc, sheetIndex, render, lineA, pickA, lineB, pickB);
    if (!c) return c.error();
    Corner k = c.value();
    ModifyResult result;
    const double cosT = std::clamp(dot(k.ua, k.ub), -1.0, 1.0);
    const double theta = std::acos(cosT); // angle between the kept legs
    if (radius <= 0) {
        if (k.reachA <= kLenEps || k.reachB <= kLenEps) return invalid("The picked parts do not reach the corner side");
        cutTo(*k.a, k.keepA_b, k.x);
        cutTo(*k.b, k.keepB_b, k.x);
        result.changed = {lineA, lineB};
        return result;
    }
    const double tangent = radius / std::tan(theta / 2.0);
    if (tangent >= k.reachA - kLenEps || tangent >= k.reachB - kLenEps)
        return invalid("The radius is too large for these lines");
    const Vec2 ta = k.x + k.ua * tangent, tb = k.x + k.ub * tangent;
    const Vec2 bis = unit(k.ua + k.ub);
    const Vec2 centre = k.x + bis * (radius / std::sin(theta / 2.0));
    const double angA = norm360(detail::angleDegOf(ta - centre)), angB = norm360(detail::angleDegOf(tb - centre));
    const bool aFirst = norm360(angB - angA) <= 180.0;
    // Style of line A for the arc.
    DraftSheet& sheet = doc.sheets[sheetIndex];
    const DraftStyle style = findEntity(sheet, lineA)->style;
    cutTo(*k.a, k.keepA_b, ta);
    cutTo(*k.b, k.keepB_b, tb);
    result.changed = {lineA, lineB};
    appendLike(doc, sheet, style,
               DraftArc{freePoint(centre), radius, aFirst ? angA : angB, aFirst ? angB : angA}, result);
    return result;
}

core::Result<ModifyResult> chamferLines(DraftDocument& doc, std::size_t sheetIndex, const DraftSheetRender& render,
                                        const std::string& lineA, Vec2 pickA, const std::string& lineB, Vec2 pickB,
                                        double distanceA, double distanceB) {
    if (!std::isfinite(distanceA) || !std::isfinite(distanceB) || distanceA <= 0 || distanceB <= 0)
        return invalid("Chamfer distances must be greater than 0");
    auto c = corner(doc, sheetIndex, render, lineA, pickA, lineB, pickB);
    if (!c) return c.error();
    Corner k = c.value();
    if (distanceA >= k.reachA - kLenEps || distanceB >= k.reachB - kLenEps)
        return invalid("The chamfer is too large for these lines");
    const Vec2 pa = k.x + k.ua * distanceA, pb = k.x + k.ub * distanceB;
    DraftSheet& sheet = doc.sheets[sheetIndex];
    const DraftStyle style = findEntity(sheet, lineA)->style;
    cutTo(*k.a, k.keepA_b, pa);
    cutTo(*k.b, k.keepB_b, pb);
    ModifyResult result;
    result.changed = {lineA, lineB};
    appendLike(doc, sheet, style, DraftLine{freePoint(pa), freePoint(pb)}, result);
    return result;
}

core::Result<ModifyResult> explodeEntity(DraftDocument& doc, std::size_t sheetIndex, const DraftSheetRender& render,
                                         const std::string& entityId) {
    (void)render;
    auto loc = locate(doc, sheetIndex, entityId);
    if (!loc) return loc.error();
    DraftSheet& sheet = *loc.value().sheet;
    const auto* pl = std::get_if<DraftPolyline>(&loc.value().entity->shape);
    if (pl == nullptr) return invalid("Only polylines can be exploded into lines");
    const DraftPolyline copy = *pl;
    const DraftStyle style = loc.value().entity->style;
    const std::size_t segs = segmentCount(copy);
    if (segs == 0) return invalid("The polyline has no segments");
    // Insert the lines where the polyline was, so the drawing order stays the same.
    const auto pos = std::find_if(sheet.entities.begin(), sheet.entities.end(),
                                  [&](const DraftEntity& x) { return x.id == entityId; }) -
                     sheet.entities.begin();
    sheet.entities.erase(sheet.entities.begin() + pos);
    ModifyResult result;
    result.removed.push_back(entityId);
    std::vector<DraftEntity> lines;
    for (std::size_t i = 0; i < segs; ++i) {
        DraftEntity line{nextId(doc, "e"), style,
                         DraftLine{copy.points[i], copy.points[(i + 1) % copy.points.size()]}};
        // nextId only sees entities already in the document: reserve the id by inserting now.
        sheet.entities.insert(sheet.entities.begin() + pos + static_cast<std::ptrdiff_t>(i), line);
        result.added.push_back(line.id);
    }
    return result;
}

} // namespace fos::drawings
