// SPDX-License-Identifier: AGPL-3.0-only
// Undoable commands of the per-panel editors (panel_ops.hpp).
#include "fos/project/panel_ops.hpp"

#include <cmath>
#include <set>
#include <sstream>

namespace fos::project::commands {
namespace {

core::Error noItem(const std::string& id) {
    return core::makeError(core::ErrorCode::NotFound, "The project has no furniture item \"" + id + "\".", id);
}

core::Result<PanelItem*> findPanel(Project& p, const std::string& itemId) {
    Item* item = p.findItem(itemId);
    if (item == nullptr) return noItem(itemId);
    if (item->panel() == nullptr)
        return core::makeError(core::ErrorCode::InvalidArgument, "Item \"" + itemId + "\" is a cabinet, not a panel.", itemId);
    return item->panel();
}

Affected affected(std::vector<std::string> ids) {
    Affected a;
    a.items = std::move(ids);
    return a;
}

std::string size(const domain::Part& part) {
    std::ostringstream s;
    s.precision(10);
    s << part.length << " x " << part.width << " x " << part.thickness << " mm";
    return s.str();
}

bool sameSize(const domain::Part& a, const domain::Part& b) {
    return std::abs(a.length - b.length) <= core::kLengthEps && std::abs(a.width - b.width) <= core::kLengthEps &&
           std::abs(a.thickness - b.thickness) <= core::kLengthEps;
}

} // namespace

Command setPanelProperties(std::string itemId, PanelProperties properties) {
    Command c;
    c.label = {"Change properties of panel {0}", {itemId}};
    c.apply = [itemId, properties](Project& p) -> core::Result<Affected> {
        auto panel = findPanel(p, itemId);
        if (!panel) return panel.error();
        if (properties.name.empty())
            return core::makeError(core::ErrorCode::InvalidArgument, "Panel item \"" + itemId + "\" needs a non-empty name.", itemId);
        if (p.libraries.findMaterial(properties.material) == nullptr)
            return core::makeError(core::ErrorCode::NotFound,
                                   "Material \"" + properties.material.str() + "\" is not in the project library.",
                                   properties.material.str());
        for (std::size_t i = 0; i < properties.edges.size(); ++i)
            if (const auto& band = properties.edges[i]; band && p.libraries.findEdgeBand(*band) == nullptr)
                return core::makeError(core::ErrorCode::NotFound,
                                       std::string("Edge band \"") + band->str() + "\" of edge " +
                                           domain::toString(static_cast<domain::EdgeSide>(i)) +
                                           " is not in the project library.",
                                       band->str());
        PanelItem updated = *panel.value();
        updated.panel.name = properties.name;
        updated.panel.role = properties.role;
        updated.panel.material = properties.material;
        updated.panel.edges = properties.edges;
        updated.grain = properties.grain;
        if (auto g = furniture::generatePanel(updated.panel, p.libraries); !g) return g.error();
        *panel.value() = std::move(updated);
        return affected({itemId});
    };
    return c;
}

Command setPanelOperations(std::string itemId, std::vector<PanelOperation> operations) {
    Command c;
    c.label = {"Edit machining of panel {0}", {itemId}};
    c.apply = [itemId, operations](Project& p) -> core::Result<Affected> {
        auto panel = findPanel(p, itemId);
        if (!panel) return panel.error();
        if (auto r = checkPanelOperations(operations); !r) return r.error();
        panel.value()->operations = operations;
        return affected({itemId});
    };
    return c;
}

Command copyPanelOperations(std::string sourceItemId, std::vector<std::string> targetItemIds, CopyMode mode) {
    Command c;
    c.label = {"Copy machining of panel {0} to {1} panels", {sourceItemId, std::to_string(targetItemIds.size())}};
    c.apply = [sourceItemId, targetItemIds, mode](Project& p) -> core::Result<Affected> {
        auto source = findPanel(p, sourceItemId);
        if (!source) return source.error();
        const std::vector<PanelOperation> ops = source.value()->operations;
        auto sourcePart = panelPart(p, sourceItemId);
        if (!sourcePart) return sourcePart.error();
        if (targetItemIds.empty())
            return core::makeError(core::ErrorCode::InvalidArgument, "Choose at least one panel to copy the machining to.");
        std::set<std::string> seen;
        for (const std::string& id : targetItemIds) {
            if (id == sourceItemId)
                return core::makeError(core::ErrorCode::InvalidArgument,
                                       "Panel \"" + id + "\" is the source; it cannot also be a target.", id);
            if (!seen.insert(id).second)
                return core::makeError(core::ErrorCode::InvalidArgument, "Panel \"" + id + "\" is listed twice.", id);
            auto target = findPanel(p, id);
            if (!target) return target.error();
            auto part = panelPart(p, id);
            if (!part) return part.error();
            if (!sameSize(part.value(), sourcePart.value()))
                return core::makeError(core::ErrorCode::InvalidArgument,
                                       "Panel \"" + target.value()->panel.name + "\" (" + id + ") is " + size(part.value()) +
                                           " but the source panel is " + size(sourcePart.value()) +
                                           "; machining is only copied between panels of the same finished size.",
                                       id);
            std::vector<PanelOperation> result = mode == CopyMode::Replace ? std::vector<PanelOperation>{}
                                                                           : target.value()->operations;
            for (PanelOperation op : ops) {
                for (const auto& existing : result)
                    if (existing.id == op.id) {
                        op.id = nextPanelOperationId(result);
                        break;
                    }
                result.push_back(std::move(op));
            }
            if (auto r = checkPanelOperations(result); !r) return r.error();
            target.value()->operations = std::move(result);
        }
        std::vector<std::string> changed;
        for (const Item& item : p.items) // project order
            if (seen.count(item.id()) != 0) changed.push_back(item.id());
        return affected(std::move(changed));
    };
    return c;
}

Command mirrorPanelOperations(std::string itemId, MirrorPlane plane) {
    Command c;
    c.label = {plane == MirrorPlane::Length ? "Mirror machining of panel {0} end to end"
                                            : "Mirror machining of panel {0} side to side",
               {itemId}};
    c.apply = [itemId, plane](Project& p) -> core::Result<Affected> {
        auto panel = findPanel(p, itemId);
        if (!panel) return panel.error();
        auto part = panelPart(p, itemId);
        if (!part) return part.error();
        const domain::Part& d = part.value();
        panel.value()->operations =
            project::mirrorPanelOperations(panel.value()->operations, plane, d.length, d.width, d.thickness);
        return affected({itemId});
    };
    return c;
}

} // namespace fos::project::commands
