// SPDX-License-Identifier: AGPL-3.0-only
// Codecs of items, cutting settings, project settings, metadata and the whole payload.
#include "codec_common.hpp"
#include "codec_joints.hpp"
#include "codec_panel_ops.hpp"
#include "codec_quote.hpp"
#include "fos/project/codec.hpp"
#include "fos/project/group.hpp"
#include "fos/project/limits.hpp"
#include "fos/project/resolve.hpp"

#include <cmath>
#include <set>

namespace fos::project {
using namespace detail;
using formats::Json;

namespace {

// Stable file tokens of the cutting enumerations (independent of cutting::toString).
constexpr std::pair<cutting::FirstCut, const char*> kFirstCut[] = {
    {cutting::FirstCut::Free, "free"}, {cutting::FirstCut::Lengthwise, "lengthwise"}, {cutting::FirstCut::Crosswise, "crosswise"}};
constexpr std::pair<cutting::Objective, const char*> kObjective[] = {
    {cutting::Objective::MinimizeSheets, "minimize_sheets"},
    {cutting::Objective::MinimizeWaste, "minimize_waste"},
    {cutting::Objective::PreferRemnants, "prefer_remnants"},
    {cutting::Objective::MinimizeCuts, "minimize_cuts"}};

template <class E, std::size_t N> const char* tokenOf(const std::pair<E, const char*> (&table)[N], E e) {
    for (const auto& [v, t] : table)
        if (v == e) return t;
    return "";
}
template <class E, std::size_t N> auto parserOf(const std::pair<E, const char*> (&table)[N]) {
    return [&table](std::string_view s) -> std::optional<E> {
        for (const auto& [v, t] : table)
            if (s == t) return v;
        return std::nullopt;
    };
}
template <class E, std::size_t N> std::string tokensOf(const std::pair<E, const char*> (&table)[N]) {
    std::string out;
    for (const auto& [v, t] : table) out += (out.empty() ? "\"" : ", \"") + std::string(t) + "\"";
    return out;
}

template <class T> std::optional<core::Error> duplicateId(const std::vector<T>& list, const std::string& base) {
    std::map<std::string, std::size_t> seen;
    for (std::size_t i = 0; i < list.size(); ++i) {
        const auto [it, inserted] = seen.emplace(list[i].id.str(), i);
        if (!inserted)
            return schemaError(joinPath(joinPath(base, i), "id"), "duplicate id \"" + list[i].id.str() +
                                                                      "\" (already used by " + joinPath(base, it->second) + ")");
    }
    return std::nullopt;
}

core::Result<Remnant> remnantFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "a remnant");
    Remnant m;
    r.text("id", m.id, true, true);
    r.text("label", m.label);
    r.number("length", m.length, Num::Positive, true);
    r.number("width", m.width, Num::Positive, true);
    r.integer("quantity", m.quantity, 1);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    return m;
}

core::Result<cutting::Trim> trimFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "an edge trim");
    cutting::Trim t;
    r.number("left", t.left, Num::NonNegative, true);
    r.number("right", t.right, Num::NonNegative, true);
    r.number("top", t.top, Num::NonNegative, true);
    r.number("bottom", t.bottom, Num::NonNegative, true);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    return t;
}

Json panelJson(const PanelItem& p) {
    Json j = Json::object();
    j["id"] = p.id.str();
    j["name"] = p.panel.name;
    j["placement"] = formats::toJson(p.placement);
    j["partId"] = p.panel.id.str();
    j["role"] = std::string(formats::enumToToken(p.panel.role));
    j["orientation"] = furniture::toString(p.panel.orientation);
    j["material"] = p.panel.material.str();
    j["edges"] = writeEdges(p.panel.edges);
    writeGraph(j, p.panel.parameters);
    if (p.panel.contour) j["contour"] = writeContour(*p.panel.contour); // absent key = rectangle
    if (p.panel.bend) j["bend"] = formats::toJson(*p.panel.bend);        // ADR-0009: absent key = flat
    writePanelUserData(j, p); // "grain" / "userOperations" only when set
    return j;
}

