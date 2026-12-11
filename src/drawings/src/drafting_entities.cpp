// SPDX-License-Identifier: AGPL-3.0-only
// User entities of drafting sheets: primitives, snap geometry, dimension values, staleness.
#include "drafting_internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace fos::drawings {
namespace {

using detail::angleDegOf;
using detail::unitAt;

struct Resolved {
    Vec2 p;
    bool stale = false;
    std::string problem;
};

Resolved resolve(const DraftPoint& point, const DraftSheetRender& render) {
    if (!point.anchor) return {point.paper, false, {}};
    std::string problem;
    if (auto p = resolveAnchor(*point.anchor, render, &problem)) return {*p, false, {}};
    return {point.paper, true, problem};
}

double viewScale(const DraftDimension& dim, const DraftSheetRender& render, std::string& problem) {
    if (dim.viewId.empty()) return 1.0;
    const RenderedSheetView* v = render.findView(dim.viewId);
    if (v == nullptr) {
        problem = "view '" + dim.viewId + "' was removed from the sheet, the value is given at 1:1";
        return 1.0;
    }
    return v->placement.scale;
}

/// Readable text angle: the direction's angle folded into (-90, 90].
double readableAngle(double deg) noexcept {
    while (deg > 90.0 + 1e-9) deg -= 180.0;
    while (deg <= -90.0 + 1e-9) deg += 180.0;
    return deg;
}

/// Linear dimension layout in paper space.
struct LinearLayout {
    Vec2 dir, normal;
    Vec2 foot1, foot2;
    double span = 0; ///< Paper distance along dir.
};

std::optional<LinearLayout> layoutLinear(DraftDimensionKind kind, Vec2 p1, Vec2 p2, double offset) {
    LinearLayout l;
    if (kind == DraftDimensionKind::Horizontal) {
        l.dir = {1, 0};
    } else if (kind == DraftDimensionKind::Vertical) {
        l.dir = {0, 1};
    } else {
        const double len = length(p2 - p1);
        if (len <= core::kLengthEps) return std::nullopt;
        l.dir = (p2 - p1) * (1.0 / len);
    }
    l.normal = {-l.dir.y, l.dir.x};
    const double c = dot(p1, l.normal) + offset;
    l.foot1 = p1 + l.normal * (c - dot(p1, l.normal));
    l.foot2 = p2 + l.normal * (c - dot(p2, l.normal));
    l.span = std::fabs(dot(p2 - p1, l.dir));
    return l;
}

} // namespace

