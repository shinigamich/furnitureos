// SPDX-License-Identifier: AGPL-3.0-only
// Projection editor: object snaps, typed coordinate input, gaps around a part.
#include "fos/app/projection_osnap.hpp"

#include "projection_edit_detail.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <limits>

namespace fos::app {

using geometry::Vec2;
using projection_detail::invalid;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kMinOverlap = 0.01;

// --- object snaps ---------------------------------------------------------------------------------

bool excluded(const std::vector<std::string>& ids, const std::string& id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

/// One edge as a segment: vertical (u = pos, v in [lo, hi]) or horizontal (v = pos, u in [lo, hi]).
struct Seg {
    bool vertical;
    double pos, lo, hi;
    const ProjectedPart* part;
};

std::array<Seg, 4> segsOf(const ProjectedPart& p) {
    const auto& r = p.rect;
    return {Seg{true, r.min.x, r.min.y, r.max.y, &p}, Seg{true, r.max.x, r.min.y, r.max.y, &p},
            Seg{false, r.min.y, r.min.x, r.max.x, &p}, Seg{false, r.max.y, r.min.x, r.max.x, &p}};
}

int priority(OsnapKind k) {
    switch (k) {
    case OsnapKind::Corner: return 0;
    case OsnapKind::Intersection: return 1;
    case OsnapKind::Midpoint: return 2;
    case OsnapKind::Centre: return 3;
    case OsnapKind::Perpendicular: return 4;
    case OsnapKind::Nearest: return 5;
    case OsnapKind::Tracking: return 6;
    }
    return 7;
}

struct Best {
    std::optional<ObjectSnap> snap;
    Vec2 cursor;
    double tol;
    void offer(Vec2 p, OsnapKind kind, const ProjectedPart* part) {
        const double d = geometry::length(p - cursor);
        if (d > tol) return;
        if (snap) {
            const int pa = priority(kind), pb = priority(snap->kind);
            if (pa > pb || (pa == pb && d > snap->distance + 1e-12)) return;
        }
        ObjectSnap s;
        s.point = p;
        s.kind = kind;
        s.distance = d;
        if (part) {
            s.itemId = part->itemId;
            s.partId = part->partId;
        }
        snap = std::move(s);
    }
};

double clampTo(double v, double lo, double hi) { return std::min(std::max(v, lo), hi); }

} // namespace

std::optional<ObjectSnap> objectSnap(const Projection& projection, Vec2 cursor, double tolerance, OsnapModes modes,
                                     const std::vector<std::string>& excludeItemIds,
                                     std::optional<Vec2> lastPoint) {
    if (!(tolerance >= 0)) return std::nullopt;
    Best best{std::nullopt, cursor, tolerance};
    std::vector<Seg> vertical, horizontal;  // candidates for intersections
    // Parts are far-to-near: offering in order with "<=" on equal distance prefers the nearer part.
    for (const auto& part : projection.parts) {
        if (part.rect.empty() || excluded(excludeItemIds, part.itemId)) continue;
        const auto& r = part.rect;
        if (modes.has(OsnapMode::Corner))
            for (Vec2 c : {r.min, Vec2{r.max.x, r.min.y}, r.max, Vec2{r.min.x, r.max.y}})
                best.offer(c, OsnapKind::Corner, &part);
        if (modes.has(OsnapMode::Centre)) best.offer(r.center(), OsnapKind::Centre, &part);
        for (const Seg& s : segsOf(part)) {
            const double mid = (s.lo + s.hi) / 2;
            const auto at = [&](double along) { return s.vertical ? Vec2{s.pos, along} : Vec2{along, s.pos}; };
            if (modes.has(OsnapMode::Midpoint)) best.offer(at(mid), OsnapKind::Midpoint, &part);
            if (modes.has(OsnapMode::Nearest))
                best.offer(at(clampTo(s.vertical ? cursor.y : cursor.x, s.lo, s.hi)), OsnapKind::Nearest, &part);
            if (modes.has(OsnapMode::Perpendicular) && lastPoint) {
                const double along = s.vertical ? lastPoint->y : lastPoint->x;
                if (along >= s.lo - tolerance && along <= s.hi + tolerance)
                    best.offer(at(along), OsnapKind::Perpendicular, &part);
            }
            if (modes.has(OsnapMode::Intersection)) {
                const double near = s.vertical ? cursor.x : cursor.y;
                if (std::abs(s.pos - near) <= tolerance) (s.vertical ? vertical : horizontal).push_back(s);
            }
        }
    }
    if (modes.has(OsnapMode::Intersection)) {
        for (const Seg& v : vertical)
            for (const Seg& h : horizontal) {
                if (v.part == h.part) continue;  // a part's own crossings are its corners
                // The crossing (v.pos, h.pos) must lie on both edges, extended by `tolerance`.
                if (h.pos < v.lo - tolerance || h.pos > v.hi + tolerance) continue;
                if (v.pos < h.lo - tolerance || v.pos > h.hi + tolerance) continue;
                best.offer({v.pos, h.pos}, OsnapKind::Intersection, v.part);
            }
    }
    if (modes.has(OsnapMode::Tracking) && lastPoint) {
        // Only when nothing better was found (Tracking has the lowest priority).
        const double dv = std::abs(cursor.y - lastPoint->y), du = std::abs(cursor.x - lastPoint->x);
        if (dv <= du) best.offer({cursor.x, lastPoint->y}, OsnapKind::Tracking, nullptr);
        else best.offer({lastPoint->x, cursor.y}, OsnapKind::Tracking, nullptr);
    }
    return best.snap;
}

// --- typed coordinates ----------------------------------------------------------------------------

namespace {

/// Recursive-descent evaluator for + - * / ( ) and decimal numbers; no functions, no variables.
class Expr {
public:
    Expr(std::string_view text, bool commaDecimal) : s_(text), commaDecimal_(commaDecimal) {}