void readPanelFields(Reader& r, PanelItem& p) {
    using furniture::PanelOrientation;
    std::string id, partId, material;
    r.text("id", id, true, true);
    p.id = domain::AssemblyId(id);
    r.text("name", p.panel.name, true);
    r.nested("placement", p.placement, formats::transformFromJson);
    r.text("partId", partId, true, true);
    p.panel.id = domain::PartId(partId);
    r.token("role", p.panel.role, formatsEnum<domain::PartRole>(), formats::allowedTokens<domain::PartRole>());
    r.token("orientation", p.panel.orientation, furnitureEnum<PanelOrientation>(),
            furnitureTokens({PanelOrientation::Horizontal, PanelOrientation::VerticalSide, PanelOrientation::VerticalFront}));
    r.text("material", material, true);
    p.panel.material = domain::MaterialId(material);
    r.nested("edges", p.panel.edges, readEdges);
    readGraph(r, p.panel.parameters);
    if (const Json* c = r.find("contour"); c != nullptr && !c->is_null()) r.nested("contour", p.panel.contour, readContour);
    if (const Json* b = r.find("bend"); b != nullptr && !b->is_null())
        r.nested("bend", p.panel.bend, [](const Json& value, std::string_view at) -> core::Result<std::optional<domain::PartBend>> {
            auto bend = formats::bendFromJson(value, at);
            if (!bend) return bend.error();
            return std::optional<domain::PartBend>(bend.value());
        });
    readPanelUserData(r, p);
}

// Profile item (ADR-0010): {"type":"profile","id","name","placement","partId","section","length"
// [,"startCut"][,"endCut"]}; square end cuts are not written.
Json profileItemJson(const ProfileItem& p) {
    Json j = Json::object();
    j["id"] = p.id.str();
    j["name"] = p.name;
    j["placement"] = formats::toJson(p.placement);
    j["partId"] = p.partId.str();
    j["section"] = p.section.str();
    j["length"] = p.length;
    if (!p.startCut.isSquare()) j["startCut"] = formats::toJson(p.startCut);
    if (!p.endCut.isSquare()) j["endCut"] = formats::toJson(p.endCut);
    return j;
}

void readProfileFields(Reader& r, ProfileItem& p) {
    std::string id, partId, section;
    r.text("id", id, true, true);
    p.id = domain::AssemblyId(id);
    r.text("name", p.name, true);
    r.nested("placement", p.placement, formats::transformFromJson);
    r.text("partId", partId, true, true);
    p.partId = domain::PartId(partId);
    r.text("section", section, true, true);
    p.section = domain::ProfileSectionId(section);
    r.number("length", p.length, Num::Positive, true);
    auto cut = [](const Json& value, std::string_view at) -> core::Result<domain::ProfileEndCut> {
        auto c = formats::profileEndCutFromJson(value, at);
        if (!c) return c.error();
        if (!std::isfinite(c.value().angle) || std::abs(c.value().angle) > domain::kMaxMitreAngle)
            return schemaError(joinPath(at, "angle"), "expected an angle from -80 to 80 degrees, got " +
                                                          describe(value["angle"]));
        return c.value();
    };
    r.nested("startCut", p.startCut, cut);
    r.nested("endCut", p.endCut, cut);
}

} // namespace

// ------------------------------------------------------------------ items

Json toJson(const Item& item) {
    Json j = Json::object();
    if (const auto* c = item.cabinet()) {
        j["type"] = "cabinet";
        const Json body = toJson(*c);
        for (auto it = body.begin(); it != body.end(); ++it) j[it.key()] = it.value();
    } else if (const auto* prof = item.profile()) {
        j["type"] = "profile";
        const Json body = profileItemJson(*prof);
        for (auto it = body.begin(); it != body.end(); ++it) j[it.key()] = it.value();
    } else {
        j["type"] = "panel";
        const Json body = panelJson(*item.panel());
        for (auto it = body.begin(); it != body.end(); ++it) j[it.key()] = it.value();
    }
    appendExtra(j, item.extra);
    return j;
}

