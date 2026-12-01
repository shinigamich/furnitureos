// SPDX-License-Identifier: AGPL-3.0-only
// JSON codec of groups (README 2.10 "Group"): toJson(const Group&) / groupFromJson.
#include "codec_common.hpp"
#include "fos/project/codec.hpp"
#include "fos/project/group.hpp"

namespace fos::project {

using detail::Json;
using detail::Reader;

Json toJson(const Group& group) {
    Json j = Json::object();
    j["id"] = group.id;
    j["name"] = group.name;
    Json members = Json::array();
    for (const auto& m : group.members) members.push_back(m);
    j["members"] = std::move(members);
    detail::writeGraph(j, group.parameters);
    Json bindings = Json::array();
    for (const auto& b : group.bindings)
        bindings.push_back(Json{{"target", b.target}, {"parameter", b.parameter}, {"expression", b.expression}});
    j["bindings"] = std::move(bindings);
    detail::appendExtra(j, group.extra);
    return j;
}

namespace {

core::Result<GroupBinding> bindingFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "a group binding");
    GroupBinding b;
    r.text("target", b.target, true, true);
    r.text("parameter", b.parameter, true, true);
    r.text("expression", b.expression, true, true);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    return b;
}

core::Result<std::string> memberFromJson(const Json& json, std::string_view path) {
    if (!json.is_string() || json.get<std::string>().empty())
        return detail::schemaError(path, "expected a non-empty item or group id, got " + detail::describe(json));
    return json.get<std::string>();
}

} // namespace

core::Result<Group> groupFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "a group");
    Group g;
    r.text("id", g.id, true, true);
    r.text("name", g.name, true);
    r.limitArray("members", limits::kMaxGroupMembers, "group members");
    if (r.find("members", true) != nullptr) r.array("members", g.members, memberFromJson);
    detail::readGraph(r, g.parameters);
    r.limitArray("bindings", limits::kMaxGroupBindings, "group bindings");
    r.array("bindings", g.bindings, bindingFromJson);
    if (!r.ok()) return r.error();
    g.extra = r.unknown();
    return g;
}

} // namespace fos::project
