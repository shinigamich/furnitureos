// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/context_actions.hpp"

#include "fos/app/cabinet_parts.hpp"
#include "fos/app/distribute_panels.hpp"
#include "fos/app/edit_tools.hpp"
#include "fos/app/group_actions.hpp"
#include "fos/app/interior_rows.hpp"
#include "fos/app/item_clipboard.hpp"
#include "fos/project/merge.hpp"
#include "fos/project/panel_ops.hpp"

#include <algorithm>

namespace fos::app {
namespace {

core::Error notFound(std::string message) { return core::makeError(core::ErrorCode::NotFound, std::move(message)); }
core::Error invalid(std::string message) {
    return core::makeError(core::ErrorCode::InvalidArgument, std::move(message));
}

/// The cabinet `itemId` whose interior root may take a shelf / divider, or the reason it may not.
core::Result<const furniture::CabinetDefinition*> undividedCabinet(const project::Project& project,
                                                                   const std::string& itemId) {
    const project::Item* item = project.findItem(itemId);
    if (item == nullptr) return notFound("There is no item '" + itemId + "' in the project.");
    const furniture::CabinetDefinition* cab = item->cabinet();
    if (cab == nullptr) return invalid("'" + item->name() + "' is a panel, not a cabinet: it has no interior.");
    if (cab->desk || cab->applianceGap)
        return invalid("'" + item->name() + "' is a desk or an appliance gap: it has no shelf interior.");
    const furniture::Section& root = cab->interior;
    if (root.split != furniture::SplitDirection::None)
        return invalid("The interior of '" + item->name() +
                       "' is already divided: add the shelf or divider to one of its sections in the Interior tab.");
    if (root.hangingRail || root.innerDrawers)
        return invalid("The interior of '" + item->name() +
                       "' holds a hanging rail or inner drawers: edit it in the Interior tab.");
    return cab;
}

bool canTakeShelf(const project::Project& project, const std::string& itemId) {
    return undividedCabinet(project, itemId).ok();
}

} // namespace

bool ContextMenuPlan::has(ContextAction a) const { return std::find(actions.begin(), actions.end(), a) != actions.end(); }

Selection contextSelection(const Session& session, const std::string& partId) {
    const Selection& current = session.selection();
    if (partId.empty()) return {};
    const std::string itemId = session.itemOfPart(partId);
    if (itemId.empty()) return {};
    // Inside the current selection: keep it (the menu acts on everything selected).
    const auto& parts = current.partIds;
    if (std::find(parts.begin(), parts.end(), partId) != parts.end()) return current;
    if (parts.empty() && current.allItems().size() > 1) {
        const auto items = current.allItems();
        if (std::find(items.begin(), items.end(), itemId) != items.end()) return current;
    }
    const project::Item* item = session.project().findItem(itemId);
    if (item != nullptr && !item->isCabinet()) return Selection{itemId, {}, {}};
    return Selection{itemId, {partId}, {}};
}

ContextMenuPlan planContextMenu(const Session& session, const ContextQuery& query) {
    using A = ContextAction;
    ContextMenuPlan plan;
    const project::Project& project = session.project();
    const Selection& sel = session.selection();
    const auto items = sel.allItems();
    auto add = [&plan](std::initializer_list<A> list) { plan.actions.insert(plan.actions.end(), list); };
    auto separator = [&plan] {
        if (!plan.actions.empty() &&
            (plan.separators.empty() || plan.separators.back() != plan.actions.size()))
            plan.separators.push_back(plan.actions.size());
    };

    if (items.empty()) {
        plan.kind = ContextTargetKind::Empty;
        add({A::DrawPanelHere});
        if (query.clipboardHasItems) add({A::Paste});
        add({A::AddFromTemplate});
        separator();
        add({A::ZoomExtents});
        if (query.viewHasHidden) add({A::ShowAll});
        if (!project.items.empty()) add({A::SelectAll});
        return plan;
    }

    plan.itemId = sel.itemId;
    const project::Item* item = project.findItem(sel.itemId);
    const bool single = items.size() == 1;
    if (!single || sel.partIds.size() > 1 || item == nullptr) {
        plan.kind = ContextTargetKind::Items;
    } else if (item->isProfile()) {
        plan.kind = ContextTargetKind::Items; // profile (ADR-0010): item actions only
    } else if (!item->isCabinet()) {
        plan.kind = ContextTargetKind::Panel;
        plan.partId = item->panel()->panel.id.str();
    } else if (sel.partIds.size() == 1) {
        plan.kind = ContextTargetKind::CabinetPart;
        plan.partId = sel.partIds.front();
        plan.slot = partSlot(sel.itemId, plan.partId).value_or(std::string{});
        if (plan.slot.empty()) plan.kind = ContextTargetKind::Cabinet;
    } else {
        plan.kind = ContextTargetKind::Cabinet;
    }

    add({A::Properties});
    if (single) add({A::EditSize, A::Rename});
    separator();
    add({A::Move, A::Rotate90});
    separator();
    add({A::Copy, A::Cut});
    if (query.clipboardHasItems) add({A::Paste});
    add({A::Duplicate, A::MirrorCopy, A::Array, A::Delete});

    const bool panelTarget = plan.kind == ContextTargetKind::Panel || plan.kind == ContextTargetKind::CabinetPart;
    if (panelTarget) {
        separator();
        if (!project.libraries.materials.empty()) add({A::Material});
        add({A::EdgeBands});
        if (plan.kind == ContextTargetKind::Panel) add({A::Machining});
    }
    if (!project.libraries.edgeBands.empty()) {
        if (!panelTarget) separator();
        add({A::CloseEdges});
    }
    if (items.size() == 2 && sel.partIds.empty() && session.resolved() != nullptr &&
        std::all_of(items.begin(), items.end(), [&](const std::string& id) {
            const project::Item* it = project.findItem(id);
            return it != nullptr && it->panel() != nullptr;
        }) &&
        suggestedBoardOrientation(project, *session.resolved(), items))
        add({A::PanelsBetween});
    if (plan.kind == ContextTargetKind::Cabinet || plan.kind == ContextTargetKind::CabinetPart) {
        const furniture::CabinetDefinition* cab = item->cabinet();
        separator();
        if (!cab->desk && !cab->applianceGap) add({A::Interior});
        if (canTakeShelf(project, sel.itemId)) add({A::AddShelf, A::AddDivider});
        if (single) add({A::ConvertToPanels}); // every part hand-editable (project/explode.hpp)
    }
    separator();
    add({A::ConnectNeighbours, A::Group});
    if (!contextGroup(project, items).empty()) add({A::Ungroup});
    if (single) add({A::SaveAsComponent});
    separator();
    add({A::Hide, A::Isolate});
    if (query.viewHasHidden) add({A::ShowAll});
    add({A::SelectAll});
    return plan;
}

core::Result<project::Command> contextMaterialCommand(const project::Project& project, const ContextMenuPlan& plan,
                                                      const std::string& materialId) {
    if (project.libraries.findMaterial(domain::MaterialId(materialId)) == nullptr)
        return notFound("There is no material '" + materialId + "' in the project libraries.");
    const project::Item* item = project.findItem(plan.itemId);
    if (item == nullptr) return notFound("There is no item '" + plan.itemId + "' in the project.");
    if (plan.kind == ContextTargetKind::Panel && item->panel() != nullptr) {
        project::PanelProperties p = project::panelProperties(*item->panel());
        p.material = domain::MaterialId(materialId);
        return project::commands::setPanelProperties(plan.itemId, p);
    }
    if (plan.kind == ContextTargetKind::CabinetPart && item->cabinet() != nullptr && !plan.slot.empty())
        return partMaterialCommand(*item->cabinet(), plan.slot, materialId);
    return invalid("The selection is not a single panel: select one panel or one cabinet part to change its material.");
}

core::Result<project::Command> contextEdgeBandCommand(const project::Project& project, const ContextMenuPlan& plan,
                                                      const EdgeBandChange& change) {
    if (change.bandId && project.libraries.findEdgeBand(domain::EdgeBandId(*change.bandId)) == nullptr)
        return notFound("There is no edge band '" + *change.bandId + "' in the project libraries.");
    const project::Item* item = project.findItem(plan.itemId);
    if (item == nullptr) return notFound("There is no item '" + plan.itemId + "' in the project.");
    std::optional<domain::EdgeBandId> band;
    if (change.bandId) band = domain::EdgeBandId(*change.bandId);
    if (plan.kind == ContextTargetKind::Panel && item->panel() != nullptr) {
        project::PanelProperties p = project::panelProperties(*item->panel());
        if (change.scope == EdgeBandChange::Scope::All) p.edges.fill(band);
        else p.edges[static_cast<std::size_t>(change.side)] = band;
        return project::commands::setPanelProperties(plan.itemId, p);
    }
    if (plan.kind == ContextTargetKind::CabinetPart && item->cabinet() != nullptr && !plan.slot.empty()) {
        if (change.scope == EdgeBandChange::Scope::One) {
            const EdgeOverrideChoice choice = band ? EdgeOverrideChoice{EdgeOverrideChoice::Kind::Band, *change.bandId}
                                                   : EdgeOverrideChoice{EdgeOverrideChoice::Kind::Raw, {}};
            return partEdgeCommand(*item->cabinet(), plan.slot, change.side, choice);
        }
        furniture::PartOverride o = currentOverride(*item->cabinet(), plan.slot);
        for (const domain::EdgeSide side : domain::kAllEdges) o.edges[side] = band;
        return project::commands::setPartOverride(plan.itemId, plan.slot, o);
    }
    return invalid("The selection is not a single panel: select one panel or one cabinet part to change its edges.");
}

core::Result<project::Command> addShelfCommand(const project::Project& project, const std::string& itemId) {
    auto cab = undividedCabinet(project, itemId);
    if (!cab) return cab.error();
    return project::commands::setShelfCount(itemId, "", cab.value()->interior.shelfCount + 1);
}

core::Result<project::Command> addDividerCommand(const project::Project& project, const std::string& itemId) {
    auto cab = undividedCabinet(project, itemId);
    if (!cab) return cab.error();
    return splitCommand(itemId, "", furniture::SplitDirection::Vertical, 2);
}

core::Result<std::vector<std::string>> pasteItemsAt(Session& session, const std::string& text, geometry::Vec3 point) {
    auto source = itemsFromClipboard(text);
    if (!source) return source.error();
    const auto resolvedSource = project::resolve(source.value());
    if (!resolvedSource) return resolvedSource.error();
    std::vector<std::string> sourceIds;
    for (const auto& item : source.value().items) sourceIds.push_back(item.id());
    const auto box = itemsBounds(resolvedSource.value(), sourceIds);
    if (!box) return box.error();
    project::MergeRequest request;
    request.conflictPolicy = formats::ConflictPolicy::RenameWithNewId;
    // Minimum corner of the pasted group: (point.x, point.y, unchanged height).
    request.offset = geometry::Transform::translation({point.x - box.value().min.x, point.y - box.value().min.y, 0});
    const auto plan = project::planMerge(session.project(), source.value(), request);
    if (!plan) return plan.error();
    std::vector<std::string> ids;
    for (const auto& item : plan.value().items) ids.push_back(item.newId);
    auto command = project::commands::mergeItems(std::move(source).value(), request);
    command.label = ids.size() == 1 ? project::CommandLabel{"Paste {0}", {ids.front()}}
                                    : project::CommandLabel{"Paste {0} items", {std::to_string(ids.size())}};
    if (auto r = session.execute(command); !r) return r.error();
    session.selectItems(ids);
    return ids;
}

std::vector<project::EdgeTarget> edgeTargets(const Session& session) {
    std::vector<project::EdgeTarget> out;
    const Selection& sel = session.selection();
    if (!sel.partIds.empty()) {
        for (const std::string& part : sel.partIds) {
            const std::string item = session.itemOfPart(part);
            if (!item.empty()) out.push_back({item, part});
        }
        return out;
    }
    for (const std::string& item : sel.allItems()) out.push_back({item, {}});
    return out;
}

core::Result<project::Command> closeEdgesCommand(const Session& session, const std::string& bandId,
                                                 project::EdgeFilter filter) {
    auto targets = edgeTargets(session);
    if (targets.empty()) return invalid("Select the panels or cabinets whose open edges get the edge band.");
    return project::commands::bandOpenEdges(std::move(targets), bandId, filter);
}

} // namespace fos::app