DimensionMeasure measureDimension(const DraftDimension& dim, const DraftSheetRender& render) {
    DimensionMeasure m;
    std::vector<Resolved> pts;
    for (const DraftPoint& p : dim.points) {
        pts.push_back(resolve(p, render));
        if (pts.back().stale && !m.stale) {
            m.stale = true;
            m.problem = pts.back().problem;
        }
    }
    std::string scaleProblem;
    const double scale = viewScale(dim, render, scaleProblem);
    if (!scaleProblem.empty()) {
        m.stale = true;
        if (m.problem.empty()) m.problem = scaleProblem;
    }
    const RenderedSheetView* view = dim.viewId.empty() ? nullptr : render.findView(dim.viewId);
    switch (dim.kind) {
    case DraftDimensionKind::Horizontal:
    case DraftDimensionKind::Vertical:
    case DraftDimensionKind::Aligned: {
        if (pts.size() != 2) break;
        const auto l = layoutLinear(dim.kind, pts[0].p, pts[1].p, dim.offset);
        m.value = l ? l->span / scale : 0.0;
        if (view != nullptr && isPictorial(view->kind)) {
            const auto& a1 = dim.points[0].anchor;
            const auto& a2 = dim.points[1].anchor;
            const bool sameFrame = a1 && a2 && a1->viewId == view->id && a2->viewId == view->id &&
                                   (view->kind == SheetViewKind::Isometric || a1->partId == a2->partId);
            if (dim.kind == DraftDimensionKind::Aligned && sameFrame && !m.stale) {
                // True model distance between the two anchored model points.
                const auto p1 = view->parts.find(a1->partId), p2 = view->parts.find(a2->partId);
                auto world = [](const DraftPartFrame& f, Vec3 fr) {
                    return f.toViewFrame.applyPoint({fr.x * f.size.x, fr.y * f.size.y, fr.z * f.size.z});
                };
                m.value = length(world(p1->second, a1->fraction) - world(p2->second, a2->fraction));
            } else {
                m.notTrueLength = true;
                if (m.problem.empty())
                    m.problem = "measured on a pictorial view: only an aligned dimension between two anchored points "
                                "gives a true length";
            }
        }
        break;
    }
    case DraftDimensionKind::Radius:
    case DraftDimensionKind::Diameter: {
        if (pts.size() != 2) break;
        const double r = length(pts[1].p - pts[0].p) / scale;
        m.value = dim.kind == DraftDimensionKind::Diameter ? 2.0 * r : r;
        if (view != nullptr && isPictorial(view->kind)) {
            m.notTrueLength = true;
            if (m.problem.empty()) m.problem = "circles are distorted on a pictorial view";
        }
        break;
    }
    case DraftDimensionKind::Angular: {
        m.angle = true;
        if (pts.size() != 3) break;
        const Vec2 a = pts[1].p - pts[0].p, b = pts[2].p - pts[0].p;
        if (length(a) <= core::kLengthEps || length(b) <= core::kLengthEps) break;
        m.value = std::fabs(core::radToDeg(std::atan2(cross(a, b), dot(a, b))));
        if (view != nullptr && isPictorial(view->kind)) {
            m.notTrueLength = true;
            if (m.problem.empty()) m.problem = "angles are distorted on a pictorial view";
        }
        break;
    }
    case DraftDimensionKind::OrdinateX:
    case DraftDimensionKind::OrdinateY:
    case DraftDimensionKind::Level: {
        if (pts.size() != 2) break;
        const Vec2 d = pts[1].p - pts[0].p;
        if (dim.kind == DraftDimensionKind::OrdinateX) m.value = std::fabs(d.x) / scale;
        else if (dim.kind == DraftDimensionKind::OrdinateY) m.value = std::fabs(d.y) / scale;
        else m.value = d.y / scale;
        if (view != nullptr && isPictorial(view->kind)) {
            m.notTrueLength = true;
            if (m.problem.empty())
                m.problem = "measured on a pictorial view: coordinates there are not true model distances";
        }
        break;
    }
    }
    return m;
}

std::string formatLevel(double mm, DraftLevelUnit unit, int decimals) {
    std::string digits;
    if (unit == DraftLevelUnit::Metres) {
        const double r = core::roundTo(std::fabs(mm) / 1000.0, 3);
        char buf[64];
        std::snprintf(buf, sizeof buf, "%.3f", r);
        digits = buf;
        for (char& c : digits)
            if (c == '.') c = ','; // ESKD decimal comma (snprintf may also give ',' under a locale)
        if (r == 0.0) return "±" + digits;
    } else {
        digits = core::formatLength(std::fabs(mm), decimals);
        if (digits == "0") return "±0";
    }
    return (mm > 0 ? "+" : "-") + digits;
}

std::string dimensionLabel(const DraftDimension& dim, const DimensionMeasure& m, const DraftRenderOptions& options) {
    std::string text;
    if (dim.textOverride) {
        text = *dim.textOverride;
    } else {
        const std::string v = core::formatLength(m.value, options.dimensionDecimals);
        switch (dim.kind) {
        case DraftDimensionKind::Radius: text = "R " + v; break;
        case DraftDimensionKind::Diameter: text = "Ø " + v; break;
        case DraftDimensionKind::Angular: text = v + "°"; break;
        case DraftDimensionKind::Level: text = formatLevel(m.value, dim.levelUnit, options.dimensionDecimals); break;
        default: text = v; break;
        }
    }
    if (m.stale) text += options.staleMarker;
    return text;
}

namespace detail {
namespace {

struct Emitter {
    DraftSheetRender& render;
    const std::string& layer;
    std::string element;
    LineStyle style;
    double weight;

