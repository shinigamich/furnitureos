// SPDX-License-Identifier: AGPL-3.0-only
// Codecs of the profile types (ADR-0010): ProfileOutline, ProfileSection, ProfilePart.
#include "codec_reader.hpp"
#include "fos/formats/codec.hpp"
#include "shape_codec.hpp"

namespace fos::formats {
using namespace detail;

Json toJson(const domain::ProfileEndCut& cut) {
    Json j = Json::object();
    j["angle"] = cut.angle;
    if (cut.plane == domain::MitrePlane::Height) j["plane"] = "height";
    return j;
}

core::Result<domain::ProfileEndCut> profileEndCutFromJson(const Json& json, std::string_view path) {
    ObjectReader r(json, path, "an end cut {\"angle\"[, \"plane\"]}");
    domain::ProfileEndCut cut;
    r.number("angle", cut.angle, NumberRule::Any, true);
    std::string plane = "width";
    r.text("plane", plane);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    if (plane == "height") cut.plane = domain::MitrePlane::Height;
    else if (plane != "width")
        return schemaError(joinPath(path, "plane"), "expected one of \"width\", \"height\", got \"" + plane + "\"");
    return cut;
}

Json toJson(const domain::ProfileOutline& outline) {
    Json j = Json::object();
    j["outer"] = contourJson(outline.outer);
    if (!outline.holes.empty()) {
        Json holes = Json::array();
        for (const auto& hole : outline.holes) holes.push_back(contourJson(hole));
        j["holes"] = std::move(holes);
    }
    return j;
}

core::Result<domain::ProfileOutline> profileOutlineFromJson(const Json& json, std::string_view path) {
    ObjectReader r(json, path, "a section outline");
    domain::ProfileOutline outline;
    if (const Json* outer = r.find("outer", true)) {
        auto contour = contourFromJsonAt(*outer, r.childPath("outer"), "the outer contour");
        if (!contour) r.fail(contour.error());
        else outline.outer = std::move(contour.value());
    }
    if (const Json* holes = r.find("holes")) {
        const std::string base = r.childPath("holes");
        if (!holes->is_array()) {
            r.failAt("holes", "expected an array of hole contours, got " + describe(*holes));
        } else if (holes->size() > kMaxProfileHoles) {
            r.failAt("holes", "the section has " + std::to_string(holes->size()) + " holes; at most " +
                                  std::to_string(kMaxProfileHoles) + " are allowed");
        } else {
            for (std::size_t k = 0; k < holes->size() && r.ok(); ++k) {
                auto contour = contourFromJsonAt((*holes)[k], joinPath(base, k), "hole " + std::to_string(k));
                if (!contour) r.fail(contour.error());
                else outline.holes.push_back(std::move(contour.value()));
            }
        }
    }
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    if (auto check = domain::validateProfileOutline(outline); !check)
        return schemaError(path, check.error().message);
    return outline;
}

Json toJson(const domain::ProfileSection& s) {
    Json j = Json::object();
    j["id"] = s.id.str();
    j["name"] = s.name;
    j["manufacturer"] = s.manufacturer;
    j["code"] = s.code;
    j["supplier"] = s.supplier;
    j["material"] = s.material;
    j["finish"] = s.finish;
    j["outline"] = toJson(s.outline);
    j["stockLength"] = s.stockLength;
    j["pricePerMetre"] = s.pricePerMetre;
    j["color"] = toJson(s.color);
    writeCustom(j, s.custom);
    return j;
}

core::Result<domain::ProfileSection> profileSectionFromJson(const Json& json, std::string_view path) {
    ObjectReader r(json, path, "a profile section");
    domain::ProfileSection s;
    r.text("id", s.id.value, true, true);
    r.text("name", s.name, true, true);
    r.text("manufacturer", s.manufacturer);
    r.text("code", s.code);
    r.text("supplier", s.supplier);
    r.text("material", s.material);
    r.text("finish", s.finish);
    r.nested("outline", s.outline, profileOutlineFromJson, true);
    r.number("stockLength", s.stockLength, NumberRule::NonNegative);
    r.number("pricePerMetre", s.pricePerMetre, NumberRule::NonNegative);
    r.nested("color", s.color, colorFromJson);
    r.customAndUnknown(s.custom);
    if (!r.ok()) return r.error();
    return s;
}

Json toJson(const domain::ProfilePart& p) {
    Json j = Json::object();
    j["id"] = p.id.str();
    j["name"] = p.name;
    j["section"] = p.section.str();
    j["outline"] = toJson(p.outline);
    j["length"] = p.length;
    if (!p.startCut.isSquare()) j["startCut"] = toJson(p.startCut);
    if (!p.endCut.isSquare()) j["endCut"] = toJson(p.endCut);
    j["placement"] = toJson(p.placement);
    writeCustom(j, p.custom, {"startCut", "endCut"});
    return j;
}

core::Result<domain::ProfilePart> profilePartFromJson(const Json& json, std::string_view path) {
    ObjectReader r(json, path, "a profile part");
    domain::ProfilePart p;
    r.text("id", p.id.value, true, true);
    r.text("name", p.name, true);
    r.text("section", p.section.value, true, true);
    r.nested("outline", p.outline, profileOutlineFromJson, true);
    r.number("length", p.length, NumberRule::Positive, true);
    r.nested("startCut", p.startCut, profileEndCutFromJson);
    r.nested("endCut", p.endCut, profileEndCutFromJson);
    r.nested("placement", p.placement, transformFromJson);
    r.customAndUnknown(p.custom);
    if (!r.ok()) return r.error();
    if (auto check = domain::validateProfilePart(p); !check) return schemaError(path, check.error().message);
    return p;
}

} // namespace fos::formats
