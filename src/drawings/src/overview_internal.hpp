// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/drawings/overview.hpp"

#include <string>
#include <vector>

namespace fos::drawings::detail {

/// Range of one item along a dimensioned axis.
struct Span {
    std::string id;
    double a = 0, b = 0;
};

/// Chain levels of `spans` (sorted by a): consecutive spans on one level give a width dimension
/// per span and a gap dimension per gap above `gapTolerance`; a span that overlaps the previous
/// span of every existing level opens a new level. Ids: "<viewId>/dim.<tag>width[<id>]" and
/// "<viewId>/dim.<tag>gap[<idA>..<idB>]". Horizontal: anchors at v = `anchor`; vertical: at u = `anchor`.
std::vector<std::vector<Dimension>> chainLevels(const std::vector<Span>& spans, const std::string& viewId,
                                                const std::string& tag, DimensionOrientation orientation,
                                                double anchor, double gapTolerance);

/// Greedy text rows for a chain (as autoDimensionView): see Dimension::textRow.
void assignTextRows(std::vector<Dimension>& chain, double scale, const DimensionStyle& style);

/// Stacks `entries` (each a chain or single dimension) on `side` (-1 below/left, +1 above/right)
/// of the view with stackDimensionOffsets() and appends them to `out`.
void stackEntries(std::vector<std::vector<Dimension>> entries, DimensionOrientation orientation, int side, double scale,
                  const DimensionStyle& style, std::vector<Dimension>& out);

/// A dimension between two coordinates along an axis, anchored at `anchor` on the other axis.
Dimension makeDimension(const std::string& id, DimensionOrientation orientation, double from, double to,
                        double anchor);

/// The chain of `items` of the given classes as spans (assembly ids), sorted by x0.
std::vector<Span> floorSpans(const Run& run);
std::vector<Span> wallSpans(const Run& run);

/// Assembly of `assemblies` in frame `toFrame` (part placement = toFrame * assembly * part).
domain::Assembly assemblyIn(const geometry::Transform& toFrame, const std::vector<const domain::Assembly*>& assemblies,
                            const std::string& id, const std::string& name);

} // namespace fos::drawings::detail