    void add(Primitive p) {
        render.sheet.primitives.push_back(std::move(p));
        render.primitiveLayers.push_back(layer);
    }
    void line(Vec2 a, Vec2 b, std::optional<LineStyle> s = {}, std::optional<double> w = {}) {
        add(Line{a, b, s.value_or(style), w.value_or(weight), {}, element});
    }
    void arrow(Vec2 tip, double angleDeg, double size) {
        Marker m;
        m.kind = MarkerKind::Arrow;
        m.position = tip;
        m.angleDeg = angleDeg;
        m.size = size;
        m.elementId = element;
        add(m);
    }
    void text(Vec2 pos, const std::string& s, double h, HAlign ha, VAlign va, double rot) {
        Text t;
        t.position = pos;
        t.height = h;
        t.hAlign = ha;
        t.vAlign = va;
        t.rotationDeg = rot;
        t.text = s;
        t.elementId = element;
        add(t);
    }
};

/// Parallel lines at angleDeg every `spacing`, clipped to the polygon (even-odd rule).
std::vector<Segment2> hatchPolygon(const std::vector<Vec2>& poly, double angleDeg, double spacing) {
    std::vector<Segment2> out;
    if (poly.size() < 3 || !(spacing > 0)) return out;
    const Vec2 d = unitAt(angleDeg);
    const Vec2 n{-d.y, d.x};
    double lo = dot(poly[0], n), hi = lo;
    for (const Vec2& p : poly) {
        lo = std::min(lo, dot(p, n));
        hi = std::max(hi, dot(p, n));
    }
    const double kFirst = std::ceil(lo / spacing), kLast = std::floor(hi / spacing);
    if (kLast - kFirst > 20000) return out;
    for (double k = kFirst; k <= kLast; k += 1.0) {
        const double c = k * spacing;
        std::vector<double> ts;
        for (std::size_t i = 0; i < poly.size(); ++i) {
            const Vec2 a = poly[i], b = poly[(i + 1) % poly.size()];
            const double da = dot(a, n) - c, db = dot(b, n) - c;
            if ((da < 0) == (db < 0)) continue; // half-open rule: vertices on the line counted once
            const double t = da / (da - db);
            ts.push_back(dot(a + (b - a) * t, d));
        }
        std::sort(ts.begin(), ts.end());
        for (std::size_t i = 0; i + 1 < ts.size(); i += 2)
            if (ts[i + 1] - ts[i] > core::kLengthEps)
                out.push_back({n * c + d * ts[i], n * c + d * ts[i + 1]});
    }
    return out;
}

void renderLinearDimension(Emitter& em, const DraftDimension& dim, Vec2 p1, Vec2 p2, const std::string& label,
                           const DimensionStyle& ds) {
    const auto l = layoutLinear(dim.kind, p1, p2, dim.offset);
    if (!l) return;
    for (auto [p, foot] : {std::pair{p1, l->foot1}, std::pair{p2, l->foot2}}) {
        const Vec2 v = foot - p;
        const double len = length(v);
        if (len <= ds.extensionGap) continue;
        const Vec2 u = v * (1.0 / len);
        em.line(p + u * ds.extensionGap, foot + u * ds.extensionOvershoot, LineStyle::Dimension);
    }
    const Vec2 a = l->foot1, b = l->foot2;
    const double span = length(b - a);
    const double arrow = ds.arrowSize;
    if (span > core::kLengthEps) {
        const Vec2 dir = (b - a) * (1.0 / span);
        if (span < 2.5 * arrow) {
            em.line(a - dir * (arrow * 1.6), b + dir * (arrow * 1.6), LineStyle::Dimension);
            em.arrow(a, angleDegOf(dir), arrow);
            em.arrow(b, angleDegOf(-dir), arrow);
        } else {
            em.line(a, b, LineStyle::Dimension);
            em.arrow(a, angleDegOf(-dir), arrow);
            em.arrow(b, angleDegOf(dir), arrow);
        }
    }
    const double rot = readableAngle(angleDegOf(l->dir));
    const Vec2 up = unitAt(rot + 90.0);
    em.text((a + b) * 0.5 + up * ds.textGap, label, dim.textHeight, HAlign::Center, VAlign::Baseline, rot);
}

void renderRadius(Emitter& em, const DraftDimension& dim, Vec2 c, Vec2 rim, const std::string& label,
                  const DimensionStyle& ds) {
    const double r = length(rim - c);
    if (r <= core::kLengthEps) return;
    const Vec2 out = (rim - c) * (1.0 / r);
    const double leader = std::max(std::fabs(dim.offset), ds.arrowSize * 1.5);
    if (dim.kind == DraftDimensionKind::Diameter) {
        // Line through the centre with arrows on both sides of the circle, then the leader.
        const Vec2 opposite = c - out * r;
        em.line(opposite, rim, LineStyle::Dimension);
        em.arrow(opposite, angleDegOf(-out), ds.arrowSize);
    } else {
        em.line(c, rim, LineStyle::Dimension);
    }
    em.arrow(rim, angleDegOf(out), ds.arrowSize);
    const Vec2 end = rim + out * leader;
    em.line(rim, end, LineStyle::Dimension);
    const double side = out.x >= 0 ? 1.0 : -1.0;
    const Vec2 shoulder = end + Vec2{side * 2.0, 0};
    em.line(end, shoulder, LineStyle::Dimension);
    em.text(shoulder + Vec2{side * 0.8, 0}, label, dim.textHeight, side > 0 ? HAlign::Left : HAlign::Right,
            VAlign::Middle, 0);
}

void renderAngular(Emitter& em, const DraftDimension& dim, Vec2 v, Vec2 p1, Vec2 p2, const std::string& label,
                   const DimensionStyle& ds) {
    const Vec2 a = p1 - v, b = p2 - v;
    if (length(a) <= core::kLengthEps || length(b) <= core::kLengthEps) return;
    double start = angleDegOf(a);
    double sweep = std::fmod(angleDegOf(b) - start + 720.0, 360.0);
    if (sweep > 180.0) {
        start = angleDegOf(b);
        sweep = 360.0 - sweep;
    }
    const double radius = std::fabs(dim.offset) > core::kLengthEps ? std::fabs(dim.offset) : 10.0;
    for (const Vec2& leg : {a, b}) {
        const double len = length(leg);
        if (len + ds.extensionGap < radius) {
            const Vec2 u = leg * (1.0 / len);
            em.line(v + u * (len + ds.extensionGap), v + u * (radius + ds.extensionOvershoot), LineStyle::Dimension);
        }
    }
    Arc arc;
    arc.center = v;
    arc.radius = radius;
    arc.startDeg = std::fmod(start + 360.0, 360.0);
    arc.endDeg = std::fmod(start + sweep + 360.0, 360.0);
    arc.style = LineStyle::Dimension;
    arc.weight = em.weight;
    arc.elementId = em.element;
    em.add(arc);
    em.arrow(v + unitAt(start) * radius, start - 90.0, ds.arrowSize);
    em.arrow(v + unitAt(start + sweep) * radius, start + sweep + 90.0, ds.arrowSize);
    const double mid = start + sweep * 0.5;
    em.text(v + unitAt(mid) * (radius + ds.textGap + dim.textHeight * 0.6), label, dim.textHeight, HAlign::Center,
            VAlign::Middle, 0);
}

/// ESKD coordinate method: a leader from the measured point across the measured axis to the
/// common line of its base (see DraftDimension::offset), the value written along the leader at
/// its end.
void renderOrdinate(Emitter& em, const DraftDimension& dim, Vec2 base, Vec2 p, const std::string& label,
                    const DimensionStyle& ds) {
    const bool xAxis = dim.kind == DraftDimensionKind::OrdinateX;
    const Vec2 end = xAxis ? Vec2{p.x, base.y + dim.offset} : Vec2{base.x + dim.offset, p.y};
    const Vec2 v = end - p;
    const double len = length(v);
    // Reading direction of the text: up for X ordinates (vertical leaders), right for Y.
    const Vec2 along = xAxis ? Vec2{0, 1} : Vec2{1, 0};
    const double rot = xAxis ? 90.0 : 0.0;
    if (len > ds.extensionGap) {
        const Vec2 u = v * (1.0 / len);
        em.line(p + u * ds.extensionGap, end, LineStyle::Dimension);
    }
    // The text lies beside the leader and ends at (leader going up / right) or starts at (going
    // down / left) the leader end; "up" of the text is left of a vertical leader, above a
    // horizontal one.
    const bool towardsReading = dot(v, along) >= 0;
    const Vec2 up = unitAt(rot + 90.0);
    em.text(end + up * ds.textGap, label, dim.textHeight, towardsReading ? HAlign::Right : HAlign::Left,
            VAlign::Baseline, rot);
}

/// ESKD level mark: an extension line from the measured point to the tip, a 90° triangle whose
/// apex touches the level line, a vertical stroke up to a horizontal shelf and the value on the
/// shelf (shelf on the side of the offset; right for offset 0).
void renderLevel(Emitter& em, const DraftDimension& dim, Vec2 p, const std::string& label, const DimensionStyle& ds) {
    const Vec2 tip{p.x + dim.offset, p.y};
    const double side = dim.offset < 0 ? -1.0 : 1.0;
    if (std::fabs(dim.offset) > ds.extensionGap)
        em.line({p.x + side * ds.extensionGap, p.y}, {tip.x + side * ds.extensionOvershoot, p.y}, LineStyle::Dimension);
    const double h = std::max(ds.arrowSize * 1.2, 1.0); // triangle height = half its width (90° apex)
    Polyline tri;
    tri.points = {tip, tip + Vec2{-h, h}, tip + Vec2{h, h}};
    tri.closed = true;
    tri.style = LineStyle::Dimension;
    tri.weight = em.weight;
    tri.elementId = em.element;
    em.add(std::move(tri));
    const double shelfY = tip.y + h + dim.textHeight + 2.0 * ds.textGap;
    const Vec2 stemTop{tip.x, shelfY};
    em.line(tip, stemTop, LineStyle::Dimension);
    const double width = estimateTextWidth(label, dim.textHeight) + 2.0 * ds.textGap;
    em.line(stemTop, stemTop + Vec2{side * std::max(width, h), 0}, LineStyle::Dimension);
    em.text(stemTop + Vec2{side * ds.textGap, ds.textGap}, label, dim.textHeight, side > 0 ? HAlign::Left : HAlign::Right,
            VAlign::Baseline, 0);
}

} // namespace

void renderEntities(const DraftDocument& doc, const DraftSheet& sheet, const DraftRenderOptions& options,
                    DraftSheetRender& render) {
    for (const DraftEntity& e : sheet.entities) {
        DraftEntityState st;
        st.id = e.id;
        const DraftLayer* layer = findLayer(doc, e.style.layer);
        st.visible = layer == nullptr || layer->visible;
        for (const DraftPoint* p : pointsOf(e)) {
            const Resolved r = resolve(*p, render);
            if (r.stale && !st.stale) {
                st.stale = true;
                st.problem = r.problem;
            }
        }
        if (const auto* dim = std::get_if<DraftDimension>(&e.shape)) {
            st.measure = measureDimension(*dim, render);
            if (st.measure->stale && !st.stale) {
                st.stale = true;
                st.problem = st.measure->problem;
            }
            if (st.measure->notTrueLength)
                render.diagnostics.push_back({core::Severity::Warning, "drawings.drafting.not_true_length",
                                              "Dimension '" + e.id + "' on sheet '" + sheet.name +
                                                  "' is not a true model size: " + st.measure->problem + ".",
                                              e.id});
        }
        if (st.stale)
            render.diagnostics.push_back({core::Severity::Warning, "drawings.drafting.stale_anchor",
                                          "Entity '" + e.id + "' on sheet '" + sheet.name + "' is stale: " + st.problem +
                                              "; it is drawn at its last known position.",
                                          e.id});
        if (!st.visible) {
            render.entities.push_back(std::move(st));
            continue;
        }
        const std::size_t first = render.sheet.primitives.size();
        Emitter em{render, e.style.layer, "draft/" + e.id, lineStyleOf(e.style.lineType), e.style.weight};
        DimensionStyle ds = options.style.dimension;
        std::visit(
            [&](const auto& s) {
                using T = std::decay_t<decltype(s)>;
                auto P = [&](const DraftPoint& p) { return resolve(p, render).p; };
                auto anchorOf = [](const DraftPoint& p) { return p.anchor; };
                if constexpr (std::is_same_v<T, DraftLine>) {
                    const Vec2 a = P(s.a), b = P(s.b);
                    em.line(a, b);
                    render.segments.push_back({a, b, {}, {}, e.id, anchorOf(s.a), anchorOf(s.b)});
                } else if constexpr (std::is_same_v<T, DraftPolyline>) {
                    Polyline pl;
                    for (const DraftPoint& p : s.points) pl.points.push_back(P(p));
                    pl.closed = s.closed;
                    pl.style = em.style;
                    pl.weight = em.weight;
                    pl.elementId = em.element;
                    const std::size_t n = s.points.size();
                    for (std::size_t i = 0; i + 1 < n || (s.closed && n > 2 && i < n); ++i) {
                        const std::size_t j = (i + 1) % n;
                        render.segments.push_back(
                            {pl.points[i], pl.points[j], {}, {}, e.id, anchorOf(s.points[i]), anchorOf(s.points[j])});
                    }
                    em.add(std::move(pl));
                } else if constexpr (std::is_same_v<T, DraftCircle>) {
                    const Vec2 c = P(s.center);
                    em.add(Circle{c, s.radius, em.style, em.weight, {}, em.element});
                    render.circles.push_back({c, s.radius, true, 0, 360, {}, {}, e.id, anchorOf(s.center)});
                } else if constexpr (std::is_same_v<T, DraftArc>) {
                    const Vec2 c = P(s.center);
                    em.add(Arc{c, s.radius, s.startDeg, s.endDeg, em.style, em.weight, {}, em.element});
                    render.circles.push_back({c, s.radius, false, s.startDeg, s.endDeg, {}, {}, e.id, anchorOf(s.center)});
                } else if constexpr (std::is_same_v<T, DraftText>) {
                    const Vec2 origin = P(s.position);
                    const Vec2 down = unitAt(s.rotationDeg - 90.0);
                    std::size_t row = 0;
                    std::string cur;
                    auto flush = [&] {
                        em.text(origin + down * (s.height * 1.5 * static_cast<double>(row)), cur, s.height, HAlign::Left,
                                VAlign::Baseline, s.rotationDeg);
                        cur.clear();
                        ++row;
                    };
                    for (char ch : s.text) {
                        if (ch == '\n') flush();
                        else if (ch != '\r') cur += ch;
                    }
                    flush();
                } else if constexpr (std::is_same_v<T, DraftLeader>) {
                    const Vec2 target = P(s.target), tp = P(s.textPosition);
                    em.line(target, tp, LineStyle::Dimension);
                    if (length(tp - target) > core::kLengthEps) em.arrow(target, angleDegOf(target - tp), ds.arrowSize);
                    const double side = tp.x >= target.x ? 1.0 : -1.0;
                    const Vec2 shoulder = tp + Vec2{side * options.style.leaderShoulder, 0};
                    em.line(tp, shoulder, LineStyle::Dimension);
                    em.text(shoulder + Vec2{side * 0.8, 0}, s.text, s.height, side > 0 ? HAlign::Left : HAlign::Right,
                            VAlign::Middle, 0);
                } else if constexpr (std::is_same_v<T, DraftHatch>) {
                    std::vector<Vec2> poly;
                    for (const DraftPoint& p : s.boundary) poly.push_back(P(p));
                    Polyline outline;
                    outline.points = poly;
                    outline.closed = true;
                    outline.style = em.style;
                    outline.weight = em.weight;
                    outline.elementId = em.element;
                    em.add(std::move(outline));
                    for (const Segment2& seg : hatchPolygon(poly, s.angleDeg, s.spacing))
                        em.line(seg.a, seg.b, LineStyle::Thin, defaultLineWeight(LineStyle::Thin));
                } else if constexpr (std::is_same_v<T, DraftDimension>) {
                    std::vector<Vec2> q;
                    for (const DraftPoint& p : s.points) q.push_back(P(p));
                    const std::string label = dimensionLabel(s, *st.measure, options);
                    ds.textHeight = s.textHeight;
                    if ((s.kind == DraftDimensionKind::Horizontal || s.kind == DraftDimensionKind::Vertical ||
                         s.kind == DraftDimensionKind::Aligned) && q.size() == 2)
                        renderLinearDimension(em, s, q[0], q[1], label, ds);
                    else if ((s.kind == DraftDimensionKind::Radius || s.kind == DraftDimensionKind::Diameter) &&
                             q.size() == 2)
                        renderRadius(em, s, q[0], q[1], label, ds);
                    else if (s.kind == DraftDimensionKind::Angular && q.size() == 3)
                        renderAngular(em, s, q[0], q[1], q[2], label, ds);
                    else if ((s.kind == DraftDimensionKind::OrdinateX || s.kind == DraftDimensionKind::OrdinateY) &&
                             q.size() == 2)
                        renderOrdinate(em, s, q[0], q[1], label, ds);
                    else if (s.kind == DraftDimensionKind::Level && q.size() == 2)
                        renderLevel(em, s, q[1], label, ds);
                }
            },
            e.shape);
        for (std::size_t i = first; i < render.sheet.primitives.size(); ++i)
            st.bounds.expand(boundsOf(render.sheet.primitives[i]));
        render.entities.push_back(std::move(st));
    }
}

} // namespace detail
} // namespace fos::drawings