core::Result<Item> itemFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "a furniture item");
    std::string type;
    r.text("type", type, true);
    Item item;
    if (r.ok()) {
        if (type == "cabinet") {
            furniture::CabinetDefinition c;
            readCabinetFields(r, c);
            item.definition = std::move(c);
        } else if (type == "panel") {
            PanelItem p;
            readPanelFields(r, p);
            item.definition = std::move(p);
        } else if (type == "profile") {
            ProfileItem p;
            readProfileFields(r, p);
            item.definition = std::move(p);
        } else {
            r.failAt("type", "expected one of \"cabinet\", \"panel\", \"profile\", got " + describe(json["type"]));
        }
    }
    if (!r.ok()) return r.error();
    item.extra = r.unknown();
    return item;
}

// ------------------------------------------------------------------ cutting

Json toJson(const CuttingSettings& s) {
    Json j = Json::object();
    j["kerf"] = s.kerf;
    j["trim"] = {{"left", s.trim.left}, {"right", s.trim.right}, {"top", s.trim.top}, {"bottom", s.trim.bottom}};
    j["minRemnantLength"] = s.minRemnantLength;
    j["minRemnantWidth"] = s.minRemnantWidth;
    j["maxStages"] = s.maxStages;
    j["firstCut"] = tokenOf(kFirstCut, s.firstCut);
    j["objective"] = tokenOf(kObjective, s.objective);
    Json remnants = Json::array();
    for (const auto& m : s.remnants)
        remnants.push_back({{"id", m.id}, {"label", m.label}, {"length", m.length}, {"width", m.width},
                            {"quantity", m.quantity}});
    j["remnants"] = std::move(remnants);
    return j;
}

core::Result<CuttingSettings> cuttingSettingsFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "cutting settings");
    CuttingSettings s;
    r.number("kerf", s.kerf, Num::NonNegative);
    r.nested("trim", s.trim, trimFromJson);
    r.number("minRemnantLength", s.minRemnantLength, Num::NonNegative);
    r.number("minRemnantWidth", s.minRemnantWidth, Num::NonNegative);
    r.integer("maxStages", s.maxStages, 0);
    if (r.ok() && s.maxStages == 1) r.failAt("maxStages", "expected 0 (unlimited) or at least 2, got 1");
    r.token("firstCut", s.firstCut, parserOf(kFirstCut), tokensOf(kFirstCut));
    r.token("objective", s.objective, parserOf(kObjective), tokensOf(kObjective));
    r.array("remnants", s.remnants, remnantFromJson);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    std::set<std::string> seen;
    for (std::size_t i = 0; i < s.remnants.size(); ++i)
        if (!seen.insert(s.remnants[i].id).second)
            return schemaError(joinPath(joinPath(joinPath(path, "remnants"), i), "id"),
                               "duplicate remnant id \"" + s.remnants[i].id + "\"");
    return s;
}

Json toJson(const NestingSettings& s) {
    Json j = Json::object();
    j["toolDiameter"] = s.toolDiameter;
    j["clearance"] = s.clearance;
    j["chordTolerance"] = s.chordTolerance;
    j["margins"] = {{"left", s.margins.left}, {"right", s.margins.right}, {"bottom", s.margins.bottom},
                    {"top", s.margins.top}};
    j["minRemnantLength"] = s.minRemnantLength;
    j["iterations"] = s.iterations;
    j["seed"] = s.seed;
    return j;
}

// ------------------------------------------------------------------ payload

namespace {

Json metadataJson(const Metadata& m) {
    Json j = Json::object();
    j["id"] = m.id;
    j["name"] = m.name;
    j["description"] = m.description;
    j["author"] = m.author;
    j["currency"] = m.currency;
    j["units"] = "mm";
    j["createdAt"] = m.createdAt;
    j["modifiedAt"] = m.modifiedAt;
    appendExtra(j, m.extra);
    return j;
}

core::Result<Metadata> metadataFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "project metadata");
    Metadata m;
    std::string units;
    r.text("id", m.id, true, true);
    r.text("name", m.name, true);
    r.text("description", m.description);
    r.text("author", m.author);
    r.text("currency", m.currency);
    r.text("units", units, true);
    if (r.ok() && units != "mm") r.failAt("units", "expected \"mm\" (the only unit of FurnitureOS files), got \"" + units + "\"");
    r.text("createdAt", m.createdAt);
    r.text("modifiedAt", m.modifiedAt);
    if (!r.ok()) return r.error();
    m.extra = r.unknown();
    return m;
}

