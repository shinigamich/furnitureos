// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/project/assembly_component.hpp"

#include "fos/project/codec.hpp"
#include "fos/project/limits.hpp"
#include "fos/project/resolve.hpp"

#include <algorithm>
#include <map>
#include <set>

namespace fos::project {
namespace {

using formats::Json;

core::Error parseError(const std::string& path, const std::string& message) {
    return core::makeError(core::ErrorCode::ParseError, path + ": " + message, path);
}

geometry::Transform placementOf(const Item& item) { return item.placement(); }

void setPlacement(Item& item, const geometry::Transform& t) {
    if (auto* c = item.cabinet()) c->placement = t;
    else if (auto* pr = item.profile()) pr->placement = t;
    else item.panel()->placement = t;
}

template <class T> void appendNew(std::vector<T>& to, const std::vector<T>& from) {
    for (const auto& e : from)
        if (std::none_of(to.begin(), to.end(), [&](const T& x) { return x.id == e.id; })) to.push_back(e);
}

template <class T>
core::Result<void> embedded(const std::vector<T>& list, const std::vector<std::string>& ids, const char* what,
                            const std::string& path, const std::string& itemId) {
    for (const auto& id : ids)
        if (std::none_of(list.begin(), list.end(), [&](const T& e) { return e.id.str() == id; }))
            return parseError(path + "/library", "item \"" + itemId + "\" references " + what + " \"" + id +
                                                     "\" which is not embedded in the component.");
    return {};
}

} // namespace

bool isGroupComponent(const Component& component) {
    return component.extra.is_object() && component.extra.contains(kGroupComponentKey);
}

core::Result<GroupComponentContent> groupComponentContent(const Component& component, std::string_view pathView) {
    const std::string path = std::string(pathView) + "/" + kGroupComponentKey;
    if (!isGroupComponent(component))
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "Component \"" + component.meta.name + "\" is not a group component.");
    const Json& j = component.extra.at(kGroupComponentKey);
    if (!j.is_object()) return parseError(path, "expected an object");
    GroupComponentContent out;
    if (!j.contains("root") || !j.at("root").is_string() || j.at("root").get<std::string>().empty())
        return parseError(path + "/root", "expected a non-empty group id");
    out.root = j.at("root").get<std::string>();
    for (const char* key : {"items", "groups"})
        if (!j.contains(key) || !j.at(key).is_array()) return parseError(path + "/" + key, "expected an array");
    if (j.at("items").empty()) return parseError(path + "/items", "a group component needs at least one item");
    if (j.at("items").size() > limits::kMaxItems)
        return parseError(path + "/items", "more than " + std::to_string(limits::kMaxItems) + " items");
    if (j.at("groups").size() > limits::kMaxGroups)
        return parseError(path + "/groups", "more than " + std::to_string(limits::kMaxGroups) + " groups");
    for (std::size_t i = 0; i < j.at("items").size(); ++i) {
        const std::string at = path + "/items/" + std::to_string(i);
        auto item = itemFromJson(j.at("items")[i], at);
        if (!item) return item.error();
        const LibraryRefs refs = libraryReferences(item.value());
        const auto& lib = component.library;
        if (auto r = embedded(lib.materials, refs.materials, "material", std::string(pathView), item.value().id()); !r)
            return r.error();
        if (auto r = embedded(lib.edgeBands, refs.edgeBands, "edge band", std::string(pathView), item.value().id()); !r)
            return r.error();
        if (auto r = embedded(lib.hardware, refs.hardware, "hardware definition", std::string(pathView),
                              item.value().id());
            !r)
            return r.error();
        if (auto r = embedded(lib.profileSections, refs.profileSections, "profile section", std::string(pathView),
                              item.value().id());
            !r)
            return r.error();
        out.items.push_back(std::move(item.value()));
    }
    for (std::size_t i = 0; i < j.at("groups").size(); ++i) {
        auto g = groupFromJson(j.at("groups")[i], path + "/groups/" + std::to_string(i));
        if (!g) return g.error();
        out.groups.push_back(std::move(g.value()));
    }
    // Self-consistency: the content must form a valid project of its own.
    Project check;
    check.items = out.items;
    check.groups = out.groups;
    if (check.findGroup(out.root) == nullptr)
        return parseError(path + "/root", "group \"" + out.root + "\" is not among the stored groups");
    std::set<std::string> ids;
    for (const auto& item : out.items)
        if (!ids.insert(item.id()).second) return parseError(path + "/items", "duplicate item id \"" + item.id() + "\"");
    if (auto r = checkGroups(check); !r) return parseError(path + "/groups", r.error().message);
    if (groupItems(check, out.root).size() != out.items.size() ||
        nestedGroups(check, out.root).size() + 1 != out.groups.size())
        return parseError(path, "every stored item and group must belong to the root group \"" + out.root + "\"");
    return out;
}

