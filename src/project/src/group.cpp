// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/project/group.hpp"

#include "fos/parametric/expression.hpp"
#include "fos/project/commands.hpp"

#include <algorithm>
#include <cmath>
#include <map>

namespace fos::project {

const Group* Project::findGroup(const std::string& id) const {
    for (const auto& g : groups)
        if (g.id == id) return &g;
    return nullptr;
}

Group* Project::findGroup(const std::string& id) {
    for (auto& g : groups)
        if (g.id == id) return &g;
    return nullptr;
}

namespace {

core::Error invalid(const std::string& message, const std::string& entity = {}) {
    return core::makeError(core::ErrorCode::InvalidArgument, message, entity);
}

void collect(const Project& p, const Group& g, std::vector<std::string>* items, std::vector<std::string>* groups,
             int depth) {
    if (depth > static_cast<int>(limits::kMaxGroups)) return; // cycles are refused by checkGroups
    for (const auto& m : g.members) {
        if (const Group* child = p.findGroup(m)) {
            if (groups) groups->push_back(m);
            collect(p, *child, items, groups, depth + 1);
        } else if (items) {
            items->push_back(m);
        }
    }
}

const parametric::ParameterGraph* targetGraph(const Project& p, const std::string& target) {
    if (const Item* item = p.findItem(target)) {
        if (item->cabinet()) return &item->cabinet()->parameters;
        if (item->panel()) return &item->panel()->panel.parameters;
        return nullptr; // profile items have no parameter graph (ADR-0010)
    }
    if (const Group* g = p.findGroup(target)) return &g->parameters;
    return nullptr;
}

std::string describeBinding(const Group& g, const GroupBinding& b) {
    return "binding of " + b.parameter + " of \"" + b.target + "\" in group \"" + g.name + "\" (" + g.id + ")";
}

} // namespace

std::string parentGroupOf(const Project& project, const std::string& id) {
    for (const auto& g : project.groups)
        if (std::find(g.members.begin(), g.members.end(), id) != g.members.end()) return g.id;
    return {};
}

std::vector<std::string> groupChain(const Project& project, const std::string& groupId) {
    std::vector<std::string> chain;
    std::string current = groupId;
    while (!current.empty() && project.findGroup(current) != nullptr) {
        if (std::find(chain.begin(), chain.end(), current) != chain.end()) break; // cycle guard
        chain.push_back(current);
        current = parentGroupOf(project, current);
    }
    return chain;
}

std::string topLevelGroupOf(const Project& project, const std::string& id) {
    const std::string start = project.findGroup(id) ? id : parentGroupOf(project, id);
    const auto chain = groupChain(project, start);
    return chain.empty() ? std::string{} : chain.back();
}

std::vector<std::string> groupItems(const Project& project, const std::string& groupId) {
    std::vector<std::string> out;
    if (const Group* g = project.findGroup(groupId)) collect(project, *g, &out, nullptr, 0);
    return out;
}

std::vector<std::string> nestedGroups(const Project& project, const std::string& groupId) {
    std::vector<std::string> out;
    if (const Group* g = project.findGroup(groupId)) collect(project, *g, nullptr, &out, 0);
    return out;
}

bool isInsideGroup(const Project& project, const std::string& groupId, const std::string& id) {
    if (id == groupId) return project.findGroup(groupId) != nullptr;
    const auto chain = groupChain(project, parentGroupOf(project, id));
    return std::find(chain.begin(), chain.end(), groupId) != chain.end();
}

std::vector<std::string> topLevelGroups(const Project& project) {
    std::vector<std::string> out;
    for (const auto& g : project.groups)
        if (parentGroupOf(project, g.id).empty()) out.push_back(g.id);
    return out;
}

std::vector<std::string> bindableParameters(const Project& project, const std::string& target) {
    const auto* graph = targetGraph(project, target);
    return graph ? graph->names() : std::vector<std::string>{};
}

core::Result<void> checkGroups(const Project& project) {
    const auto& groups = project.groups;
    if (groups.size() > limits::kMaxGroups)
        return core::makeError(core::ErrorCode::ConstraintViolation,
                               "The project has " + std::to_string(groups.size()) + " groups; at most " +
                                   std::to_string(limits::kMaxGroups) + " are supported.");
    std::set<std::string> ids;
    std::map<std::string, std::string> parentOf;
    for (std::size_t i = 0; i < groups.size(); ++i) {
        const Group& g = groups[i];
        if (g.id.empty()) return invalid("The group at position " + std::to_string(i + 1) + " has an empty id.");
        if (project.findItem(g.id) != nullptr)
            return invalid("Group \"" + g.name + "\" uses the id \"" + g.id +
                               "\" of a furniture item; group and item ids must be distinct.",
                           g.id);
        if (!ids.insert(g.id).second)
            return invalid("Two groups share the id \"" + g.id + "\"; group ids must be unique.", g.id);
        if (g.members.size() > limits::kMaxGroupMembers)
            return core::makeError(core::ErrorCode::ConstraintViolation,
                                   "Group \"" + g.name + "\" has " + std::to_string(g.members.size()) +
                                       " members; at most " + std::to_string(limits::kMaxGroupMembers) +
                                       " are supported.",
                                   g.id);
        if (g.bindings.size() > limits::kMaxGroupBindings)
            return core::makeError(core::ErrorCode::ConstraintViolation,
                                   "Group \"" + g.name + "\" has " + std::to_string(g.bindings.size()) +
                                       " bindings; at most " + std::to_string(limits::kMaxGroupBindings) +
                                       " are supported.",
                                   g.id);
    }
    for (const Group& g : groups) {
        for (const auto& m : g.members) {
            if (project.findItem(m) == nullptr && project.findGroup(m) == nullptr)
                return invalid("Group \"" + g.name + "\" (" + g.id + ") lists \"" + m +
                                   "\", which is neither a furniture item nor a group of the project.",
                               g.id);
            const auto [it, inserted] = parentOf.emplace(m, g.id);
            if (!inserted)
                return invalid(it->second == g.id
                                   ? "Group \"" + g.name + "\" (" + g.id + ") lists \"" + m + "\" twice."
                                   : "\"" + m + "\" is a member of both group \"" + it->second + "\" and group \"" +
                                         g.id + "\"; an item or group belongs to at most one group.",
                               g.id);
        }
    }
    for (const Group& g : groups) { // cycles: walk up at most groups.size() steps
        std::string current = g.id;
        for (std::size_t step = 0; step <= groups.size(); ++step) {
            const auto it = parentOf.find(current);
            if (it == parentOf.end()) break;
            current = it->second;
            if (current == g.id)
                return invalid("Group \"" + g.name + "\" (" + g.id + ") contains itself through nested groups.",
                               g.id);
        }
    }
    for (const Group& g : groups) {
        std::set<std::pair<std::string, std::string>> seen;
        for (const auto& b : g.bindings) {
            if (b.target.empty() || b.parameter.empty())
                return invalid("A binding of group \"" + g.name + "\" (" + g.id + ") has an empty target or parameter.",
                               g.id);
            if (b.target == g.id || !isInsideGroup(project, g.id, b.target))
                return invalid("The " + describeBinding(g, b) + " targets \"" + b.target +
                                   "\", which is not a member of the group.",
                               g.id);
            if (!seen.emplace(b.target, b.parameter).second)
                return invalid("Group \"" + g.name + "\" (" + g.id + ") binds " + b.parameter + " of \"" + b.target +
                                   "\" twice.",
                               g.id);
            auto parsed = parametric::parseExpression(b.expression);
            if (!parsed)
                return invalid("The " + describeBinding(g, b) + " has an invalid expression \"" + b.expression +
                                   "\": " + parsed.error().message,
                               g.id);
            for (const auto& ref : parametric::referencedIdentifiers(*parsed.value()))
                if (!g.parameters.contains(ref))
                    return invalid("The " + describeBinding(g, b) + " uses \"" + ref +
                                       "\", which is not a parameter of the group.",
                                   g.id);
        }
    }
    return {};
}

core::Result<double> evaluateBinding(const Group& group, const GroupBinding& binding) {
    auto v = group.parameters.evaluate(binding.expression);
    if (!v)
        return invalid("The " + describeBinding(group, binding) + " (\"" + binding.expression +
                           "\") cannot be evaluated: " + v.error().message,
                       group.id);
    if (!std::isfinite(v.value()))
        return invalid("The " + describeBinding(group, binding) + " (\"" + binding.expression +
                           "\") does not give a finite number.",
                       group.id);
    return v.value();
}

core::Diagnostics groupDiagnostics(const Project& project) {
    core::Diagnostics out;
    for (const Group& g : project.groups)
        for (const auto& b : g.bindings) {
            const auto* graph = targetGraph(project, b.target);
            if (graph == nullptr || !graph->contains(b.parameter)) {
                out.push_back({core::Severity::Warning, "project.group.binding_target_missing",
                               "The " + describeBinding(g, b) + " has no effect: \"" + b.target + "\" has no parameter " +
                                   b.parameter + ".",
                               g.id});
                continue;
            }
            const auto want = evaluateBinding(g, b);
            const auto have = graph->value(b.parameter);
            if (want && have && std::abs(want.value() - have.value()) > 1e-9)
                out.push_back({core::Severity::Warning, "project.group.binding_stale",
                               "The " + describeBinding(g, b) + " gives " +
                                   parametric::formatNumberForMessage(want.value()) + " but the parameter is " +
                                   parametric::formatNumberForMessage(have.value()) +
                                   "; change a group parameter to re-apply the bindings.",
                               g.id});
        }
    return out;
}

core::Result<void> applyGroupBindings(Project& project, const std::string& groupId,
                                      std::vector<std::string>& changedItems) {
    if (groupChain(project, groupId).size() > limits::kMaxGroups)
        return invalid("Group \"" + groupId + "\" is nested too deeply.", groupId);
    const Group* g = project.findGroup(groupId);
    if (g == nullptr) return core::makeError(core::ErrorCode::NotFound, "The project has no group \"" + groupId + "\".", groupId);
    const std::vector<GroupBinding> bindings = g->bindings; // the vector may move while targets change
    const Group snapshot = *g;
    for (const auto& b : bindings) {
        auto value = evaluateBinding(snapshot, b);
        if (!value) return value.error();
        if (project.findItem(b.target) != nullptr) {
            const auto* graph = targetGraph(project, b.target);
            if (graph == nullptr || !graph->contains(b.parameter))
                return invalid("The " + describeBinding(snapshot, b) + " cannot be applied: \"" + b.target +
                                   "\" has no parameter " + b.parameter + ".",
                               groupId);
            auto r = commands::setParameter(b.target, b.parameter, value.value()).apply(project);
            if (!r)
                return invalid("The " + describeBinding(snapshot, b) + " cannot set the value " +
                                   parametric::formatNumberForMessage(value.value()) + ": " + r.error().message,
                               groupId);
            if (std::find(changedItems.begin(), changedItems.end(), b.target) == changedItems.end())
                changedItems.push_back(b.target);
        } else if (Group* child = project.findGroup(b.target)) {
            if (!child->parameters.contains(b.parameter))
                return invalid("The " + describeBinding(snapshot, b) + " cannot be applied: group \"" + b.target +
                                   "\" has no parameter " + b.parameter + ".",
                               groupId);
            auto r = child->parameters.setValue(b.parameter, value.value());
            if (!r)
                return invalid("The " + describeBinding(snapshot, b) + " cannot set the value " +
                                   parametric::formatNumberForMessage(value.value()) + ": " + r.error().message,
                               groupId);
            if (auto rec = applyGroupBindings(project, b.target, changedItems); !rec) return rec;
        } else {
            return invalid("The " + describeBinding(snapshot, b) + " targets \"" + b.target +
                               "\", which no longer exists.",
                           groupId);
        }
    }
    return {};
}

void detachFromGroups(Project& project, const std::string& id) {
    std::string current = id;
    while (true) {
        const std::string parent = parentGroupOf(project, current);
        for (auto& g : project.groups)
            g.bindings.erase(std::remove_if(g.bindings.begin(), g.bindings.end(),
                                            [&](const GroupBinding& b) { return b.target == current; }),
                             g.bindings.end());
        if (parent.empty()) return;
        Group* g = project.findGroup(parent);
        g->members.erase(std::remove(g->members.begin(), g->members.end(), current), g->members.end());
        if (!g->members.empty()) return;
        // An empty group disappears and is detached from its own parent in turn.
        project.groups.erase(std::remove_if(project.groups.begin(), project.groups.end(),
                                            [&](const Group& x) { return x.id == parent; }),
                             project.groups.end());
        current = parent;
    }
}

std::string freeGroupId(const Project& project, const std::string& prefix) {
    for (std::size_t n = 1;; ++n) {
        std::string id = prefix + std::to_string(n);
        if (project.findItem(id) == nullptr && project.findGroup(id) == nullptr) return id;
    }
}

} // namespace fos::project
