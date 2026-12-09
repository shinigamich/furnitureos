// SPDX-License-Identifier: AGPL-3.0-only
// Codec of the per-panel user data (codec_panel_ops.hpp).
#include "codec_panel_ops.hpp"

#include "fos/project/panel_ops.hpp"

#include <cmath>

namespace fos::project::detail {
namespace {

const char* axisToken(FaceAxis a) { return a == FaceAxis::U ? "u" : "v"; }
std::optional<FaceAxis> axisFromToken(std::string_view s) {
    if (s == "u") return FaceAxis::U;
    if (s == "v") return FaceAxis::V;
    return std::nullopt;
}

std::string faceToken(domain::Face f) { return std::string(formats::enumToToken(f)); }

void readFace(Reader& r, domain::Face& face) {
    r.token("face", face, formatsEnum<domain::Face>(), formats::allowedTokens<domain::Face>(), true);
}
void readAxis(Reader& r, FaceAxis& axis) { r.token("axis", axis, axisFromToken, "\"u\", \"v\"", true); }

core::Result<geometry::Vec2> pointFromJson(const Json& json, std::string_view path) {
    if (!json.is_array() || json.size() != 2 || !json[0].is_number() || !json[1].is_number())
        return schemaError(std::string(path), "expected a point [u, v] of two numbers, got " + describe(json));
    const geometry::Vec2 p{json[0].get<double>(), json[1].get<double>()};
    if (!std::isfinite(p.x) || !std::isfinite(p.y))
        return schemaError(std::string(path), "expected finite coordinates, got " + describe(json));
    return p;
}

Json operationJson(const PanelOperation& op) {
    Json j = Json::object();
    j["id"] = op.id;
    if (const auto* h = std::get_if<domain::Hole>(&op.shape)) {
        j["type"] = "hole";
        j["face"] = faceToken(h->face);
        j["u"] = h->u;
        j["v"] = h->v;
        j["diameter"] = h->diameter;
        j["depth"] = h->depth;
        j["through"] = h->through;
    } else if (const auto* r = std::get_if<HoleRow>(&op.shape)) {
        j["type"] = "hole_row";
        j["face"] = faceToken(r->face);
        j["u"] = r->u;
        j["v"] = r->v;
        j["axis"] = axisToken(r->axis);
        j["pitch"] = r->pitch;
        j["count"] = r->count;
        j["diameter"] = r->diameter;
        j["depth"] = r->depth;
        j["through"] = r->through;
    } else if (const auto* g = std::get_if<PanelGroove>(&op.shape)) {
        j["type"] = "groove";
        j["face"] = faceToken(g->face);
        j["axis"] = axisToken(g->axis);
        j["offset"] = g->offset;
        j["fromFarEdge"] = g->fromFarEdge;
        j["fullLength"] = g->fullLength;
        if (!g->fullLength) {
            j["start"] = g->start;
            j["end"] = g->end;
        }
        j["width"] = g->width;
        j["depth"] = g->depth;
    } else if (const auto* fg = std::get_if<domain::Groove>(&op.shape)) {
        j["type"] = "free_groove";
        j["face"] = faceToken(fg->face);
        j["u1"] = fg->u1;
        j["v1"] = fg->v1;
        j["u2"] = fg->u2;
        j["v2"] = fg->v2;
        j["width"] = fg->width;
        j["depth"] = fg->depth;
    } else if (const auto* fp = std::get_if<domain::Pocket>(&op.shape)) {
        j["type"] = "free_pocket";
        j["face"] = faceToken(fp->face);
        Json pts = Json::array();
        for (const auto& pt : fp->contour) pts.push_back(Json::array({pt.x, pt.y}));
        j["contour"] = std::move(pts);
        j["depth"] = fp->depth;
        j["through"] = fp->through;
        j["cornerRadius"] = fp->cornerRadius;
    } else {
        const auto& p = std::get<RectPocket>(op.shape);
        j["type"] = "pocket";
        j["face"] = faceToken(p.face);
        j["u"] = p.u;
        j["v"] = p.v;
        j["sizeU"] = p.sizeU;
        j["sizeV"] = p.sizeV;
        j["depth"] = p.depth;
        j["through"] = p.through;
        j["cornerRadius"] = p.cornerRadius;
    }
    if (!op.note.empty()) j["note"] = op.note;
    return j;
}

core::Result<PanelOperation> operationFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "a user operation");
    PanelOperation op;
    std::string type;
    r.text("id", op.id, true, true);
    r.text("type", type, true);
    r.text("note", op.note);
    if (r.ok()) {
        if (type == "hole") {
            domain::Hole h;
            readFace(r, h.face);
            r.number("u", h.u, Num::Any, true);
            r.number("v", h.v, Num::Any, true);
            r.number("diameter", h.diameter, Num::Positive, true);
            r.number("depth", h.depth, Num::NonNegative);
            r.boolean("through", h.through);
            op.shape = h;
        } else if (type == "hole_row") {
            HoleRow h;
            readFace(r, h.face);
            r.number("u", h.u, Num::Any, true);
            r.number("v", h.v, Num::Any, true);
            readAxis(r, h.axis);
            r.number("pitch", h.pitch, Num::Positive, true);
            r.integerInRange("count", h.count, 1, kMaxHoleRowCount, true);
            r.number("diameter", h.diameter, Num::Positive, true);
            r.number("depth", h.depth, Num::NonNegative);
            r.boolean("through", h.through);
            op.shape = h;
        } else if (type == "groove") {
            PanelGroove g;
            readFace(r, g.face);
            readAxis(r, g.axis);
            r.number("offset", g.offset, Num::Any, true);
            r.boolean("fromFarEdge", g.fromFarEdge);
            r.boolean("fullLength", g.fullLength);
            r.number("start", g.start, Num::Any, !g.fullLength);
            r.number("end", g.end, Num::Any, !g.fullLength);
            r.number("width", g.width, Num::Positive, true);
            r.number("depth", g.depth, Num::Positive, true);
            op.shape = g;
        } else if (type == "pocket") {
            RectPocket p;
            readFace(r, p.face);
            r.number("u", p.u, Num::Any, true);
            r.number("v", p.v, Num::Any, true);
            r.number("sizeU", p.sizeU, Num::Positive, true);
            r.number("sizeV", p.sizeV, Num::Positive, true);
            r.number("depth", p.depth, Num::NonNegative);
            r.boolean("through", p.through);
            r.number("cornerRadius", p.cornerRadius, Num::NonNegative);
            op.shape = p;
        } else if (type == "free_groove") {
            domain::Groove g;
            readFace(r, g.face);
            r.number("u1", g.u1, Num::Any, true);
            r.number("v1", g.v1, Num::Any, true);
            r.number("u2", g.u2, Num::Any, true);
            r.number("v2", g.v2, Num::Any, true);
            r.number("width", g.width, Num::Positive, true);
            r.number("depth", g.depth, Num::Positive, true);
            op.shape = g;
        } else if (type == "free_pocket") {
            domain::Pocket p;
            readFace(r, p.face);
            r.limitArray("contour", kMaxPanelOperations, "pocket contour points");
            r.array("contour", p.contour, pointFromJson);
            r.number("depth", p.depth, Num::NonNegative);
            r.boolean("through", p.through);
            r.number("cornerRadius", p.cornerRadius, Num::NonNegative);
            op.shape = p;
        } else {
            r.failAt("type", "expected one of \"hole\", \"hole_row\", \"groove\", \"pocket\", \"free_groove\", "
                             "\"free_pocket\", got " + describe(json["type"]));
        }
    }
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    return op;
}

} // namespace

