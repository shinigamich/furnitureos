// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/production/labels.hpp"

#include "collect.hpp"

#include <map>

namespace fos::production {

std::string Label::quantityText() const { return std::to_string(indexInGroup) + "/" + std::to_string(groupQuantity); }

LabelSet labels(const domain::Model& model, const LabelOptions& options, const Scope& scope) {
    // Labels go on workshop parts: bought-in parts (glass panes) are neither cut nor labelled.
    const auto collected = detail::collect(model, scope, detail::PartSet::Workshop);
    const PartList parts = detail::partList(model, collected);
    const CutList cuts = cutList(model, options.cutList, scope);

    // part number -> (1-based index in group, group size)
    std::map<int, std::pair<int, int>> position;
    for (const auto& g : cuts.rows)
        for (std::size_t i = 0; i < g.partNumbers.size(); ++i)
            position[g.partNumbers[i]] = {static_cast<int>(i) + 1, g.quantity};

    LabelSet out;
    out.diagnostics = parts.diagnostics;
    detail::noteBoughtIn(out.diagnostics, collected, "labels");
    out.labels.reserve(parts.rows.size());
    for (const auto& r : parts.rows) {
        Label l;
        l.projectName = options.projectName;
        l.assemblyName = r.assemblyName;
        l.partName = r.name;
        l.partId = r.partId;
        l.partNumber = r.number;
        l.length = r.length;
        l.width = r.width;
        l.thickness = r.thickness;
        l.cutLength = r.cutLength;
        l.cutWidth = r.cutWidth;
        l.materialMissing = r.materialMissing;
        l.materialName = r.materialMissing ? r.materialId.str() : r.materialName;
        for (std::size_t i = 0; i < 4; ++i) {
            const auto& e = r.edges[i];
            l.edgeCode += e.missing ? '?' : (e.banded() ? '1' : '0');
            l.edgeThickness[i] = e.thickness;
        }
        if (r.shaped) {
            l.shaped = true;
            if (r.outlineEdges.empty()) l.outlineEdgeCode.assign(static_cast<std::size_t>(r.outlineSegments), '0');
            for (const auto& e : r.outlineEdges) l.outlineEdgeCode += e.missing ? '?' : (e.banded() ? '1' : '0');
        }
        l.bend = r.bend;
        l.bendStraightAfter = r.bendStraightAfter;
        const auto pos = position.at(r.number); // every part is in exactly one group
        l.indexInGroup = pos.first;
        l.groupQuantity = pos.second;
        out.labels.push_back(std::move(l));
    }
    return out;
}

} // namespace fos::production
