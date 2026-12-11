// SPDX-License-Identifier: AGPL-3.0-only
// Aligned dimensions of isometric views (project overview).
#include "fos/drawings/overview.hpp"
#include "overview_internal.hpp"

#include <algorithm>
#include <cmath>

namespace fos::drawings {

double measuredValue(const IsoDimension& d) noexcept { return length(d.p2 - d.p1); }

namespace {

std::string isoText(const IsoDimension& d, const DimensionStyle& style) {
    return core::formatLength(measuredValue(d), style.decimals);
}

double angleDeg(Vec2 v) noexcept { return core::radToDeg(std::atan2(v.y, v.x)); }

Line makeLine(Vec2 a, Vec2 b, const std::string& id) {
    Line l;
    l.a = a;
    l.b = b;
    l.style = LineStyle::Dimension;
    l.weight = defaultLineWeight(LineStyle::Dimension);
    l.elementId = id;
    return l;
}

} // namespace

std::vector<IsoDimension> isoOverallDimensions(const geometry::Aabb& box, IsoDirection direction, const Run* run,
                                               double scale, const DimensionStyle& style, const std::string& viewId,
                                               const OverviewOptions& options) {
    std::vector<IsoDimension> out;
    if (box.empty() || !(scale > 0)) return out;
    const Vec3 lo = box.min, hi = box.max;
    // Offsets of the stacked lines (paper mm). Text rows are assigned per chain by paper length.
    const auto rowsOf = [&](std::vector<IsoDimension>& chain) {
        std::vector<std::vector<std::pair<double, double>>> rows;
        for (IsoDimension& d : chain) {
            // Position along the measured edge in paper mm (the measured axis is the one that differs).
            const Vec3 diff = d.p2 - d.p1;
            const Vec3 axis = std::fabs(diff.x) > 0.5 ? Vec3{1, 0, 0} : std::fabs(diff.y) > 0.5 ? Vec3{0, 1, 0} : Vec3{0, 0, 1};
            const double a = dot(d.p1, axis) * scale, b = dot(d.p2, axis) * scale;
            const double half = estimateTextWidth(isoText(d, style), style.textHeight) * 0.5 + 0.5;
            const double lo2 = (a + b) * 0.5 - half, hi2 = (a + b) * 0.5 + half;
            std::size_t row = 0;
            for (;; ++row) {
                if (row == rows.size()) rows.emplace_back();
                bool clash = false;
                for (const auto& [l, h] : rows[row]) clash = clash || (lo2 < h && l < hi2);
                if (!clash) break;
            }
            rows[row].emplace_back(lo2, hi2);
            d.textRow = static_cast<int>(row);
        }
    };
    const auto stack = [&](std::vector<std::vector<IsoDimension>> entries) {
        // The text sits on the outer side of its line (away from the measured edge), i.e. the far
        // side in the sense of stackDimensionOffsets() (horizontal dimensions, side +1).
        std::vector<int> rows;
        for (auto& e : entries) {
            rowsOf(e);
            int r = 1;
            for (const IsoDimension& d : e) r = std::max(r, d.textRow + 1);
            rows.push_back(r);
        }
        const std::vector<double> offsets = stackDimensionOffsets(rows, DimensionOrientation::Horizontal, +1, style);
        for (std::size_t i = 0; i < entries.size(); ++i)
            for (IsoDimension& d : entries[i]) {
                d.offset = offsets[i];
                out.push_back(std::move(d));
            }
    };
    const auto make = [&](const std::string& id, Vec3 p1, Vec3 p2, Vec3 shift) {
        IsoDimension d;
        d.id = viewId + "/" + id;
        d.p1 = p1;
        d.p2 = p2;
        d.shift = shift;
        return d;
    };

    // Length along the front-bottom edge, shifted towards the viewer (-Y): chain of floor items first.
    std::vector<std::vector<IsoDimension>> length;
    if (run != nullptr) {
        const auto levels = detail::chainLevels(detail::floorSpans(*run), viewId, "iso.", DimensionOrientation::Horizontal,
                                                0, options.gapTolerance);
        for (const auto& level : levels) {
            if (level.size() == 1 && std::fabs(measuredValue(level.front()) - (hi.x - lo.x)) <= core::kLengthEps) continue;
            std::vector<IsoDimension> chain;
            for (const Dimension& d : level)
                chain.push_back(make(d.id.substr(viewId.size() + 1), {d.p1.x, lo.y, lo.z}, {d.p2.x, lo.y, lo.z}, {0, -1, 0}));
            length.push_back(std::move(chain));
        }
    }
    length.push_back({make("dim.iso.length", {lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {0, -1, 0})});
    stack(std::move(length));
    // Depth along the bottom edge of the end of the furniture that faces the viewer, shifted away
    // from it, and height at the outer vertical edge on the other side: seen from the front right,
    // depth on the right (+X) and height at the left (-X); seen from the front left the mirror
    // image. (The bottom edge of the end facing away lies behind the furniture: a line shifted
    // from it would cross the picture.)
    if (direction == IsoDirection::FrontRight) {
        stack({{make("dim.iso.depth", {hi.x, lo.y, lo.z}, {hi.x, hi.y, lo.z}, {1, 0, 0})}});
        stack({{make("dim.iso.height", {lo.x, lo.y, lo.z}, {lo.x, lo.y, hi.z}, {-1, 0, 0})}});
    } else {
        stack({{make("dim.iso.depth", {lo.x, lo.y, lo.z}, {lo.x, hi.y, lo.z}, {-1, 0, 0})}});
        stack({{make("dim.iso.height", {hi.x, lo.y, lo.z}, {hi.x, lo.y, hi.z}, {1, 0, 0})}});
    }
    return out;
}

void renderIsoDimension(const IsoDimension& d, IsoDirection direction, const ViewPlacement& placement,
                        double paperScale, const DimensionStyle& style, std::vector<Primitive>& out) {
    if (!(paperScale > 0) || !(placement.scale > 0)) return;
    const auto paper = [&](Vec3 p) { return placement.toPaper(isoProject(direction, p)); };
    const Vec3 displacement = d.shift * (d.offset / paperScale);
    const Vec2 a = paper(d.p1 + displacement), b = paper(d.p2 + displacement);
    const Vec2 e1 = paper(d.p1), e2 = paper(d.p2);
    const double len = length(b - a);
    if (!(len > core::kLengthEps)) return;
    const Vec2 dir = (b - a) * (1.0 / len);
    // Extension lines run along the shift direction: from a gap beyond the edge to an overshoot
    // beyond the dimension line.
    for (const auto& [edge, end] : {std::pair{e1, a}, std::pair{e2, b}}) {
        const double dist = length(end - edge);
        if (dist <= style.extensionGap) continue;
        const Vec2 u = (end - edge) * (1.0 / dist);
        out.emplace_back(makeLine(edge + u * style.extensionGap, end + u * style.extensionOvershoot, d.id));
    }
    const bool outside = len < 2.5 * style.arrowSize;
    const auto arrow = [&](Vec2 tip, Vec2 pointing) {
        Marker m;
        m.kind = MarkerKind::Arrow;
        m.position = tip;
        m.angleDeg = angleDeg(pointing);
        m.size = style.arrowSize;
        m.elementId = d.id;
        return m;
    };
    if (outside) {
        const double tail = style.arrowSize * 1.6;
        out.emplace_back(makeLine(a - dir * tail, b + dir * tail, d.id));
        out.emplace_back(arrow(a, dir));
        out.emplace_back(arrow(b, -dir));
    } else {
        out.emplace_back(makeLine(a, b, d.id));
        out.emplace_back(arrow(a, -dir));
        out.emplace_back(arrow(b, dir));
    }
    // Text parallel to the line, reading left to right or bottom to top, on the outer side of the line.
    double rotation = angleDeg(dir);
    if (rotation > 90.0 + 1e-9) rotation -= 180.0;
    if (rotation <= -90.0 + 1e-9) rotation += 180.0;
    Vec2 up{-std::sin(core::degToRad(rotation)), std::cos(core::degToRad(rotation))};
    const Vec2 outward = (a - e1) + (b - e2); // from the measured edge to the dimension line
    // Outer side below the reading direction: the text hangs from its top below the line (on the
    // baseline it would stand across the line).
    const bool below = dot(up, outward) < 0;
    if (below) up = up * -1.0;
    const double distance = style.textGap + static_cast<double>(std::max(d.textRow, 0)) * (style.textHeight + style.textGap);
    Text t;
    t.position = (a + b) * 0.5 + up * distance;
    t.height = style.textHeight;
    t.hAlign = HAlign::Center;
    t.vAlign = below ? VAlign::Top : VAlign::Baseline;
    t.rotationDeg = rotation;
    t.text = isoText(d, style);
    t.elementId = d.id;
    out.emplace_back(std::move(t));
}

} // namespace fos::drawings