void writePanelUserData(Json& object, const PanelItem& item) {
    if (item.grain) object["grain"] = std::string(formats::enumToToken(*item.grain));
    if (!item.partCustom.empty()) {
        Json custom = Json::object();
        for (const auto& [key, value] : item.partCustom) custom[key] = value;
        object["partCustom"] = std::move(custom);
    }
    if (!item.hardware.empty()) {
        Json list = Json::array();
        for (const auto& h : item.hardware) list.push_back(formats::toJson(h));
        object["hardware"] = std::move(list);
    }
    if (item.operations.empty()) return;
    Json ops = Json::array();
    for (const auto& op : item.operations) ops.push_back(operationJson(op));
    object["userOperations"] = std::move(ops);
}

void readPanelUserData(Reader& reader, PanelItem& item) {
    if (const Json* g = reader.find("grain"); g != nullptr && !g->is_null()) {
        domain::GrainDirection grain = domain::GrainDirection::None;
        reader.token("grain", grain, formatsEnum<domain::GrainDirection>(), formats::allowedTokens<domain::GrainDirection>());
        item.grain = grain;
    }
    if (const Json* c = reader.find("partCustom"); c != nullptr && !c->is_null()) {
        if (!c->is_object()) return reader.failAt("partCustom", "expected an object of texts, got " + describe(*c));
        if (c->size() > kMaxPanelOperations)
            return reader.failAt("partCustom", "expected at most " + std::to_string(kMaxPanelOperations) + " entries");
        for (auto it = c->begin(); it != c->end(); ++it) {
            if (!it.value().is_string())
                return reader.failAt("partCustom", "expected a text for \"" + it.key() + "\", got " + describe(it.value()));
            item.partCustom[it.key()] = it.value().get<std::string>();
        }
    }
    reader.limitArray("hardware", kMaxPanelOperations, "fittings");
    reader.array("hardware", item.hardware,
                 [](const Json& j, std::string_view path) { return formats::hardwareInstanceFromJson(j, path); });
    reader.limitArray("userOperations", kMaxPanelOperations, "user operations");
    reader.array("userOperations", item.operations, operationFromJson);
    if (!reader.ok() || item.operations.empty()) return;
    if (auto r = checkPanelOperations(item.operations); !r)
        reader.fail(schemaError(reader.at("userOperations"), r.error().message));
}

} // namespace fos::project::detail
