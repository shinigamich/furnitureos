// SPDX-License-Identifier: AGPL-3.0-only
// Codec of panel joints (payload key "joints").
#include "codec_common.hpp"
#include "codec_joints.hpp"
#include "fos/project/joints.hpp"

#include <set>

namespace fos::project::detail {
namespace {

std::string faceToken(domain::Face f) { return std::string(formats::enumToToken(f)); }

Json endJson(const JointEnd& e) {
    Json j = Json::object();
    j["item"] = e.item;
    j["part"] = e.part;
    j["face"] = faceToken(e.face);
    return j;
}

core::Result<JointEnd> endFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "a joint end");
    JointEnd e;
    r.text("item", e.item, true, true);
    r.text("part", e.part, true, true);
    r.token("face", e.face, formatsEnum<domain::Face>(), formats::allowedTokens<domain::Face>(), true);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    return e;
}

Json connectorJson(const ConnectorSettings& c) {
    Json j = Json::object();
    j["type"] = toString(c.type);
    if (!c.hardwareId.empty()) j["hardware"] = c.hardwareId;
    if (c.count != 0) j["count"] = c.count;
    if (c.edgeOffset != kDefaultEdgeOffset) j["edgeOffset"] = c.edgeOffset;
    if (!c.positions.empty()) j["positions"] = c.positions;
    if (c.glue) j["glue"] = true;
    if (c.camFace != domain::Face::B) j["camFace"] = faceToken(c.camFace);
    // Written only when set, so existing files stay byte-identical.
    if (c.maxSpacing != 0) j["maxSpacing"] = c.maxSpacing;
    if (c.addDowels) j["addDowels"] = true;
    if (c.dowelOffset != kDefaultDowelOffset) j["dowelOffset"] = c.dowelOffset;
    return j;
}

std::string typeTokens() {
    std::string out;
    for (auto t : {ConnectorType::None, ConnectorType::Confirmat, ConnectorType::Dowel, ConnectorType::CamLock,
                   ConnectorType::ShelfPin, ConnectorType::Screw})
        out += (out.empty() ? "\"" : ", \"") + std::string(toString(t)) + "\"";
    return out;
}

core::Result<ConnectorSettings> connectorFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "joint connector settings");
    ConnectorSettings c;
    r.token("type", c.type, [](std::string_view s) { return connectorTypeFromString(s); }, typeTokens(), true);
    r.text("hardware", c.hardwareId, false, true);
    r.integerInRange("count", c.count, 0, 1000);
    r.number("edgeOffset", c.edgeOffset, Num::NonNegative);
    if (const Json* p = r.find("positions"); p != nullptr) {
        if (!p->is_array() || p->size() > 1000) {
            r.failAt("positions", "expected an array of at most 1000 numbers, got " + describe(*p));
        } else {
            for (std::size_t i = 0; i < p->size() && r.ok(); ++i) {
                auto v = readNumber((*p)[i], joinPath(r.at("positions"), i), Num::NonNegative);
                if (!v) r.fail(v.error());
                else c.positions.push_back(v.value());
            }
        }
    }
    r.boolean("glue", c.glue);
    r.token("camFace", c.camFace, formatsEnum<domain::Face>(), "\"a\", \"b\"");
    r.number("maxSpacing", c.maxSpacing, Num::NonNegative);
    r.boolean("addDowels", c.addDowels);
    r.number("dowelOffset", c.dowelOffset, Num::Positive);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    return c;
}

core::Result<Joint> jointFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "a joint");
    Joint j;
    r.text("id", j.id, true, true);
    r.token("kind", j.kind, [](std::string_view s) { return contactKindFromString(s); },
            "\"EdgeToFace\", \"FaceToFace\", \"EdgeToEdge\"", true);
    r.nested("a", j.a, endFromJson, true);
    r.nested("b", j.b, endFromJson, true);
    r.nested("connector", j.connector, connectorFromJson, true);
    r.number("tolerance", j.tolerance, Num::Positive);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    if (auto v = validateJoint(j); !v) return schemaError(path, v.error().message);
    return j;
}

} // namespace

Json jointsToJson(const std::vector<Joint>& joints) {
    Json out = Json::array();
    for (const Joint& j : joints) {
        Json o = Json::object();
        o["id"] = j.id;
        o["kind"] = toString(j.kind);
        o["a"] = endJson(j.a);
        o["b"] = endJson(j.b);
        o["connector"] = connectorJson(j.connector);
        if (j.tolerance != kDefaultContactTolerance) o["tolerance"] = j.tolerance;
        out.push_back(std::move(o));
    }
    return out;
}

void readJoints(Reader& r, std::vector<Joint>& joints) {
    r.limitArray("joints", kMaxJoints, "joints");
    r.array("joints", joints, jointFromJson);
    if (!r.ok()) return;
    std::set<std::string> seen;
    for (std::size_t i = 0; i < joints.size(); ++i)
        if (!seen.insert(joints[i].id).second)
            return r.fail(schemaError(joinPath(joinPath(r.at("joints"), i), "id"),
                                      "duplicate joint id \"" + joints[i].id + "\""));
}

} // namespace fos::project::detail