core::Result<Component> makeGroupComponent(const Project& project, const std::string& groupId,
                                           formats::ComponentMeta meta) {
    const Group* root = project.findGroup(groupId);
    if (root == nullptr)
        return core::makeError(core::ErrorCode::NotFound, "The project has no group \"" + groupId + "\".", groupId);
    const auto itemIds = groupItems(project, groupId);
    if (itemIds.empty())
        return core::makeError(core::ErrorCode::InvalidArgument, "Group \"" + root->name + "\" has no items.", groupId);
    geometry::Aabb box;
    Component out;
    std::vector<Item> items;
    for (const auto& id : itemIds) {
        auto assembly = generateItem(project, id);
        if (!assembly)
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "Item \"" + id + "\" of group \"" + root->name +
                                       "\" cannot be generated, so the group cannot become a component: " +
                                       assembly.error().message,
                                   id);
        box.expand(assembly.value().bounds().transformed(project.findItem(id)->placement()));
        formats::ComponentMeta single;
        single.id = "single";
        single.name = "single";
        single.previewSize = {1, 1, 1}; // skips makeComponent's own generation
        auto one = makeComponent(project, id, single);
        if (!one) return one.error();
        appendNew(out.library.materials, one.value().library.materials);
        appendNew(out.library.edgeBands, one.value().library.edgeBands);
        appendNew(out.library.hardware, one.value().library.hardware);
        appendNew(out.library.profileSections, one.value().library.profileSections);
        items.push_back(*project.findItem(id));
    }
    const geometry::Transform toOrigin = geometry::Transform::translation(box.min * -1.0);
    Json itemsJson = Json::array();
    for (auto& item : items) {
        setPlacement(item, toOrigin * placementOf(item));
        itemsJson.push_back(toJson(item));
    }
    Json groupsJson = Json::array();
    groupsJson.push_back(toJson(*root));
    for (const auto& id : nestedGroups(project, groupId)) groupsJson.push_back(toJson(*project.findGroup(id)));
    out.item = items.front();
    out.extra[kGroupComponentKey] = Json{{"root", groupId}, {"items", std::move(itemsJson)}, {"groups", std::move(groupsJson)}};
    if (meta.name.empty()) meta.name = root->name.empty() ? groupId : root->name;
    if (meta.id.empty()) {
        std::string s;
        bool dash = false;
        for (char c : meta.name) {
            const bool alnum = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z');
            if (!alnum) {
                dash = true;
                continue;
            }
            if (dash && !s.empty()) s += '-';
            dash = false;
            s += (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
        }
        meta.id = "comp." + (s.empty() ? std::string("component") : s);
    }
    if (meta.previewSize == formats::PreviewSize{}) {
        const geometry::Vec3 size = box.size();
        meta.previewSize = {size.x, size.z, size.y};
    }
    out.meta = std::move(meta);
    return out;
}