Json pricingJson(const production::PricingSettings& p) {
    Json j = Json::object();
    j["wastePercent"] = p.wastePercent;
    j["markupPercent"] = p.markupPercent;
    j["taxPercent"] = p.taxPercent;
    Json labour = Json::object();
    if (p.labour.perCutMetre) labour["perCutMetre"] = *p.labour.perCutMetre;
    if (p.labour.perEdgeMetre) labour["perEdgeMetre"] = *p.labour.perEdgeMetre;
    if (p.labour.perHole) labour["perHole"] = *p.labour.perHole;
    if (p.labour.perPart) labour["perPart"] = *p.labour.perPart;
    j["labour"] = std::move(labour);
    return j;
}

core::Result<production::LabourRates> labourFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "labour rates");
    production::LabourRates l;
    r.optionalNumber("perCutMetre", l.perCutMetre, Num::NonNegative);
    r.optionalNumber("perEdgeMetre", l.perEdgeMetre, Num::NonNegative);
    r.optionalNumber("perHole", l.perHole, Num::NonNegative);
    r.optionalNumber("perPart", l.perPart, Num::NonNegative);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    return l;
}

core::Result<production::PricingSettings> pricingFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "pricing settings");
    production::PricingSettings p;
    r.number("wastePercent", p.wastePercent, Num::NonNegative);
    r.number("markupPercent", p.markupPercent, Num::NonNegative);
    r.number("taxPercent", p.taxPercent, Num::NonNegative);
    r.nested("labour", p.labour, labourFromJson);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    if (auto c = production::checkPricingSettings(p); !c) return schemaError(std::string(path), c.error().message);
    return p;
}

Json materialJson(const domain::Material& m) { return formats::toJson(m); }

core::Result<domain::Material> materialFromJson(const Json& json, std::string_view path) {
    return formats::materialFromJson(json, path);
}

Json settingsJson(const ProjectSettings& s) {
    Json j = Json::object();
    j["backupCount"] = s.backupCount;
    j["edgeBanding"] = {{"overhangPerEnd", s.edgeBanding.overhangPerEnd}, {"wastePercent", s.edgeBanding.wastePercent}};
    j["cutListGroupAcrossAssemblies"] = s.cutListGroupAcrossAssemblies;
    if (s.pricing) j["pricing"] = pricingJson(*s.pricing);
    if (s.quote != production::QuoteTerms{}) j["quote"] = quoteTermsToJson(s.quote);
    if (s.room) j["room"] = roomToJson(*s.room);
    appendExtra(j, s.extra);
    return j;
}

core::Result<production::EdgeBandingOptions> edgeBandingFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "edge banding options");
    production::EdgeBandingOptions o;
    r.number("overhangPerEnd", o.overhangPerEnd, Num::NonNegative);
    r.number("wastePercent", o.wastePercent, Num::NonNegative);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    return o;
}

core::Result<ProjectSettings> settingsFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "project settings");
    ProjectSettings s;
    r.integerInRange("backupCount", s.backupCount, 0, limits::kMaxBackupCount);
    r.nested("edgeBanding", s.edgeBanding, edgeBandingFromJson);
    r.boolean("cutListGroupAcrossAssemblies", s.cutListGroupAcrossAssemblies);
    if (r.find("pricing") != nullptr) {
        production::PricingSettings pricing;
        r.nested("pricing", pricing, pricingFromJson);
        if (r.ok()) s.pricing = pricing;
    }
    r.nested("quote", s.quote, quoteTermsFromJson);
    if (r.find("room") != nullptr) {
        RoomSettings room;
        r.nested("room", room, roomFromJson);
        if (r.ok()) s.room = room;
    }
    if (!r.ok()) return r.error();
    s.extra = r.unknown();
    return s;
}

core::Result<furniture::Libraries> librariesFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "the libraries");
    furniture::Libraries l;
    r.array("materials", l.materials, materialFromJson);
    r.array("edgeBands", l.edgeBands, formats::edgeBandFromJson);
    r.array("hardware", l.hardware, formats::hardwareDefinitionFromJson);
    r.array("profileSections", l.profileSections, formats::profileSectionFromJson); // ADR-0010, optional key
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    if (auto e = duplicateId(l.materials, joinPath(path, "materials"))) return *e;
    if (auto e = duplicateId(l.edgeBands, joinPath(path, "edgeBands"))) return *e;
    if (auto e = duplicateId(l.hardware, joinPath(path, "hardware"))) return *e;
    if (auto e = duplicateId(l.profileSections, joinPath(path, "profileSections"))) return *e;
    return l;
}

