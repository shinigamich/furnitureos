// SPDX-License-Identifier: AGPL-3.0-only
// JSON codec of the Drawing Studio document (drawings::DraftDocument).
#include "fos/app/drawing_studio.hpp"

#include <array>
#include <cstdio>
#include <stdexcept>

namespace fos::app {
namespace {

using formats::Json;
using namespace drawings;

/// Parse failure with the JSON path; caught in draftFromJson().
struct Bad : std::runtime_error {
    using std::runtime_error::runtime_error;
};

template <class E, std::size_t N>
const char* token(E value, const std::array<std::pair<E, const char*>, N>& table) {
    for (const auto& [v, t] : table)
        if (v == value) return t;
    return table.front().second;
}
template <class E, std::size_t N>
E fromToken(const std::string& s, const std::array<std::pair<E, const char*>, N>& table, const std::string& path) {
    for (const auto& [v, t] : table)
        if (s == t) return v;
    std::string allowed;
    for (const auto& [v, t] : table) allowed += (allowed.empty() ? "\"" : ", \"") + std::string(t) + "\"";
    throw Bad(path + ": expected one of " + allowed + ", got \"" + s + "\"");
}

constexpr std::array<std::pair<DraftLineType, const char*>, 3> kLineTypes{
    {{DraftLineType::Solid, "solid"}, {DraftLineType::Dashed, "dashed"}, {DraftLineType::Center, "center"}}};
constexpr std::array<std::pair<PaperFormat, const char*>, 5> kFormats{{{PaperFormat::A3, "A3"},
                                                                       {PaperFormat::A4, "A4"},
                                                                       {PaperFormat::A2, "A2"},
                                                                       {PaperFormat::A1, "A1"},
                                                                       {PaperFormat::Custom, "custom"}}};
constexpr std::array<std::pair<PaperOrientation, const char*>, 2> kOrientations{
    {{PaperOrientation::Landscape, "landscape"}, {PaperOrientation::Portrait, "portrait"}}};
constexpr std::array<std::pair<SheetViewKind, const char*>, 11> kViewKinds{{{SheetViewKind::Front, "front"},
                                                                           {SheetViewKind::Back, "back"},
                                                                           {SheetViewKind::Left, "left"},
                                                                           {SheetViewKind::Right, "right"},
                                                                           {SheetViewKind::Top, "top"},
                                                                           {SheetViewKind::Bottom, "bottom"},
                                                                           {SheetViewKind::Isometric, "isometric"},
                                                                           {SheetViewKind::Exploded, "exploded"},
                                                                           {SheetViewKind::ProjectElevation, "projectElevation"},
                                                                           {SheetViewKind::ProjectPlan, "projectPlan"},
                                                                           {SheetViewKind::Part, "part"}}};
constexpr std::array<std::pair<TitleBlockStyle, const char*>, 2> kTitleStyles{
    {{TitleBlockStyle::Simple, "simple"}, {TitleBlockStyle::Eskd, "eskd"}}};
constexpr std::array<std::pair<PartViewFace, const char*>, 2> kFaces{{{PartViewFace::A, "A"}, {PartViewFace::B, "B"}}};

/// The ESKD fields of a sheet (only non-empty ones are written), in a fixed order.
struct EskdTextField {
    const char* key;
    std::string EskdTitleData::*text;
};
constexpr std::array<EskdTextField, 5> kEskdTexts{{{"designation", &EskdTitleData::designation},
                                                   {"material", &EskdTitleData::material},
                                                   {"mass", &EskdTitleData::mass},
                                                   {"letter", &EskdTitleData::letter},
                                                   {"organisation", &EskdTitleData::organisation}}};
struct EskdPersonField {
    const char* key;
    EskdSignatory EskdTitleData::*person;
};
constexpr std::array<EskdPersonField, 5> kEskdPeople{{{"developer", &EskdTitleData::developer},
                                                      {"checker", &EskdTitleData::checker},
                                                      {"techControl", &EskdTitleData::techControl},
                                                      {"normControl", &EskdTitleData::normControl},
                                                      {"approver", &EskdTitleData::approver}}};
constexpr std::array<std::pair<IsoDirection, const char*>, 2> kDirections{
    {{IsoDirection::FrontLeft, "frontLeft"}, {IsoDirection::FrontRight, "frontRight"}}};
constexpr std::array<std::pair<HiddenLineMode, const char*>, 2> kHidden{
    {{HiddenLineMode::Dashed, "dashed"}, {HiddenLineMode::Omit, "omit"}}};
constexpr std::array<std::pair<DraftDimensionKind, const char*>, 9> kDimKinds{
    {{DraftDimensionKind::Aligned, "aligned"},
     {DraftDimensionKind::Horizontal, "horizontal"},
     {DraftDimensionKind::Vertical, "vertical"},
     {DraftDimensionKind::Radius, "radius"},
     {DraftDimensionKind::Diameter, "diameter"},
     {DraftDimensionKind::Angular, "angular"},
     {DraftDimensionKind::OrdinateX, "ordinateX"},
     {DraftDimensionKind::OrdinateY, "ordinateY"},
     {DraftDimensionKind::Level, "level"}}};
constexpr std::array<std::pair<DraftLevelUnit, const char*>, 2> kLevelUnits{
    {{DraftLevelUnit::Metres, "m"}, {DraftLevelUnit::Millimetres, "mm"}}};

// --- writing ---------------------------------------------------------------------------------
Json vec2(Vec2 v) { return Json::array({v.x, v.y}); }
Json point(const DraftPoint& p) {
    Json j = Json::object();
    j["p"] = vec2(p.paper);
    if (p.anchor)
        j["anchor"] = Json{{"view", p.anchor->viewId},
                           {"part", p.anchor->partId},
                           {"f", Json::array({p.anchor->fraction.x, p.anchor->fraction.y, p.anchor->fraction.z})}};
    return j;
}
Json points(const std::vector<DraftPoint>& ps) {
    Json a = Json::array();
    for (const DraftPoint& p : ps) a.push_back(point(p));
    return a;
}
std::string color(std::uint32_t c) {
    char buf[8];
    std::snprintf(buf, sizeof buf, "#%06x", static_cast<unsigned>(c & 0xffffffu));
    return buf;
}

Json entityJson(const DraftEntity& e) {
    Json j = Json::object();
    j["id"] = e.id;
    std::visit(
        [&](const auto& s) {
            using T = std::decay_t<decltype(s)>;
            if constexpr (std::is_same_v<T, DraftLine>) {
                j["type"] = "line";
                j["points"] = points({s.a, s.b});
            } else if constexpr (std::is_same_v<T, DraftPolyline>) {
                j["type"] = "polyline";
                j["points"] = points(s.points);
                if (s.closed) j["closed"] = true;
            } else if constexpr (std::is_same_v<T, DraftCircle>) {
                j["type"] = "circle";
                j["center"] = point(s.center);
                j["radius"] = s.radius;
            } else if constexpr (std::is_same_v<T, DraftArc>) {
                j["type"] = "arc";
                j["center"] = point(s.center);
                j["radius"] = s.radius;
                j["startDeg"] = s.startDeg;
                j["endDeg"] = s.endDeg;
            } else if constexpr (std::is_same_v<T, DraftText>) {
                j["type"] = "text";
                j["position"] = point(s.position);
                j["text"] = s.text;
                j["height"] = s.height;
                if (s.rotationDeg != 0) j["rotationDeg"] = s.rotationDeg;
            } else if constexpr (std::is_same_v<T, DraftLeader>) {
                j["type"] = "leader";
                j["points"] = points({s.target, s.textPosition});
                j["text"] = s.text;
                j["height"] = s.height;
            } else if constexpr (std::is_same_v<T, DraftHatch>) {
                j["type"] = "hatch";
                j["points"] = points(s.boundary);
                j["angleDeg"] = s.angleDeg;
                j["spacing"] = s.spacing;
            } else {
                j["type"] = "dimension";
                j["kind"] = token(s.kind, kDimKinds);
                j["points"] = points(s.points);
                j["offset"] = s.offset;
                if (!s.viewId.empty()) j["view"] = s.viewId;
                if (s.textOverride) j["textOverride"] = *s.textOverride;
                j["textHeight"] = s.textHeight;
                if (s.levelUnit != DraftLevelUnit::Metres) j["levelUnit"] = token(s.levelUnit, kLevelUnits);
            }
        },
        e.shape);
    const DraftStyle def;
    if (e.style.lineType != def.lineType) j["lineType"] = token(e.style.lineType, kLineTypes);
    j["weight"] = e.style.weight;
    if (e.style.layer != def.layer) j["layer"] = e.style.layer;
    return j;
}

Json viewJson(const SheetView& v) {
    Json j = Json::object();
    j["id"] = v.id;
    j["items"] = v.assemblyIds;
    j["kind"] = token(v.kind, kViewKinds);
    if (v.sectionPosition) j["section"] = *v.sectionPosition;
    if (v.hiddenLines != HiddenLineMode::Dashed) j["hiddenLines"] = token(v.hiddenLines, kHidden);
    if (v.autoDimensions) j["autoDimensions"] = true;
    if (isPictorial(v.kind)) {
        j["direction"] = token(v.direction, kDirections);
        if (v.kind == SheetViewKind::Exploded) j["explode"] = v.explodeFactor;
        if (v.balloons) j["balloons"] = true;
    }
    j["scale"] = Json::array({v.scale.numerator, v.scale.denominator});
    j["origin"] = vec2(v.origin);
    if (!v.label.empty()) j["label"] = v.label;
    if (v.runIndex != 0) j["run"] = v.runIndex;
    if (v.kind == SheetViewKind::Part) {
        j["part"] = v.partId;
        if (v.quantity != 1) j["quantity"] = v.quantity;
        if (v.face != PartViewFace::A) j["face"] = token(v.face, kFaces);
    }
    return j;
}

Json eskdJson(const EskdTitleData& e) {
    Json j = Json::object();
    for (const EskdTextField& f : kEskdTexts)
        if (!(e.*f.text).empty()) j[f.key] = e.*f.text;
    for (const EskdPersonField& f : kEskdPeople) {
        const EskdSignatory& who = e.*f.person;
        if (who == EskdSignatory{}) continue;
        Json p = Json::object();
        if (!who.surname.empty()) p["surname"] = who.surname;
        if (!who.date.empty()) p["date"] = who.date;
        j[f.key] = p;
    }
    return j;
}

// --- reading ---------------------------------------------------------------------------------
const Json& field(const Json& j, const char* key, const std::string& path) {
    if (!j.is_object()) throw Bad(path + ": expected an object");
    const auto it = j.find(key);
    if (it == j.end()) throw Bad(path + "." + key + ": missing");
    return *it;
}
const Json* optional(const Json& j, const char* key) {
    const auto it = j.find(key);
    return it == j.end() ? nullptr : &*it;
}
double number(const Json& j, const std::string& path) {
    if (!j.is_number()) throw Bad(path + ": expected a number");
    return j.get<double>();
}
std::string text(const Json& j, const std::string& path) {
    if (!j.is_string()) throw Bad(path + ": expected a string");
    return j.get<std::string>();
}
bool boolean(const Json& j, const std::string& path) {
    if (!j.is_boolean()) throw Bad(path + ": expected true or false");
    return j.get<bool>();
}
double numberOr(const Json& j, const char* key, double fallback, const std::string& path) {
    const Json* v = optional(j, key);
    return v ? number(*v, path + "." + key) : fallback;
}
std::string textOr(const Json& j, const char* key, const std::string& path) {
    const Json* v = optional(j, key);
    return v ? text(*v, path + "." + key) : std::string();
}
bool boolOr(const Json& j, const char* key, const std::string& path) {
    const Json* v = optional(j, key);
    return v ? boolean(*v, path + "." + key) : false;
}
Vec2 readVec2(const Json& j, const std::string& path) {
    if (!j.is_array() || j.size() != 2) throw Bad(path + ": expected [x, y]");
    return {number(j[0], path + "[0]"), number(j[1], path + "[1]")};
}
DraftPoint readPoint(const Json& j, const std::string& path) {
    DraftPoint p;
    p.paper = readVec2(field(j, "p", path), path + ".p");
    if (const Json* a = optional(j, "anchor")) {
        const std::string ap = path + ".anchor";
        DraftAnchor an;
        an.viewId = text(field(*a, "view", ap), ap + ".view");
        an.partId = text(field(*a, "part", ap), ap + ".part");
        const Json& f = field(*a, "f", ap);
        if (!f.is_array() || f.size() != 3) throw Bad(ap + ".f: expected [x, y, z]");
        an.fraction = {number(f[0], ap + ".f[0]"), number(f[1], ap + ".f[1]"), number(f[2], ap + ".f[2]")};
        p.anchor = an;
    }
    return p;
}
std::vector<DraftPoint> readPoints(const Json& j, const std::string& path) {
    if (!j.is_array()) throw Bad(path + ": expected an array of points");
    std::vector<DraftPoint> out;
    for (std::size_t i = 0; i < j.size(); ++i) out.push_back(readPoint(j[i], path + "[" + std::to_string(i) + "]"));
    return out;
}

DraftEntity readEntity(const Json& j, const std::string& path) {
    DraftEntity e;
    e.id = text(field(j, "id", path), path + ".id");
    const std::string type = text(field(j, "type", path), path + ".type");
    if (const Json* lt = optional(j, "lineType")) e.style.lineType = fromToken(text(*lt, path), kLineTypes, path + ".lineType");
    e.style.weight = numberOr(j, "weight", e.style.weight, path);
    if (const Json* l = optional(j, "layer")) e.style.layer = text(*l, path + ".layer");
    auto pts = [&] { return readPoints(field(j, "points", path), path + ".points"); };
    auto pointCount = [&](const std::vector<DraftPoint>& v, std::size_t n) {
        if (v.size() != n) throw Bad(path + ".points: expected " + std::to_string(n) + " points");
        return v;
    };
    if (type == "line") {
        const auto p = pointCount(pts(), 2);
        e.shape = DraftLine{p[0], p[1]};
    } else if (type == "polyline") {
        e.shape = DraftPolyline{pts(), boolOr(j, "closed", path)};
    } else if (type == "circle") {
        e.shape = DraftCircle{readPoint(field(j, "center", path), path + ".center"),
                              number(field(j, "radius", path), path + ".radius")};
    } else if (type == "arc") {
        e.shape = DraftArc{readPoint(field(j, "center", path), path + ".center"),
                           number(field(j, "radius", path), path + ".radius"),
                           number(field(j, "startDeg", path), path + ".startDeg"),
                           number(field(j, "endDeg", path), path + ".endDeg")};
    } else if (type == "text") {
        e.shape = DraftText{readPoint(field(j, "position", path), path + ".position"),
                            text(field(j, "text", path), path + ".text"), numberOr(j, "height", 3.5, path),
                            numberOr(j, "rotationDeg", 0, path)};
    } else if (type == "leader") {
        const auto p = pointCount(pts(), 2);
        e.shape = DraftLeader{p[0], p[1], text(field(j, "text", path), path + ".text"), numberOr(j, "height", 2.5, path)};
    } else if (type == "hatch") {
        e.shape = DraftHatch{pts(), numberOr(j, "angleDeg", 45, path), numberOr(j, "spacing", 3, path)};
    } else if (type == "dimension") {
        DraftDimension d;
        d.kind = fromToken(text(field(j, "kind", path), path + ".kind"), kDimKinds, path + ".kind");
        d.points = pts();
        d.offset = numberOr(j, "offset", d.offset, path);
        d.viewId = textOr(j, "view", path);
        if (const Json* t = optional(j, "textOverride")) d.textOverride = text(*t, path + ".textOverride");
        d.textHeight = numberOr(j, "textHeight", d.textHeight, path);
        if (const Json* u = optional(j, "levelUnit"))
            d.levelUnit = fromToken(text(*u, path + ".levelUnit"), kLevelUnits, path + ".levelUnit");
        e.shape = d;
    } else {
        throw Bad(path + ".type: unknown drawing object type \"" + type + "\"");
    }
    return e;
}

SheetView readView(const Json& j, const std::string& path) {
    SheetView v;
    v.id = text(field(j, "id", path), path + ".id");
    const Json& items = field(j, "items", path);
    if (!items.is_array()) throw Bad(path + ".items: expected an array of item ids");
    for (std::size_t i = 0; i < items.size(); ++i)
        v.assemblyIds.push_back(text(items[i], path + ".items[" + std::to_string(i) + "]"));
    v.kind = fromToken(text(field(j, "kind", path), path + ".kind"), kViewKinds, path + ".kind");
    if (const Json* s = optional(j, "section")) v.sectionPosition = number(*s, path + ".section");
    if (const Json* h = optional(j, "hiddenLines")) v.hiddenLines = fromToken(text(*h, path), kHidden, path + ".hiddenLines");
    v.autoDimensions = boolOr(j, "autoDimensions", path);
    if (const Json* d = optional(j, "direction")) v.direction = fromToken(text(*d, path), kDirections, path + ".direction");
    v.explodeFactor = numberOr(j, "explode", v.explodeFactor, path);
    v.balloons = boolOr(j, "balloons", path);
    const Vec2 sc = readVec2(field(j, "scale", path), path + ".scale");
    v.scale = {sc.x, sc.y};
    v.origin = readVec2(field(j, "origin", path), path + ".origin");
    v.label = textOr(j, "label", path);
    if (const Json* r = optional(j, "run")) {
        if (!r->is_number_integer()) throw Bad(path + ".run: expected a whole number");
        v.runIndex = r->get<int>();
    }
    v.partId = textOr(j, "part", path);
    if (const Json* q = optional(j, "quantity")) {
        if (!q->is_number_integer()) throw Bad(path + ".quantity: expected a whole number");
        v.quantity = q->get<int>();
    }
    if (const Json* f = optional(j, "face")) v.face = fromToken(text(*f, path + ".face"), kFaces, path + ".face");
    return v;
}

EskdTitleData readEskd(const Json& j, const std::string& path) {
    if (!j.is_object()) throw Bad(path + ": expected an object");
    EskdTitleData e;
    for (const EskdTextField& f : kEskdTexts) e.*f.text = textOr(j, f.key, path);
    for (const EskdPersonField& f : kEskdPeople)
        if (const Json* p = optional(j, f.key)) {
            const std::string pp = path + "." + f.key;
            if (!p->is_object()) throw Bad(pp + ": expected an object");
            (e.*f.person).surname = textOr(*p, "surname", pp);
            (e.*f.person).date = textOr(*p, "date", pp);
        }
    return e;
}

} // namespace

formats::Json draftToJson(const DraftDocument& doc) {
    Json j = Json::object();
    j["version"] = 1;
    Json layers = Json::array();
    for (const DraftLayer& l : doc.layers)
        layers.push_back(Json{{"id", l.id}, {"name", l.name}, {"visible", l.visible}, {"color", color(l.color)}});
    j["layers"] = layers;
    Json sheets = Json::array();
    for (const DraftSheet& s : doc.sheets) {
        Json js = Json::object();
        js["id"] = s.id;
        js["name"] = s.name;
        js["format"] = token(s.format, kFormats);
        js["orientation"] = token(s.orientation, kOrientations);
        if (s.format == PaperFormat::Custom) js["custom"] = Json::array({s.custom.width, s.custom.height});
        js["title"] = Json{{"project", s.title.project}, {"title", s.title.title}, {"drawnBy", s.title.drawnBy},
                           {"date", s.title.date},       {"scale", s.title.scale}, {"notes", s.title.notes}};
        if (s.titleStyle != TitleBlockStyle::Simple) js["titleBlock"] = token(s.titleStyle, kTitleStyles);
        if (!(s.eskd == EskdTitleData{})) js["eskd"] = eskdJson(s.eskd);
        Json views = Json::array();
        for (const SheetView& v : s.views) views.push_back(viewJson(v));
        js["views"] = views;
        Json entities = Json::array();
        for (const DraftEntity& e : s.entities) entities.push_back(entityJson(e));
        js["entities"] = entities;
        sheets.push_back(js);
    }
    j["sheets"] = sheets;
    return j;
}

core::Result<DraftDocument> draftFromJson(const formats::Json& j) {
    DraftDocument doc;
    try {
        const std::string root = kDraftingKey;
        if (!j.is_object()) throw Bad(root + ": expected an object");
        if (const Json* v = optional(j, "version"); v != nullptr && !(v->is_number_integer() && v->get<int>() == 1))
            throw Bad(root + ".version: this program reads version 1 of the drawing sheets");
        const Json& layers = field(j, "layers", root);
        if (!layers.is_array()) throw Bad(root + ".layers: expected an array");
        for (std::size_t i = 0; i < layers.size(); ++i) {
            const std::string p = root + ".layers[" + std::to_string(i) + "]";
            DraftLayer l;
            l.id = text(field(layers[i], "id", p), p + ".id");
            l.name = textOr(layers[i], "name", p);
            if (const Json* v = optional(layers[i], "visible")) l.visible = boolean(*v, p + ".visible");
            const std::string c = textOr(layers[i], "color", p);
            if (!c.empty()) {
                if (c.size() != 7 || c[0] != '#') throw Bad(p + ".color: expected \"#rrggbb\", got \"" + c + "\"");
                l.color = static_cast<std::uint32_t>(std::stoul(c.substr(1), nullptr, 16));
            }
            doc.layers.push_back(l);
        }
        const Json& sheets = field(j, "sheets", root);
        if (!sheets.is_array()) throw Bad(root + ".sheets: expected an array");
        for (std::size_t i = 0; i < sheets.size(); ++i) {
            const std::string p = root + ".sheets[" + std::to_string(i) + "]";
            const Json& js = sheets[i];
            DraftSheet s;
            s.id = text(field(js, "id", p), p + ".id");
            s.name = textOr(js, "name", p);
            s.format = fromToken(text(field(js, "format", p), p + ".format"), kFormats, p + ".format");
            s.orientation =
                fromToken(text(field(js, "orientation", p), p + ".orientation"), kOrientations, p + ".orientation");
            if (const Json* c = optional(js, "custom")) {
                const Vec2 v = readVec2(*c, p + ".custom");
                s.custom = {v.x, v.y};
            }
            if (const Json* t = optional(js, "title")) {
                const std::string tp = p + ".title";
                s.title = {textOr(*t, "project", tp), textOr(*t, "title", tp), textOr(*t, "drawnBy", tp),
                           textOr(*t, "date", tp),    textOr(*t, "scale", tp), textOr(*t, "notes", tp)};
            }
            if (const Json* tb = optional(js, "titleBlock"))
                s.titleStyle = fromToken(text(*tb, p + ".titleBlock"), kTitleStyles, p + ".titleBlock");
            if (const Json* e = optional(js, "eskd")) s.eskd = readEskd(*e, p + ".eskd");
            const Json& views = field(js, "views", p);
            if (!views.is_array()) throw Bad(p + ".views: expected an array");
            for (std::size_t k = 0; k < views.size(); ++k)
                s.views.push_back(readView(views[k], p + ".views[" + std::to_string(k) + "]"));
            const Json& entities = field(js, "entities", p);
            if (!entities.is_array()) throw Bad(p + ".entities: expected an array");
            for (std::size_t k = 0; k < entities.size(); ++k)
                s.entities.push_back(readEntity(entities[k], p + ".entities[" + std::to_string(k) + "]"));
            doc.sheets.push_back(std::move(s));
        }
    } catch (const Bad& e) {
        return core::makeError(core::ErrorCode::CorruptData, std::string("Drawing sheets: ") + e.what() + ".");
    } catch (const std::exception& e) {
        return core::makeError(core::ErrorCode::CorruptData, std::string("Drawing sheets: ") + e.what());
    }
    if (auto r = checkDocument(doc); !r) return r.error();
    return doc;
}

} // namespace fos::app
