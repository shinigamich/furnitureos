// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/group_actions.hpp"

#include "fos/app/component_browser.hpp"
#include "fos/app/edit_tools.hpp"
#include "fos/project/group_commands.hpp"
#include "fos/core/units.hpp"
#include "fos/project/assembly_model.hpp"

#include <QCoreApplication>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <set>

namespace fos::app {
namespace {

QString translated(const char* text) { return QCoreApplication::translate("fos::app::GroupActions", text); }

// Label keys of project/src/group_commands.cpp and assembly_component.cpp, listed so that
// lupdate extracts them (context "fos::app::CommandText", see command_text.cpp).
[[maybe_unused]] const char* const kGroupCommandKeys[] = {
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Group {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Ungroup {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Rename group {0} to {1}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Delete group {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Set {1} of group {0} to {2}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Remove parameter {1} of group {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Bind {2} of {1} in group {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Unbind {2} of {1} in group {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Apply parameters of group {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Group copies"),
};

core::Error invalid(const std::string& message) { return core::makeError(core::ErrorCode::InvalidArgument, message); }

std::set<std::string> asSet(const std::vector<std::string>& v) { return {v.begin(), v.end()}; }

} // namespace

std::vector<std::string> groupingMembers(const project::Project& project, const std::vector<std::string>& itemIds) {
    const auto selected = asSet(itemIds);
    std::vector<std::string> out;
    for (const auto& id : itemIds) {
        std::string member = id;
        for (std::string parent = project::parentGroupOf(project, member); !parent.empty();
             parent = project::parentGroupOf(project, member)) {
            const auto items = project::groupItems(project, parent);
            const bool all = std::all_of(items.begin(), items.end(), [&](const std::string& i) { return selected.count(i) != 0; });
            if (!all) break;
            member = parent;
        }
        if (std::find(out.begin(), out.end(), member) == out.end()) out.push_back(member);
    }
    return out;
}

std::string selectedGroup(const project::Project& project, const std::vector<std::string>& itemIds) {
    if (itemIds.empty()) return {};
    const auto wanted = asSet(itemIds);
    // Innermost first: walk up from the first item and take the first exact match.
    for (const auto& g : project::groupChain(project, project::parentGroupOf(project, itemIds.front())))
        if (asSet(project::groupItems(project, g)) == wanted) return g;
    return {};
}

std::string contextGroup(const project::Project& project, const std::vector<std::string>& itemIds) {
    if (itemIds.empty()) return {};
    if (auto g = selectedGroup(project, itemIds); !g.empty()) return g;
    for (const auto& g : project::groupChain(project, project::parentGroupOf(project, itemIds.front()))) {
        const auto items = asSet(project::groupItems(project, g));
        if (std::all_of(itemIds.begin(), itemIds.end(), [&](const std::string& i) { return items.count(i) != 0; }))
            return g;
    }
    return {};
}

std::vector<parametric::ParameterDef> defaultGroupParameters(const project::Resolved* resolved,
                                                             const std::vector<std::string>& itemIds) {
    if (resolved == nullptr) return {};
    auto box = itemsBounds(*resolved, itemIds);
    if (!box) return {};
    const auto size = box.value().size();
    using parametric::ParameterDef;
    using parametric::ParameterKind;
    return {ParameterDef::constant("width", size.x, ParameterKind::Length),
            ParameterDef::constant("height", size.z, ParameterKind::Length),
            ParameterDef::constant("depth", size.y, ParameterKind::Length)};
}

namespace {

/// "width - 36", "width + 12.5", "width" (6 significant digits, locale-independent).
std::string offsetExpression(const std::string& parameter, double offset) {
    if (std::abs(offset) < 1e-9) return parameter;
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, "%s %c %.6g", parameter.c_str(), offset > 0 ? '+' : '-', std::abs(offset));
    return buffer;
}

double axisOf(geometry::Vec3 v, int a) { return a == 0 ? v.x : a == 1 ? v.y : v.z; }

} // namespace

std::vector<project::GroupBinding> stretchBindings(const project::Project& project, const project::Resolved& resolved,
                                                   const std::vector<std::string>& itemIds) {
    std::vector<project::GroupBinding> out;
    const auto all = itemsBounds(resolved, itemIds);
    if (!all) return out;
    const geometry::Aabb g = all.value();
    static const char* const kGroupParameter[3] = {"width", "depth", "height"};
    static const char* const kPosition[3] = {"x", "y", "z"};
    for (const auto& id : itemIds) {
        const project::Item* item = project.findItem(id);
        const auto box = itemBounds(resolved, id);
        if (item == nullptr || item->panel() == nullptr || !box) continue;
        const geometry::Transform& t = item->placement();
        const bool translationOnly = geometry::length(t.xAxis - geometry::Vec3{1, 0, 0}) < 1e-9 &&
                                     geometry::length(t.yAxis - geometry::Vec3{0, 1, 0}) < 1e-9;
        if (!translationOnly) continue;
        const furniture::PanelDefinition& panel = item->panel()->panel;
        // Size parameter along X / Y / Z by orientation (furniture/panel.hpp); "" = thickness.
        std::array<const char*, 3> size{"", "", ""};
        switch (panel.orientation) {
        case furniture::PanelOrientation::Horizontal: size = {"length", "width", ""}; break;
        case furniture::PanelOrientation::VerticalSide: size = {"", "width", "length"}; break;
        case furniture::PanelOrientation::VerticalFront: size = {"length", "", "width"}; break;
        }
        for (int a = 0; a < 3; ++a) {
            const double g0 = axisOf(g.min, a), G = axisOf(g.max, a) - g0, c = g0 + G / 2;
            const double m0 = axisOf(box->min, a), m1 = axisOf(box->max, a);
            std::string parameter;
            if (*size[static_cast<std::size_t>(a)] != '\0' && m0 < c - 1e-9 && m1 > c + 1e-9)
                parameter = size[static_cast<std::size_t>(a)];
            else if ((m0 + m1) / 2 > c + 1e-9)
                parameter = kPosition[a];
            if (parameter.empty()) continue;
            const parametric::ParameterDef* def = panel.parameters.find(parameter);
            const auto value = panel.parameters.value(parameter);
            if (def == nullptr || def->isExpression() || !value) continue;
            out.push_back({id, parameter, offsetExpression(kGroupParameter[a], value.value() - G)});
        }
    }
    return out;
}

core::Result<std::string> groupSelection(Session& session, const std::string& name) {
    const auto items = session.selection().allItems();
    if (items.empty()) return invalid("Select the items to group first.");
    const auto& project = session.project();
    const auto members = groupingMembers(project, items);
    if (members.size() == 1 && project.findGroup(members.front()) != nullptr && name.empty())
        return invalid("The selection is already exactly one group.");
    const std::string id = project::freeGroupId(project);
    std::string label = name;
    if (label.empty()) label = translated(QT_TRANSLATE_NOOP("fos::app::GroupActions", "Group %1")).arg(project.groups.size() + 1).toStdString();
    std::vector<project::Command> commands{
        project::commands::createGroup(members, id, label, defaultGroupParameters(session.resolved(), items))};
    // Stretch bindings for the items that become direct members (items inside a nested group
    // keep that group's bindings); the box is the one of the whole selection.
    if (session.resolved() != nullptr)
        for (auto& binding : stretchBindings(project, *session.resolved(), items))
            if (std::find(members.begin(), members.end(), binding.target) != members.end())
                commands.push_back(project::commands::setGroupBinding(id, std::move(binding)));
    project::CommandLabel commandLabel = commands.front().label;
    project::Command command =
        commands.size() == 1 ? commands.front() : groupCommands(std::move(commandLabel), std::move(commands));
    if (auto r = session.execute(command); !r) return r.error();
    session.selectItems(items);
    return id;
}

core::Result<void> ungroupSelection(Session& session) {
    const auto items = session.selection().allItems();
    const auto& project = session.project();
    std::string group = selectedGroup(project, items);
    if (group.empty() && items.size() == 1) group = project::parentGroupOf(project, items.front());
    if (group.empty()) return invalid("The selection is not a group.");
    auto r = session.execute(project::commands::ungroup(group));
    if (r) session.selectItems(items);
    return r;
}

core::Result<void> selectGroup(Session& session, const std::string& groupId) {
    if (session.project().findGroup(groupId) == nullptr)
        return core::makeError(core::ErrorCode::NotFound, "The project has no group \"" + groupId + "\".", groupId);
    session.selectItems(project::groupItems(session.project(), groupId));
    return {};
}

CopyPlan withGroupCopies(const project::Project& project, const std::vector<std::string>& sourceIds, CopyPlan plan) {
    if (sourceIds.empty() || plan.newIds.empty() || plan.newIds.size() % sourceIds.size() != 0) return plan;
    const bool anyGrouped = std::any_of(sourceIds.begin(), sourceIds.end(), [&](const std::string& id) {
        return !project::parentGroupOf(project, id).empty();
    });
    if (!anyGrouped) return plan;
    const std::size_t perSource = plan.newIds.size() / sourceIds.size();
    std::vector<std::map<std::string, std::string>> generations(perSource);
    for (std::size_t i = 0; i < sourceIds.size(); ++i)
        for (std::size_t k = 0; k < perSource; ++k) generations[k][sourceIds[i]] = plan.newIds[i * perSource + k];
    std::vector<std::pair<std::string, std::string>> pairs; // (source, copy)
    for (std::size_t i = 0; i < sourceIds.size(); ++i)
        for (std::size_t k = 0; k < perSource; ++k) pairs.emplace_back(sourceIds[i], plan.newIds[i * perSource + k]);
    std::vector<project::Command> list;
    list.push_back(plan.command);
    list.push_back(project::commands::copyGroups(std::move(generations)));
    // Copies of single members (e.g. one panel of a converted cabinet) join their source's group,
    // so copying a part never takes it out of its assembly.
    project::Command join;
    join.label = plan.command.label;
    join.apply = [pairs](project::Project& p) -> core::Result<project::Affected> {
        project::Affected a;
        for (const auto& [source, copy] : pairs) {
            if (!project::parentGroupOf(p, copy).empty() || p.findItem(copy) == nullptr) continue;
            const std::string parent = project::parentGroupOf(p, source);
            if (parent.empty()) continue;
            p.findGroup(parent)->members.push_back(copy);
            a.items.push_back(copy);
        }
        return a;
    };
    list.push_back(std::move(join));
    const project::CommandLabel label = plan.command.label;
    plan.command = groupCommands(label, std::move(list));
    return plan;
}

core::Result<std::filesystem::path> saveGroupAsComponent(const project::Project& project, const std::string& groupId,
                                                         formats::ComponentMeta meta,
                                                         const std::filesystem::path& folder, bool overwrite) {
    if (folder.empty()) return invalid("No component library folder was chosen.");
    auto component = project::makeGroupComponent(project, groupId, std::move(meta));
    if (!component) return component.error();
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    if (ec)
        return core::makeError(core::ErrorCode::IoError, "Cannot create the component folder '" +
                                                              folder.generic_string() + "': " + ec.message() + ".");
    const auto path = folder / componentFileName(component.value().meta.id);
    if (!overwrite && std::filesystem::exists(path, ec))
        return core::makeError(core::ErrorCode::AlreadyExists,
                               "The component file '" + path.generic_string() + "' already exists.");
    if (auto r = project::saveComponents(path, {component.value()}); !r) return r.error();
    return path;
}

core::Result<std::string> insertGroupComponentIntoSession(Session& session, const project::Component& component,
                                                          formats::ConflictPolicy policy) {
    const std::string id = project::freeGroupId(session.project());
    const auto placement = geometry::Transform::translation({session.rightEdge(), 0, 0});
    if (auto r = session.execute(project::insertGroupComponent(component, id, placement, policy)); !r) return r.error();
    session.selectItems(project::groupItems(session.project(), id));
    return id;
}

core::Result<QString> groupProductionText(const project::Project& project, const project::Resolved& resolved,
                                          const std::string& groupId) {
    auto reports = project::groupProductionReports(project, resolved, groupId, project::productionOptions(project));
    if (!reports) return reports.error();
    const project::Group* g = project.findGroup(groupId);
    QString out = translated(QT_TRANSLATE_NOOP("fos::app::GroupActions", "Production of group %1: %2 parts"))
                      .arg(QString::fromStdString(g->name))
                      .arg(reports.value().parts.rows.size()) +
                  QStringLiteral("\n");
    out += translated(QT_TRANSLATE_NOOP("fos::app::GroupActions", "No.\tPart\tMaterial\tL × W × T (mm)\tCut L × W (mm)")) + QStringLiteral("\n");
    auto mm = [](double v) { return QString::fromStdString(core::formatLength(v)); };
    for (const auto& row : reports.value().parts.rows)
        out += QStringLiteral("%1\t%2\t%3\t%4 × %5 × %6\t%7 × %8\n")
                   .arg(row.number)
                   .arg(QString::fromStdString(row.name), QString::fromStdString(row.materialName),
                        mm(row.length), mm(row.width), mm(row.thickness), mm(row.cutLength), mm(row.cutWidth));
    return out;
}

} // namespace fos::app