template <class T, class Decode>
void readKeyedObject(Reader& r, const char* key, std::map<std::string, T>& out, Decode decode, const char* what) {
    const Json* v = r.find(key);
    if (v == nullptr) return;
    if (!v->is_object()) return r.failAt(key, std::string("expected an object keyed by ") + what + ", got " + describe(*v));
    for (auto it = v->begin(); it != v->end() && r.ok(); ++it) {
        if (it.key().empty()) return r.fail(schemaError(r.at(key), std::string("empty ") + what));
        auto one = decode(it.value(), joinPath(r.at(key), it.key()));
        if (!one) return r.fail(one.error());
        out[it.key()] = std::move(one.value());
    }
}

core::Result<nesting::Margins> marginsFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "nesting margins");
    nesting::Margins m;
    r.number("left", m.left, Num::NonNegative, true);
    r.number("right", m.right, Num::NonNegative, true);
    r.number("bottom", m.bottom, Num::NonNegative, true);
    r.number("top", m.top, Num::NonNegative, true);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    return m;
}

core::Result<NestingSettings> nestingFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "nesting settings");
    NestingSettings s;
    r.number("toolDiameter", s.toolDiameter, Num::Positive);
    r.number("clearance", s.clearance, Num::NonNegative);
    r.number("chordTolerance", s.chordTolerance, Num::Positive);
    r.nested("margins", s.margins, marginsFromJson);
    r.number("minRemnantLength", s.minRemnantLength, Num::NonNegative);
    r.integerInRange("iterations", s.iterations, 0, kMaxNestingIterations);
    if (const Json* seed = r.find("seed"); seed != nullptr) {
        constexpr long long kMaxSeed = 4294967295LL;
        if (seed->is_number_integer() && seed->get<long long>() >= 0 && seed->get<long long>() <= kMaxSeed)
            s.seed = static_cast<std::uint32_t>(seed->get<long long>());
        else
            r.failAt("seed", "expected an integer from 0 to 4294967295, got " + describe(*seed));
    }
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    if (auto ok = checkNestingSettings(s); !ok) return schemaError(path, ok.error().message);
    return s;
}

core::Result<production::ProfileSawSettings> profileSawFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "profile saw settings");
    production::ProfileSawSettings s;
    r.number("kerf", s.kerf, Num::NonNegative);
    r.number("trimStart", s.trimStart, Num::NonNegative);
    r.number("trimEnd", s.trimEnd, Num::NonNegative);
    r.number("minReusableOffcut", s.minReusableOffcut, Num::NonNegative);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    return s;
}

core::Result<production::ProfileCuttingSettings> profileCuttingFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "profile cutting settings");
    production::ProfileCuttingSettings s;
    r.nested("defaults", s.defaults, profileSawFromJson);
    readKeyedObject(r, "sections", s.sections, profileSawFromJson, "profile section id");
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    return s;
}

Json profileSawJson(const production::ProfileSawSettings& s) {
    return {{"kerf", s.kerf}, {"trimStart", s.trimStart}, {"trimEnd", s.trimEnd}, {"minReusableOffcut", s.minReusableOffcut}};
}

} // namespace

core::Result<ProjectCuttingSettings> projectCuttingSettingsFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "the cutting settings");
    ProjectCuttingSettings c;
    r.nested("defaults", c.defaults, cuttingSettingsFromJson);
    readKeyedObject(r, "materials", c.materials, cuttingSettingsFromJson, "material id");
    if (r.find("nesting") != nullptr) {
        NestingSettings n;
        r.nested("nesting", n, nestingFromJson);
        if (r.ok()) c.nesting = n;
    }
    if (r.find("profiles") != nullptr) { // ADR-0010: only when set
        production::ProfileCuttingSettings prof;
        r.nested("profiles", prof, profileCuttingFromJson);
        if (r.ok()) c.profiles = prof;
    }
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    return c;
}


