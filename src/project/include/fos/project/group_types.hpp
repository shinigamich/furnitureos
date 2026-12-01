// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Plain data of a GROUP (custom assembly): a named set of furniture items and nested groups that
/// the maker treats as one product, with optional group PARAMETERS (a parametric graph) and
/// BINDINGS that drive member parameters from expressions over the group parameters.
/// Operations live in group.hpp / group_commands.hpp; this header only holds the value types so
/// that project.hpp can store them. Lengths are mm.
#include "fos/formats/json.hpp"
#include "fos/parametric/parameter_graph.hpp"

#include <string>
#include <vector>

namespace fos::project {

/// One member parameter driven by the group. `target` is the id of a furniture item or of a
/// nested group that belongs to the group (directly or through nested groups); `parameter` is a
/// parameter of the target's own graph (panel: length, width, x, y, z or a custom one; cabinet:
/// width, height, ...; nested group: one of its group parameters). `expression` uses the
/// parametric grammar and may reference only the OWNING group's parameters, e.g.
/// "width - 2 * thickness". Applying a binding writes the evaluated value into the target as a
/// constant (the target's parameter stays an ordinary parameter of the target).
struct GroupBinding {
    std::string target;
    std::string parameter;
    std::string expression;
    bool operator==(const GroupBinding&) const = default;
};

/// A group. Ids share one namespace with item ids (a group id is never an item id), so a group
/// id is also the assembly id of the group in assemblyModel() (assembly_model.hpp).
/// Every item or group is a member of at most one group; groups form a forest (no cycles).
struct Group {
    std::string id;                    ///< Non-empty, unique among items and groups.
    std::string name;
    std::vector<std::string> members;  ///< Item ids and nested group ids, user order, no duplicates.
    parametric::ParameterGraph parameters; ///< Group parameters (may be empty).
    std::vector<GroupBinding> bindings;    ///< At most one per (target, parameter); kept in insertion order.
    formats::Json extra = formats::Json::object(); ///< Unknown keys of the file object (preserved).
};

} // namespace fos::project