    /// Evaluates the whole text; on failure `error` says why.
    std::optional<double> evaluate() {
        if (s_.empty()) return fail("a number is missing");
        const double v = sum(0);
        if (!err_.empty()) return std::nullopt;
        if (pos_ < s_.size()) return fail(std::string("unexpected '") + s_[pos_] + "'");
        if (!std::isfinite(v)) return fail("the result is not a finite number");
        return v;
    }
    const std::string& error() const noexcept { return err_; }

private:
    std::optional<double> fail(std::string m) {
        if (err_.empty()) err_ = std::move(m);
        return std::nullopt;
    }
    double failv(std::string m) {
        fail(std::move(m));
        return 0;
    }
    bool peek(char c) const { return pos_ < s_.size() && s_[pos_] == c; }

    double sum(int depth) {
        double v = product(depth);
        while (err_.empty() && (peek('+') || peek('-'))) {
            const char op = s_[pos_++];
            const double r = product(depth);
            v = op == '+' ? v + r : v - r;
        }
        return v;
    }
    double product(int depth) {
        double v = unary(depth);
        while (err_.empty() && (peek('*') || peek('/'))) {
            const char op = s_[pos_++];
            const double r = unary(depth);
            if (op == '*') v *= r;
            else if (r == 0) return failv("division by zero");
            else v /= r;
        }
        return v;
    }
    double unary(int depth) {
        if (peek('-')) { ++pos_; return -unary(depth); }
        if (peek('+')) { ++pos_; return unary(depth); }
        if (peek('(')) {
            if (depth >= 16) return failv("parentheses are nested too deeply");
            ++pos_;
            const double v = sum(depth + 1);
            if (!err_.empty()) return 0;
            if (!peek(')')) return failv("a closing ')' is missing");
            ++pos_;
            return v;
        }
        return number();
    }
    double number() {
        const std::size_t start = pos_;
        std::string digits;
        bool dot = false, any = false;
        while (pos_ < s_.size()) {
            const char c = s_[pos_];
            if (std::isdigit(static_cast<unsigned char>(c))) { any = true; digits += c; }
            else if ((c == '.' || (c == ',' && commaDecimal_)) && !dot) { dot = true; digits += '.'; }
            else break;
            ++pos_;
        }
        if (!any) {
            if (pos_ >= s_.size()) return failv("a number is missing");
            return failv(std::string("unexpected '") + s_[pos_] + "'");
        }
        (void)start;
        return std::strtod(digits.c_str(), nullptr);
    }