Command insertGroupComponent(Component component, std::string newGroupId, geometry::Transform placement,
                             formats::ConflictPolicy policy) {
    Command c;
    c.label = {"Insert component {0} as {1}", {component.meta.name, newGroupId}};
    c.apply = [component = std::move(component), newGroupId, placement, policy](Project& p) -> core::Result<Affected> {
        auto content = groupComponentContent(component);
        if (!content) return content.error();
        if (newGroupId.empty())
            return core::makeError(core::ErrorCode::InvalidArgument, "The inserted group needs a non-empty id.");
        if (!placement.isRigid())
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "The placement of \"" + newGroupId + "\" is not a proper rotation plus translation.",
                                   newGroupId);
        // New ids: items "<g>.<k>", nested groups "<g>.g<k>", the root group "<g>".
        std::map<std::string, std::string> ids;
        for (std::size_t k = 0; k < content.value().items.size(); ++k)
            ids[content.value().items[k].id()] = newGroupId + "." + std::to_string(k + 1);
        std::size_t nested = 0;
        for (const auto& g : content.value().groups)
            ids[g.id] = g.id == content.value().root ? newGroupId : newGroupId + ".g" + std::to_string(++nested);
        for (const auto& [from, to] : ids)
            if (p.findItem(to) != nullptr || p.findGroup(to) != nullptr)
                return core::makeError(core::ErrorCode::AlreadyExists,
                                       "The id \"" + to + "\" is already used by an item or a group.", to);
        const std::string firstId = ids.at(content.value().items.front().id());
        // Library merge exactly as insertComponent(component, firstId, ...): same report, same remap.
        Component first = component;
        first.item = content.value().items.front();
        auto plan = planComponentInsert(p, first, policy, componentIdGenerator(firstId));
        if (!plan) return plan.error();
        LibraryRemap remap;
        for (const auto& e : plan.value().entries) {
            if (e.action != formats::MergeAction::Renamed) continue;
            auto& map = e.category == formats::LibraryCategory::Material         ? remap.materials
                        : e.category == formats::LibraryCategory::EdgeBand       ? remap.edgeBands
                        : e.category == formats::LibraryCategory::ProfileSection ? remap.profileSections
                                                                                 : remap.hardware;
            map[e.incomingId] = e.resultId;
        }
        auto inserted = insertComponent(first, firstId, placement * first.item.placement(), policy).apply(p);
        if (!inserted) return inserted.error();
        Affected a = inserted.value();
        for (std::size_t k = 0; k < content.value().items.size(); ++k) {
            Item item = content.value().items[k];
            const std::string id = ids.at(item.id());
            if (k == 0) { // restore the stored name (insertComponent uses the component name)
                Item* added = p.findItem(id);
                if (auto* cab = added->cabinet()) cab->name = item.name();
                else if (auto* prof = added->profile()) prof->name = item.name();
                else added->panel()->panel.name = item.name();
                continue;
            }
            remapLibraryReferences(item, remap);
            const geometry::Transform t = placement * item.placement();
            if (auto* cab = item.cabinet()) {
                cab->id = domain::AssemblyId(id);
                cab->placement = t;
            } else if (auto* prof = item.profile()) {
                prof->id = domain::AssemblyId(id);
                prof->partId = domain::PartId(id + "/profile");
                prof->placement = t;
            } else {
                PanelItem& pn = *item.panel();
                pn.id = domain::AssemblyId(id);
                pn.panel.id = domain::PartId(id + "/panel");
                pn.placement = t;
            }
            p.items.push_back(std::move(item));
            a.items.push_back(id);
        }
        for (const auto& source : content.value().groups) {
            Group g = source;
            g.id = ids.at(source.id);
            if (source.id == content.value().root) g.name = component.meta.name;
            for (auto& m : g.members) m = ids.at(m);
            for (auto& b : g.bindings) b.target = ids.at(b.target);
            p.groups.push_back(std::move(g));
        }
        return a;
    };
    return c;
}

} // namespace fos::project
