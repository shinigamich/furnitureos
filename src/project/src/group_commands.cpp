// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/project/group_commands.hpp"

#include "fos/parametric/expression.hpp"

#include <algorithm>
#include <set>

namespace fos::project::commands {
namespace {

core::Error invalid(const std::string& message, const std::string& entity = {}) {
    return core::makeError(core::ErrorCode::InvalidArgument, message, entity);
}

core::Error noGroup(const std::string& id) {
    return core::makeError(core::ErrorCode::NotFound, "The project has no group \"" + id + "\".", id);
}

/// Affected: every item inside the group (their grouping changed) plus `extra`.
Affected affectedOf(const Project& p, const std::string& groupId, const std::vector<std::string>& extra = {}) {
    Affected a;
    for (const auto& id : groupItems(p, groupId)) a.items.push_back(id);
    for (const auto& id : extra)
        if (std::find(a.items.begin(), a.items.end(), id) == a.items.end()) a.items.push_back(id);
    return a;
}

/// Runs `edit` on the group's graph, then applies the group's bindings.
template <class Edit>
core::Result<Affected> editGraph(Project& p, const std::string& groupId, Edit edit) {
    Group* g = p.findGroup(groupId);
    if (g == nullptr) return noGroup(groupId);
    if (auto r = edit(g->parameters); !r)
        return invalid("Group \"" + g->name + "\" (" + groupId + "): " + r.error().message, groupId);
    std::vector<std::string> changed;
    if (auto r = applyGroupBindings(p, groupId, changed); !r) return r.error();
    return affectedOf(p, groupId, changed);
}

std::string uniqueGroupName(const Project& p, const std::string& base) {
    for (int n = 2;; ++n) {
        std::string name = base + " " + std::to_string(n);
        const bool used = std::any_of(p.groups.begin(), p.groups.end(), [&](const Group& g) { return g.name == name; });
        if (!used) return name;
    }
}

/// Deep copy of group `sourceId` with members mapped through `itemMap`; returns the new id.
std::string cloneGroup(Project& p, const std::string& sourceId, const std::map<std::string, std::string>& itemMap,
                       std::map<std::string, std::string>& groupMap, std::vector<Group>& created) {
    const Group source = *p.findGroup(sourceId);
    Group copy;
    copy.id = freeGroupId(p, "group");
    // Reserve the id: a placeholder makes freeGroupId skip it for the nested clones.
    Group placeholder;
    placeholder.id = copy.id;
    p.groups.push_back(std::move(placeholder));
    groupMap[sourceId] = copy.id;
    copy.name = uniqueGroupName(p, source.name);
    copy.parameters = source.parameters;
    copy.extra = source.extra;
    for (const auto& m : source.members) {
        if (p.findGroup(m) != nullptr)
            copy.members.push_back(cloneGroup(p, m, itemMap, groupMap, created));
        else
            copy.members.push_back(itemMap.at(m));
    }
    for (const auto& b : source.bindings) {
        GroupBinding nb = b;
        if (auto it = itemMap.find(b.target); it != itemMap.end()) nb.target = it->second;
        else if (auto jt = groupMap.find(b.target); jt != groupMap.end()) nb.target = jt->second;
        else continue;
        copy.bindings.push_back(std::move(nb));
    }
    *p.findGroup(copy.id) = copy;
    created.push_back(copy);
    return copy.id;
}

} // namespace

Command createGroup(std::vector<std::string> memberIds, std::string groupId, std::string name,
                    std::vector<parametric::ParameterDef> parameters) {
    Command c;
    c.label = {"Group {0}", {name}};
    c.apply = [memberIds, groupId, name, parameters](Project& p) -> core::Result<Affected> {
        if (memberIds.empty()) return invalid("A group needs at least one member.");
        if (groupId.empty()) return invalid("A new group needs a non-empty id.");
        if (p.findItem(groupId) != nullptr || p.findGroup(groupId) != nullptr)
            return core::makeError(core::ErrorCode::AlreadyExists,
                                   "The id \"" + groupId + "\" is already used by an item or a group.", groupId);
        std::set<std::string> seen;
        for (const auto& m : memberIds) {
            if (p.findItem(m) == nullptr && p.findGroup(m) == nullptr)
                return core::makeError(core::ErrorCode::NotFound,
                                       "\"" + m + "\" is neither a furniture item nor a group of the project.", m);
            if (!seen.insert(m).second) return invalid("\"" + m + "\" is listed twice for the new group.", m);
        }
        const std::string parent = parentGroupOf(p, memberIds.front());
        for (const auto& m : memberIds)
            if (parentGroupOf(p, m) != parent)
                return invalid("\"" + memberIds.front() + "\" and \"" + m +
                                   "\" belong to different groups; only items of the same group can be grouped together.",
                               m);
        auto graph = parametric::ParameterGraph::load(parameters);
        if (!graph) return invalid("The parameters of group \"" + name + "\" are invalid: " + graph.error().message);
        Group g;
        g.id = groupId;
        g.name = name;
        g.members = memberIds;
        g.parameters = std::move(graph.value());
        if (!parent.empty()) {
            Group* pg = p.findGroup(parent);
            auto& list = pg->members;
            const auto at = std::find(list.begin(), list.end(), memberIds.front()) - list.begin();
            list.insert(list.begin() + at, groupId);
            list.erase(std::remove_if(list.begin(), list.end(),
                                      [&](const std::string& id) { return id != groupId && seen.count(id) != 0; }),
                       list.end());
        }
        p.groups.push_back(std::move(g));
        return affectedOf(p, groupId);
    };
    return c;
}

Command ungroup(std::string groupId) {
    Command c;
    c.label = {"Ungroup {0}", {groupId}};
    c.apply = [groupId](Project& p) -> core::Result<Affected> {
        const Group* g = p.findGroup(groupId);
        if (g == nullptr) return noGroup(groupId);
        Affected a = affectedOf(p, groupId);
        const std::vector<std::string> members = g->members;
        const std::string parent = parentGroupOf(p, groupId);
        for (auto& other : p.groups)
            other.bindings.erase(std::remove_if(other.bindings.begin(), other.bindings.end(),
                                                [&](const GroupBinding& b) { return b.target == groupId; }),
                                 other.bindings.end());
        if (!parent.empty()) {
            auto& list = p.findGroup(parent)->members;
            const auto it = std::find(list.begin(), list.end(), groupId);
            const auto at = it - list.begin();
            list.erase(it);
            list.insert(list.begin() + at, members.begin(), members.end());
        }
        p.groups.erase(std::remove_if(p.groups.begin(), p.groups.end(), [&](const Group& x) { return x.id == groupId; }),
                       p.groups.end());
        return a;
    };
    return c;
}

Command renameGroup(std::string groupId, std::string name) {
    Command c;
    c.label = {"Rename group {0} to {1}", {groupId, name}};
    c.apply = [groupId, name](Project& p) -> core::Result<Affected> {
        Group* g = p.findGroup(groupId);
        if (g == nullptr) return noGroup(groupId);
        g->name = name;
        return Affected{};
    };
    return c;
}

Command removeGroupWithMembers(std::string groupId) {
    Command c;
    c.label = {"Delete group {0}", {groupId}};
    c.apply = [groupId](Project& p) -> core::Result<Affected> {
        if (p.findGroup(groupId) == nullptr) return noGroup(groupId);
        Affected a;
        const auto items = groupItems(p, groupId);
        // removeItem detaches each item; the emptied groups disappear with the last member.
        for (const auto& id : items) {
            auto r = removeItem(id).apply(p);
            if (!r) return r.error();
            a.items.push_back(id);
            for (const auto& d : r.value().drawings) a.drawings.push_back(d);
        }
        if (p.findGroup(groupId) != nullptr) { // a group that held only empty nested groups
            const auto nested = nestedGroups(p, groupId);
            for (const auto& id : nested) detachFromGroups(p, id);
            detachFromGroups(p, groupId);
            p.groups.erase(std::remove_if(p.groups.begin(), p.groups.end(),
                                          [&](const Group& x) {
                                              return x.id == groupId ||
                                                     std::find(nested.begin(), nested.end(), x.id) != nested.end();
                                          }),
                           p.groups.end());
        }
        std::sort(a.drawings.begin(), a.drawings.end());
        return a;
    };
    return c;
}

Command setGroupParameter(std::string groupId, parametric::ParameterDef definition) {
    Command c;
    c.label = {"Set {1} of group {0} to {2}",
               {groupId, definition.name,
                definition.isExpression() ? definition.expression : parametric::formatNumber(definition.value)}};
    c.mergeKey = "group-parameter:" + groupId + ":" + definition.name;
    c.apply = [groupId, definition](Project& p) -> core::Result<Affected> {
        if (!parametric::isValidIdentifier(definition.name))
            return invalid("\"" + definition.name +
                               "\" is not a valid parameter name (letters, digits, '_' and '.', starting with a letter).",
                           groupId);
        return editGraph(p, groupId, [&](parametric::ParameterGraph& graph) {
            parametric::Transaction t;
            t.defineOrReplace(definition);
            return graph.apply(t);
        });
    };
    return c;
}

Command setGroupParameterValue(std::string groupId, std::string name, double value) {
    Command c;
    c.label = {"Set {1} of group {0} to {2}", {groupId, name, parametric::formatNumber(value)}};
    c.mergeKey = "group-parameter:" + groupId + ":" + name;
    c.apply = [groupId, name, value](Project& p) -> core::Result<Affected> {
        return editGraph(p, groupId, [&](parametric::ParameterGraph& graph) { return graph.setValue(name, value); });
    };
    return c;
}

Command removeGroupParameter(std::string groupId, std::string name) {
    Command c;
    c.label = {"Remove parameter {1} of group {0}", {groupId, name}};
    c.apply = [groupId, name](Project& p) -> core::Result<Affected> {
        Group* g = p.findGroup(groupId);
        if (g == nullptr) return noGroup(groupId);
        std::vector<std::string> users;
        for (const auto& b : g->bindings) {
            auto parsed = parametric::parseExpression(b.expression);
            if (!parsed) continue;
            const auto refs = parametric::referencedIdentifiers(*parsed.value());
            if (std::find(refs.begin(), refs.end(), name) != refs.end()) users.push_back(b.parameter + " of " + b.target);
        }
        if (!users.empty()) {
            std::string list;
            for (const auto& u : users) list += (list.empty() ? "" : ", ") + u;
            return invalid("Parameter " + name + " of group \"" + g->name + "\" is used by the binding(s) " + list +
                               "; remove or change those bindings first.",
                           groupId);
        }
        return editGraph(p, groupId, [&](parametric::ParameterGraph& graph) { return graph.remove(name); });
    };
    return c;
}

Command setGroupBinding(std::string groupId, GroupBinding binding) {
    Command c;
    c.label = {"Bind {2} of {1} in group {0}", {groupId, binding.target, binding.parameter}};
    c.apply = [groupId, binding](Project& p) -> core::Result<Affected> {
        Group* g = p.findGroup(groupId);
        if (g == nullptr) return noGroup(groupId);
        if (binding.target == groupId || !isInsideGroup(p, groupId, binding.target))
            return invalid("\"" + binding.target + "\" is not a member of group \"" + g->name +
                               "\"; only members can be bound to its parameters.",
                           groupId);
        const auto names = bindableParameters(p, binding.target);
        if (!std::binary_search(names.begin(), names.end(), binding.parameter))
            return invalid("\"" + binding.target + "\" has no parameter " + binding.parameter + ".", groupId);
        auto parsed = parametric::parseExpression(binding.expression);
        if (!parsed)
            return invalid("The expression \"" + binding.expression + "\" for " + binding.parameter + " of \"" +
                               binding.target + "\" is invalid: " + parsed.error().message,
                           groupId);
        for (const auto& ref : parametric::referencedIdentifiers(*parsed.value()))
            if (!g->parameters.contains(ref))
                return invalid("The expression \"" + binding.expression + "\" uses \"" + ref +
                                   "\", which is not a parameter of group \"" + g->name + "\".",
                               groupId);
        auto it = std::find_if(g->bindings.begin(), g->bindings.end(), [&](const GroupBinding& b) {
            return b.target == binding.target && b.parameter == binding.parameter;
        });
        if (it != g->bindings.end()) *it = binding;
        else g->bindings.push_back(binding);
        std::vector<std::string> changed;
        if (auto r = applyGroupBindings(p, groupId, changed); !r) return r.error();
        return affectedOf(p, groupId, changed);
    };
    return c;
}

Command removeGroupBinding(std::string groupId, std::string target, std::string parameter) {
    Command c;
    c.label = {"Unbind {2} of {1} in group {0}", {groupId, target, parameter}};
    c.apply = [groupId, target, parameter](Project& p) -> core::Result<Affected> {
        Group* g = p.findGroup(groupId);
        if (g == nullptr) return noGroup(groupId);
        auto it = std::find_if(g->bindings.begin(), g->bindings.end(),
                               [&](const GroupBinding& b) { return b.target == target && b.parameter == parameter; });
        if (it == g->bindings.end())
            return core::makeError(core::ErrorCode::NotFound,
                                   "Group \"" + g->name + "\" does not bind " + parameter + " of \"" + target + "\".",
                                   groupId);
        g->bindings.erase(it);
        return Affected{};
    };
    return c;
}

Command applyGroupParameters(std::string groupId) {
    Command c;
    c.label = {"Apply parameters of group {0}", {groupId}};
    c.apply = [groupId](Project& p) -> core::Result<Affected> {
        if (p.findGroup(groupId) == nullptr) return noGroup(groupId);
        std::vector<std::string> changed;
        if (auto r = applyGroupBindings(p, groupId, changed); !r) return r.error();
        return affectedOf(p, groupId, changed);
    };
    return c;
}

Command copyGroups(std::vector<std::map<std::string, std::string>> generations) {
    Command c;
    c.label = {"Group copies", {}};
    c.apply = [generations](Project& p) -> core::Result<Affected> {
        Affected a;
        for (const auto& itemMap : generations) {
            for (const auto& [from, to] : itemMap)
                if (p.findItem(to) == nullptr)
                    return core::makeError(core::ErrorCode::NotFound, "The copy \"" + to + "\" of \"" + from +
                                                                          "\" does not exist.", to);
            const auto covered = [&](const std::string& gid) {
                const auto items = groupItems(p, gid);
                return !items.empty() && std::all_of(items.begin(), items.end(), [&](const std::string& id) {
                    return itemMap.count(id) != 0;
                });
            };
            std::vector<std::string> roots;
            const std::vector<Group> before = p.groups;
            for (const auto& g : before) {
                if (!covered(g.id)) continue;
                const std::string parent = parentGroupOf(p, g.id);
                if (!parent.empty() && covered(parent)) continue; // copied with its outermost covered ancestor
                roots.push_back(g.id);
            }
            for (const auto& root : roots) {
                std::map<std::string, std::string> groupMap;
                std::vector<Group> created;
                const std::string id = cloneGroup(p, root, itemMap, groupMap, created);
                for (const auto& item : groupItems(p, id))
                    if (std::find(a.items.begin(), a.items.end(), item) == a.items.end()) a.items.push_back(item);
            }
        }
        return a;
    };
    return c;
}

Command addGroupMembers(std::string groupId, std::vector<std::string> memberIds) {
    Command c;
    c.label = {"Add to group {0}", {groupId}};
    c.apply = [groupId, memberIds](Project& p) -> core::Result<Affected> {
        Group* g = p.findGroup(groupId);
        if (g == nullptr) return noGroup(groupId);
        if (memberIds.empty()) return invalid("Nothing to add to group \"" + g->name + "\".", groupId);
        std::set<std::string> seen;
        for (const auto& m : memberIds) {
            if (p.findItem(m) == nullptr && p.findGroup(m) == nullptr)
                return core::makeError(core::ErrorCode::NotFound,
                                       "\"" + m + "\" is neither a furniture item nor a group of the project.", m);
            if (!seen.insert(m).second) return invalid("\"" + m + "\" is listed twice.", m);
            if (const std::string parent = parentGroupOf(p, m); !parent.empty())
                return invalid("\"" + m + "\" already belongs to group \"" + parent + "\".", m);
            if (m == groupId || isInsideGroup(p, m, groupId))
                return invalid("Group \"" + g->name + "\" cannot contain \"" + m + "\", which contains it.", m);
        }
        for (const auto& m : memberIds) g->members.push_back(m);
        return affectedOf(p, groupId);
    };
    return c;
}

} // namespace fos::project::commands
