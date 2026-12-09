// SPDX-License-Identifier: AGPL-3.0-only
// Automatic dimension chains of the project overview (elevation and plan of a run).
#include "fos/drawings/overview.hpp"
#include "overview_internal.hpp"

#include <algorithm>
#include <cmath>

namespace fos::drawings {
namespace detail {

Dimension makeDimension(const std::string& id, DimensionOrientation orientation, double from, double to,
                        double anchor) {
    Dimension d;
    d.id = id;
    d.orientation = orientation;
    if (orientation == DimensionOrientation::Horizontal) {
        d.p1 = {from, anchor};
        d.p2 = {to, anchor};
    } else {
        d.p1 = {anchor, from};
        d.p2 = {anchor, to};
    }
    return d;
}

std::vector<std::vector<Dimension>> chainLevels(const std::vector<Span>& spans, const std::string& viewId,
                                                const std::string& tag, DimensionOrientation orientation,
                                                double anchor, double gapTolerance) {
    struct Level {
        std::vector<const Span*> spans;
    };
    std::vector<Level> levels;
    for (const Span& s : spans) {
        Level* target = nullptr;
        for (Level& l : levels)
            if (s.a >= l.spans.back()->b - core::kLengthEps) {
                target = &l;
                break;
            }
        if (target == nullptr) {
            levels.emplace_back();
            target = &levels.back();
        }
        target->spans.push_back(&s);
    }
    std::vector<std::vector<Dimension>> out;
    for (const Level& l : levels) {
        std::vector<Dimension> chain;
        for (std::size_t i = 0; i < l.spans.size(); ++i) {
            const Span& s = *l.spans[i];
            if (i > 0) {
                const Span& prev = *l.spans[i - 1];
                if (s.a - prev.b > gapTolerance)
                    chain.push_back(makeDimension(viewId + "/dim." + tag + "gap[" + prev.id + ".." + s.id + "]",
                                                  orientation, prev.b, s.a, anchor));
            }
            chain.push_back(makeDimension(viewId + "/dim." + tag + "width[" + s.id + "]", orientation, s.a, s.b, anchor));
        }
        out.push_back(std::move(chain));
    }
    return out;
}

void assignTextRows(std::vector<Dimension>& chain, double scale, const DimensionStyle& style) {
    std::vector<std::vector<std::pair<double, double>>> rows;
    for (Dimension& d : chain) {
        const bool alongU = d.orientation == DimensionOrientation::Horizontal;
        const double c0 = (alongU ? d.p1.x : d.p1.y) * scale, c1 = (alongU ? d.p2.x : d.p2.y) * scale;
        const double half = estimateTextWidth(dimensionText(d, style.decimals), style.textHeight) * 0.5 + 0.5;
        const double mid = (c0 + c1) * 0.5;
        const double lo = mid - half, hi = mid + half;
        std::size_t row = 0;
        for (;; ++row) {
            if (row == rows.size()) rows.emplace_back();
            bool clash = false;
            for (const auto& [l, h] : rows[row]) clash = clash || (lo < h && l < hi);
            if (!clash) break;
        }
        rows[row].emplace_back(lo, hi);
        d.textRow = static_cast<int>(row);
    }
}

void stackEntries(std::vector<std::vector<Dimension>> entries, DimensionOrientation orientation, int side, double scale,
                  const DimensionStyle& style, std::vector<Dimension>& out) {
    std::vector<int> rows;
    for (auto& e : entries) {
        assignTextRows(e, scale, style);
        int r = 1;
        for (const Dimension& d : e) r = std::max(r, d.textRow + 1);
        rows.push_back(r);
    }
    const std::vector<double> offsets = stackDimensionOffsets(rows, orientation, side, style);
    for (std::size_t i = 0; i < entries.size(); ++i)
        for (Dimension& d : entries[i]) {
            d.offset = offsets[i];
            out.push_back(std::move(d));
        }
}

} // namespace detail

namespace {

using detail::chainLevels;
using detail::makeDimension;
using detail::Span;

constexpr DimensionOrientation kH = DimensionOrientation::Horizontal;
constexpr DimensionOrientation kV = DimensionOrientation::Vertical;

bool nearly(double a, double b) noexcept { return std::fabs(a - b) <= core::kLengthEps; }

/// Drops a level that consists of one dimension equal to the overall length.
void dropRedundant(std::vector<std::vector<Dimension>>& levels, double overall) {
    std::erase_if(levels, [&](const std::vector<Dimension>& l) {
        return l.size() == 1 && nearly(measuredValue(l.front()), overall);
    });
}

const RunItem* firstOf(const Run& run, RunItemClass c) {
    for (const RunItem& i : run.items)
        if (i.cls == c) return &i;
    return nullptr;
}

/// Floor-item chain levels + overall length below the view, `wallTag` chain above (elevation only).
void addHorizontal(const Run& run, const View& view, double scale, const DimensionStyle& style,
                   const OverviewOptions& options, bool withWall, std::vector<Dimension>& out) {
    const double overall = run.bounds.max.x - run.bounds.min.x;
    std::vector<std::vector<Dimension>> below =
        chainLevels(detail::floorSpans(run), view.id, "", kH, view.bounds.min.y, options.gapTolerance);
    dropRedundant(below, overall);
    below.push_back({makeDimension(view.id + "/dim.length", kH, run.bounds.min.x, run.bounds.max.x, view.bounds.min.y)});
    detail::stackEntries(std::move(below), kH, -1, scale, style, out);
    if (!withWall) return;
    std::vector<std::vector<Dimension>> above =
        chainLevels(detail::wallSpans(run), view.id, "wall.", kH, view.bounds.max.y, options.gapTolerance);
    detail::stackEntries(std::move(above), kH, +1, scale, style, out);
}

} // namespace

std::vector<Dimension> runElevationDimensions(const Run& run, const View& view, double scale,
                                              const DimensionStyle& style, const OverviewOptions& options) {
    std::vector<Dimension> out;
    if (view.bounds.empty() || run.items.empty() || !(scale > 0)) return out;
    addHorizontal(run, view, scale, style, options, true, out);

    // --- heights ---------------------------------------------------------------------------
    const RunItem* base = firstOf(run, RunItemClass::Base);
    if (base == nullptr) base = firstOf(run, RunItemClass::Tall);
    const RunItem* wall = firstOf(run, RunItemClass::Wall);
    const RunItem* worktop = firstOf(run, RunItemClass::Worktop);
    const RunItem* plinth = firstOf(run, RunItemClass::Plinth);
    const double floorZ = base != nullptr ? base->z0 : run.bounds.min.z;
    double worktopBottom = 0, worktopTop = 0;
    bool hasWorktop = false;
    if (worktop != nullptr) {
        worktopBottom = worktop->z0;
        worktopTop = worktop->z1;
        hasWorktop = true;
    } else if (base != nullptr && base->worktopTop > base->worktopBottom) {
        worktopBottom = base->worktopBottom;
        worktopTop = base->worktopTop;
        hasWorktop = true;
    }
    double plinthTop = base != nullptr ? base->plinthTop : 0;
    if (plinth != nullptr) plinthTop = std::max(plinthTop, plinth->z1);

    const double left = view.bounds.min.x;
    const double right = view.bounds.max.x;
    const double overallH = run.bounds.max.z - floorZ;
    std::vector<std::vector<Dimension>> leftEntries;
    {
        struct Seg {
            const char* name;
            double from, to;
        };
        std::vector<Seg> segs;
        double z = floorZ;
        const auto add = [&](const char* name, double to) {
            if (to - z > core::kLengthEps) {
                segs.push_back({name, z, to});
                z = to;
            }
        };
        if (base != nullptr) {
            if (plinthTop > floorZ + core::kLengthEps) add("plinth", plinthTop);
            add("carcass", hasWorktop ? worktopBottom : base->z1);
            if (hasWorktop) add("worktop", worktopTop);
        }
        if (wall != nullptr) {
            add("gap", wall->z0);
            add("wall", wall->z1);
        }
        std::vector<Dimension> chain;
        for (const Seg& s : segs)
            chain.push_back(makeDimension(view.id + "/dim.height[" + s.name + "]", kV, s.from, s.to, left));
        if (chain.size() > 1) leftEntries.push_back(std::move(chain));
    }
    leftEntries.push_back({makeDimension(view.id + "/dim.height.overall", kV, floorZ, run.bounds.max.z, left)});
    detail::stackEntries(std::move(leftEntries), kV, -1, scale, style, out);

    struct Level {
        const char* id;
        double top;
    };
    std::vector<Level> levels;
    if (hasWorktop) levels.push_back({"worktop", worktopTop});
    if (wall != nullptr) levels.push_back({"wall.bottom", wall->z0});
    if (const RunItem* tall = firstOf(run, RunItemClass::Tall)) levels.push_back({"tall", tall->z1});
    std::stable_sort(levels.begin(), levels.end(), [](const Level& l, const Level& r) { return l.top < r.top; });
    std::vector<std::vector<Dimension>> rightEntries;
    double previous = floorZ;
    for (const Level& l : levels) {
        if (l.top - previous <= core::kLengthEps || nearly(l.top - floorZ, overallH)) continue;
        previous = l.top;
        rightEntries.push_back({makeDimension(view.id + "/dim.height." + l.id, kV, floorZ, l.top, right)});
    }
    detail::stackEntries(std::move(rightEntries), kV, +1, scale, style, out);
    return out;
}

std::vector<Dimension> runPlanDimensions(const Run& run, const View& view, double scale, const DimensionStyle& style,
                                         const OverviewOptions& options) {
    std::vector<Dimension> out;
    if (view.bounds.empty() || run.items.empty() || !(scale > 0)) return out;
    addHorizontal(run, view, scale, style, options, false, out);

    struct YLine {
        double y;
        const char* label;
    };
    std::vector<YLine> ys;
    const auto range = [&](const char* name, bool (*is)(RunItemClass)) {
        double lo = 1e300, hi = -1e300;
        for (const RunItem& i : run.items)
            if (is(i.cls)) {
                lo = std::min(lo, i.y0);
                hi = std::max(hi, i.y1);
            }
        if (lo <= hi) {
            ys.push_back({lo, name});
            ys.push_back({hi, name});
        }
    };
    range("floor", [](RunItemClass c) { return c == RunItemClass::Base || c == RunItemClass::Tall; });
    range("wall", [](RunItemClass c) { return c == RunItemClass::Wall; });
    range("worktop", [](RunItemClass c) { return c == RunItemClass::Worktop; });
    std::stable_sort(ys.begin(), ys.end(), [](const YLine& l, const YLine& r) { return l.y < r.y; });
    std::vector<double> bounds;
    for (const YLine& l : ys)
        if (bounds.empty() || l.y - bounds.back() > core::kLengthEps) bounds.push_back(l.y);
    std::vector<std::vector<Dimension>> entries;
    if (bounds.size() > 2) {
        std::vector<Dimension> chain;
        for (std::size_t i = 0; i + 1 < bounds.size(); ++i)
            chain.push_back(makeDimension(view.id + "/dim.depth[" + core::formatLength(bounds[i]) + ".." +
                                              core::formatLength(bounds[i + 1]) + "]",
                                          kV, bounds[i], bounds[i + 1], view.bounds.min.x));
        entries.push_back(std::move(chain));
    }
    entries.push_back({makeDimension(view.id + "/dim.depth.overall", kV, run.bounds.min.y, run.bounds.max.y,
                                     view.bounds.min.x)});
    detail::stackEntries(std::move(entries), kV, -1, scale, style, out);
    return out;
}

} // namespace fos::drawings