Json toJson(const ProjectCuttingSettings& c) {
    Json cut = Json::object();
    cut["defaults"] = toJson(c.defaults);
    Json perMaterial = Json::object();
    for (const auto& [id, s] : c.materials) perMaterial[id] = toJson(s);
    cut["materials"] = std::move(perMaterial);
    if (c.nesting) cut["nesting"] = toJson(*c.nesting);
    if (c.profiles) {
        Json prof = Json::object();
        prof["defaults"] = profileSawJson(c.profiles->defaults);
        Json per = Json::object();
        for (const auto& [id, s] : c.profiles->sections) per[id] = profileSawJson(s);
        prof["sections"] = std::move(per);
        cut["profiles"] = std::move(prof);
    }
    return cut;
}

Json projectToJson(const Project& p) {
    Json j = Json::object();
    j["project"] = metadataJson(p.metadata);
    Json libs = Json::object();
    Json mats = Json::array(), bands = Json::array(), hw = Json::array();
    for (const auto& m : p.libraries.materials) mats.push_back(materialJson(m));
    for (const auto& e : p.libraries.edgeBands) bands.push_back(formats::toJson(e));
    for (const auto& h : p.libraries.hardware) hw.push_back(formats::toJson(h));
    libs["materials"] = std::move(mats);
    libs["edgeBands"] = std::move(bands);
    libs["hardware"] = std::move(hw);
    if (!p.libraries.profileSections.empty()) { // ADR-0010: only when present (old files unchanged)
        Json sections = Json::array();
        for (const auto& sec : p.libraries.profileSections) sections.push_back(formats::toJson(sec));
        libs["profileSections"] = std::move(sections);
    }
    j["libraries"] = std::move(libs);
    Json items = Json::array();
    for (const auto& item : p.items) items.push_back(toJson(item));
    j["items"] = std::move(items);
    if (!p.groups.empty()) { // written only when set: files without groups stay byte-identical
        Json groups = Json::array();
        for (const auto& g : p.groups) groups.push_back(toJson(g));
        j["groups"] = std::move(groups);
    }
    if (!p.joints.empty()) j["joints"] = jointsToJson(p.joints); // only when set (joints.hpp)
    Json edits = Json::object();
    for (const auto& [id, e] : p.drawingEdits) edits[id] = toJson(e);
    j["drawingEdits"] = std::move(edits);
    j["cutting"] = toJson(p.cutting);
    j["settings"] = settingsJson(p.settings);
    j["custom"] = p.custom.is_object() ? p.custom : Json::object();
    appendExtra(j, p.extra);
    return j;
}

core::Result<Project> projectFromJson(const Json& payload, std::string_view path) {
    Reader r(payload, path, "a project payload");
    Project p;
    r.nested("project", p.metadata, metadataFromJson, true);
    r.nested("libraries", p.libraries, librariesFromJson);
    r.limitArray("items", limits::kMaxItems, "furniture items");
    r.array("items", p.items, itemFromJson);
    r.limitArray("groups", limits::kMaxGroups, "groups");
    r.array("groups", p.groups, groupFromJson);
    readJoints(r, p.joints);
    readKeyedObject(r, "drawingEdits", p.drawingEdits, drawingEditsFromJson, "drawing id");
    r.nested("cutting", p.cutting, projectCuttingSettingsFromJson);
    r.nested("settings", p.settings, settingsFromJson);
    if (const Json* c = r.find("custom"); c != nullptr) {
        if (!c->is_object()) r.failAt("custom", "expected an object, got " + describe(*c));
        else p.custom = *c;
    }
    if (!r.ok()) return r.error();
    p.extra = r.unknown();
    std::map<std::string, std::size_t> seen;
    for (std::size_t i = 0; i < p.items.size(); ++i) {
        const auto [it, inserted] = seen.emplace(p.items[i].id(), i);
        if (!inserted)
            return schemaError(joinPath(joinPath(joinPath(path, "items"), i), "id"),
                               "duplicate item id \"" + p.items[i].id() + "\" (already used by " +
                                   joinPath(joinPath(path, "items"), it->second) + ")");
    }
    if (auto s = validateStructure(p); !s) return s.error();
    return p;
}

} // namespace fos::project