    std::string_view s_;
    bool commaDecimal_;
    std::size_t pos_ = 0;
    std::string err_;
};

core::Result<double> number(std::string_view piece, bool commaDecimal, std::string_view whole, const char* what) {
    Expr e(piece, commaDecimal);
    const auto v = e.evaluate();
    if (!v)
        return invalid(std::string("Cannot read the ") + what + " '" + std::string(piece) + "' in '" +
                       std::string(whole) + "': " + e.error() + ".");
    return *v;
}

} // namespace

core::Result<CoordinateInput> parseCoordinateInput(std::string_view text, Vec2 lastPoint,
                                                   std::optional<Vec2> direction) {
    std::string clean;
    for (char c : text)
        if (!std::isspace(static_cast<unsigned char>(c))) clean += c;
    const std::string_view whole = text;
    if (clean.empty()) return invalid("Type a coordinate: x,y  @dx,dy  @distance<angle  or a distance.");
    std::string_view body = clean;
    const bool relative = body.front() == '@';
    if (relative) body.remove_prefix(1);

    // Polar: dist<angle (a comma is always decimal here: there is no pair).
    if (const auto lt = body.find('<'); lt != std::string_view::npos) {
        if (body.find('<', lt + 1) != std::string_view::npos || body.find(';') != std::string_view::npos)
            return invalid("'" + std::string(whole) + "' is not a polar coordinate: use distance<angle, e.g. @500<45.");
        const auto dist = number(body.substr(0, lt), true, whole, "distance");
        if (!dist) return dist.error();
        const auto ang = number(body.substr(lt + 1), true, whole, "angle");
        if (!ang) return ang.error();
        const double a = ang.value() * kPi / 180.0;
        const Vec2 d{dist.value() * std::cos(a), dist.value() * std::sin(a)};
        CoordinateInput out;
        out.kind = CoordinateKind::Polar;
        out.point = relative ? lastPoint + d : d;
        return out;
    }

    // Pair or single value.
    std::string_view first = body, second;
    bool pair = false, commaDecimal = true;
    if (const auto semi = body.find(';'); semi != std::string_view::npos) {
        if (body.find(';', semi + 1) != std::string_view::npos)
            return invalid("'" + std::string(whole) + "' has more than one ';': type x;y.");
        first = body.substr(0, semi);
        second = body.substr(semi + 1);
        pair = !second.empty();  // a trailing ';' marks a single value with a decimal comma
    } else {
        const auto commas = static_cast<std::size_t>(std::count(body.begin(), body.end(), ','));
        if (commas > 1)
            return invalid("'" + std::string(whole) + "' is ambiguous: with decimal commas separate x and y by ';' (12,5;3,5).");
        if (commas == 1) {
            const auto c = body.find(',');
            first = body.substr(0, c);
            second = body.substr(c + 1);
            pair = true;
            commaDecimal = false;
        }
    }

    CoordinateInput out;
    if (pair) {
        const auto x = number(first, commaDecimal, whole, "x");
        if (!x) return x.error();
        const auto y = number(second, commaDecimal, whole, "y");
        if (!y) return y.error();
        const Vec2 p{x.value(), y.value()};
        out.kind = relative ? CoordinateKind::Relative : CoordinateKind::Absolute;
        out.point = relative ? lastPoint + p : p;
        return out;
    }
    if (relative) return invalid("'" + std::string(whole) + "': after '@' type dx,dy or distance<angle.");
    const auto dist = number(first, true, whole, "distance");
    if (!dist) return dist.error();
    if (!direction) return invalid("A single number is a distance along the drag direction, but there is no direction yet: move the cursor first or type x,y.");
    const double len = geometry::length(*direction);
    if (!(len > 1e-9)) return invalid("The drag direction is zero: move the cursor away from the last point first.");
    out.kind = CoordinateKind::Distance;
    out.point = lastPoint + *direction * (dist.value() / len);
    return out;
}

// --- gaps ----------------------------------------------------------------------------------------------

core::Result<GapsAround> gapsAround(const Projection& projection, const std::string& itemOrPartId) {
    geometry::Rect2 rect;
    std::string itemId;
    if (const ProjectedPart* p = projection.findPart(itemOrPartId)) {
        rect = p->rect;
        itemId = p->itemId;
    } else {
        for (const auto& q : projection.parts)
            if (q.itemId == itemOrPartId) {
                rect.expand(q.rect);
                itemId = q.itemId;
            }
    }
    if (rect.empty()) return invalid("There is no part or item '" + itemOrPartId + "' in this view.", itemOrPartId);
    const bool wholeItem = projection.findPart(itemOrPartId) == nullptr;

    GapsAround out;
    const auto consider = [&](std::optional<NeighbourGap>& slot, double gap, const ProjectedPart& n, bool horizontalAxis,
                              double a0, double a1, double edge, double nEdge) {
        if (slot && slot->distance <= gap) return;
        const double along = (a0 + a1) / 2;
        NeighbourGap g;
        g.distance = gap;
        g.from = horizontalAxis ? Vec2{edge, along} : Vec2{along, edge};
        g.to = horizontalAxis ? Vec2{nEdge, along} : Vec2{along, nEdge};
        g.itemId = n.itemId;
        g.partId = n.partId;
        slot = std::move(g);
    };
    for (const auto& n : projection.parts) {
        if (n.rect.empty()) continue;
        if (wholeItem ? n.itemId == itemId : n.partId == itemOrPartId) continue;
        const auto& r = n.rect;
        const double v0 = std::max(rect.min.y, r.min.y), v1 = std::min(rect.max.y, r.max.y);
        const double u0 = std::max(rect.min.x, r.min.x), u1 = std::min(rect.max.x, r.max.x);
        if (v1 - v0 > kMinOverlap) {
            if (r.max.x <= rect.min.x + kMinOverlap) consider(out.left, std::max(0.0, rect.min.x - r.max.x), n, true, v0, v1, rect.min.x, r.max.x);
            if (r.min.x >= rect.max.x - kMinOverlap) consider(out.right, std::max(0.0, r.min.x - rect.max.x), n, true, v0, v1, rect.max.x, r.min.x);
        }
        if (u1 - u0 > kMinOverlap) {
            if (r.max.y <= rect.min.y + kMinOverlap) consider(out.below, std::max(0.0, rect.min.y - r.max.y), n, false, u0, u1, rect.min.y, r.max.y);
            if (r.min.y >= rect.max.y - kMinOverlap) consider(out.above, std::max(0.0, r.min.y - rect.max.y), n, false, u0, u1, rect.max.y, r.min.y);
        }
    }
    return out;
}

} // namespace fos::app
