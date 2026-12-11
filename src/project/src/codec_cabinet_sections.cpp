// SPDX-License-Identifier: AGPL-3.0-only
// Codecs of the section tree and fronts (sizes, drawer boxes, sliding doors, appliance niches,
// inner drawers).
#include "codec_common.hpp"
#include "fos/furniture/limits.hpp"
#include "fos/project/codec.hpp"

namespace fos::project {
using namespace detail;
using formats::Json;

// ------------------------------------------------------------------ sections

namespace {

Json sizeJson(const furniture::SectionSize& s) {
    Json j = Json::object();
    j["kind"] = furniture::toString(s.kind);
    j["value"] = s.value;
    j["expression"] = s.expression;
    return j;
}

core::Result<furniture::SectionSize> sizeFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "a section size");
    furniture::SectionSize s;
    r.token("kind", s.kind, furnitureEnum<furniture::SizeKind>(),
            furnitureTokens({furniture::SizeKind::Fixed, furniture::SizeKind::Weight, furniture::SizeKind::Expression}),
            true);
    r.number("value", s.value, Num::Any);
    r.text("expression", s.expression);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    if (s.kind != furniture::SizeKind::Expression && !(s.value > 0))
        return schemaError(joinPath(path, "value"), "expected a positive number for a Fixed or Weight size, got " +
                                                        describe(json["value"]));
    if (s.kind == furniture::SizeKind::Expression && s.expression.empty())
        return schemaError(joinPath(path, "expression"), "an Expression size needs a non-empty expression");
    return s;
}

/// "joint" is written only when it is not the default Dowel, so files written before box
/// joints existed stay byte-identical.
Json drawerBoxJson(const furniture::DrawerBoxSpec& b) {
    Json box = Json::object();
    box["slide"] = b.slide.str();
    box["bottom"] = furniture::toString(b.bottom);
    if (b.joint != furniture::JointFastener::Dowel) box["joint"] = furniture::toString(b.joint);
    return box;
}

Json frontJson(const furniture::FrontSpec& f) {
    Json j = Json::object();
    j["kind"] = furniture::toString(f.kind);
    j["overlay"] = furniture::toString(f.overlay);
    j["hingeSide"] = furniture::toString(f.hingeSide);
    j["hinges"] = f.hinges;
    j["handle"] = furniture::toString(f.handle);
    Json heights = Json::array();
    for (const auto& h : f.drawerHeights) heights.push_back(sizeJson(h));
    j["drawerHeights"] = std::move(heights);
    if (f.drawerBox) // absent = no drawer boxes (files written before drawer boxes stay byte-identical)
        j["drawerBox"] = drawerBoxJson(*f.drawerBox);
    if (!f.drawerBoxes.empty()) { // absent = every drawer uses drawerBox; null entry = no box
        Json boxes = Json::array();
        for (const auto& b : f.drawerBoxes) boxes.push_back(b ? drawerBoxJson(*b) : Json());
        j["drawerBoxes"] = std::move(boxes);
    }
    // Sliding doors: written for that kind (or a non-default spec) only, so older files stay
    // byte-identical; "countExpression" only when set.
    if (f.kind == furniture::FrontKind::SlidingDoors || f.sliding != furniture::SlidingDoorSpec{}) {
        Json s = Json::object();
        s["count"] = f.sliding.count;
        if (!f.sliding.countExpression.empty()) s["countExpression"] = f.sliding.countExpression;
        j["sliding"] = std::move(s);
    }
    // Appliance niche: written for that kind (or a non-default spec) only (older files unchanged).
    if (f.kind == furniture::FrontKind::ApplianceNiche || f.niche != furniture::ApplianceNicheSpec{}) {
        Json n = Json::object();
        n["vent"] = furniture::toString(f.niche.vent);
        n["ventSize"] = f.niche.ventSize;
        n["ventEdgeDistance"] = f.niche.ventEdgeDistance;
        n["ventEndMargin"] = f.niche.ventEndMargin;
        j["niche"] = std::move(n);
    }
    // Front style: written only for FramePanel, so slab fronts (and older files) stay
    // byte-identical; "panelMaterial" only when set.
    if (f.style == furniture::FrontStyle::FramePanel) {
        j["style"] = furniture::toString(f.style);
        Json fr = Json::object();
        fr["stileWidth"] = f.frame.stileWidth;
        fr["railWidth"] = f.frame.railWidth;
        fr["panelThickness"] = f.frame.panelThickness;
        if (f.frame.panelMaterial) fr["panelMaterial"] = f.frame.panelMaterial->str();
        fr["grooveDepth"] = f.frame.grooveDepth;
        fr["panelClearance"] = f.frame.panelClearance;
        fr["joint"] = furniture::toString(f.frame.joint);
        // Glass panel: "panelKind" / "glass" only for Glass (grooved fronts stay byte-identical).
        if (f.frame.panelKind == furniture::FramePanelKind::Glass) {
            fr["panelKind"] = furniture::toString(f.frame.panelKind);
            Json gl = Json::object();
            gl["glassThickness"] = f.frame.glass.glassThickness;
            gl["rebateWidth"] = f.frame.glass.rebateWidth;
            gl["rebateDepth"] = f.frame.glass.rebateDepth;
            gl["beads"] = furniture::toString(f.frame.glass.beads);
            fr["glass"] = std::move(gl);
        }
        j["frame"] = std::move(fr);
    }
    return j;
}

core::Result<furniture::GlassPanelSpec> glassFromJson(const Json& json, std::string_view path) {
    using namespace furniture;
    Reader r(json, path, "a glass panel");
    GlassPanelSpec gl;
    r.number("glassThickness", gl.glassThickness, Num::Positive);
    r.number("rebateWidth", gl.rebateWidth, Num::Positive);
    r.number("rebateDepth", gl.rebateDepth, Num::Positive);
    r.token("beads", gl.beads, furnitureEnum<GlassBeads>(), furnitureTokens({GlassBeads::None, GlassBeads::Strip}));
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    return gl;
}

core::Result<furniture::FramePanelSpec> frameFromJson(const Json& json, std::string_view path) {
    using namespace furniture;
    Reader r(json, path, "a frame-and-panel front");
    FramePanelSpec f;
    std::optional<std::string> material;
    r.number("stileWidth", f.stileWidth, Num::Positive);
    r.number("railWidth", f.railWidth, Num::Positive);
    r.number("panelThickness", f.panelThickness, Num::Positive);
    r.optionalText("panelMaterial", material, true);
    r.number("grooveDepth", f.grooveDepth, Num::Positive);
    r.number("panelClearance", f.panelClearance, Num::NonNegative);
    r.token("joint", f.joint, furnitureEnum<FrameJoint>(), furnitureTokens({FrameJoint::StubTenon, FrameJoint::Dowel}));
    r.token("panelKind", f.panelKind, furnitureEnum<FramePanelKind>(),
            furnitureTokens({FramePanelKind::Grooved, FramePanelKind::Glass}));
    r.nested("glass", f.glass, glassFromJson);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    if (material) f.panelMaterial = domain::MaterialId(*material);
    return f;
}

core::Result<furniture::ApplianceNicheSpec> nicheFromJson(const Json& json, std::string_view path) {
    using namespace furniture;
    Reader r(json, path, "an appliance niche");
    ApplianceNicheSpec n;
    r.token("vent", n.vent, furnitureEnum<NicheVent>(),
            furnitureTokens({NicheVent::None, NicheVent::ShelfSlot, NicheVent::BackCutout}));
    r.number("ventSize", n.ventSize, Num::Positive);
    r.number("ventEdgeDistance", n.ventEdgeDistance, Num::Positive);
    r.number("ventEndMargin", n.ventEndMargin, Num::Positive);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    return n;
}

core::Result<furniture::SlidingDoorSpec> slidingFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "sliding doors");
    furniture::SlidingDoorSpec s;
    r.integerInRange("count", s.count, furniture::kMinSlidingDoors, furniture::kMaxSlidingDoors);
    r.text("countExpression", s.countExpression);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    return s;
}

core::Result<furniture::DrawerBoxSpec> drawerBoxFromJson(const Json& json, std::string_view path) {
    using namespace furniture;
    Reader r(json, path, "a drawer box");
    DrawerBoxSpec b;
    std::string slide;
    r.text("slide", slide, true, true);
    r.token("bottom", b.bottom, furnitureEnum<DrawerBottomMount>(),
            furnitureTokens({DrawerBottomMount::Grooved, DrawerBottomMount::NailedUnder}));
    r.token("joint", b.joint, furnitureEnum<JointFastener>(),
            furnitureTokens({JointFastener::None, JointFastener::Confirmat, JointFastener::Dowel}));
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    b.slide = domain::HardwareId(slide);
    return b;
}

/// Entry of "drawerBoxes": null = no box behind that drawer, else a drawer box object.
core::Result<std::optional<furniture::DrawerBoxSpec>> drawerBoxEntryFromJson(const Json& json, std::string_view path) {
    if (json.is_null()) return std::optional<furniture::DrawerBoxSpec>{};
    auto b = drawerBoxFromJson(json, path);
    if (!b) return b.error();
    return std::optional<furniture::DrawerBoxSpec>{std::move(b.value())};
}

core::Result<furniture::FrontSpec> frontFromJson(const Json& json, std::string_view path) {
    using namespace furniture;
    Reader r(json, path, "a front");
    FrontSpec f;
    r.token("kind", f.kind, furnitureEnum<FrontKind>(),
            furnitureTokens({FrontKind::Door, FrontKind::DoorPair, FrontKind::DrawerStack, FrontKind::Flap,
                             FrontKind::SlidingDoors, FrontKind::ApplianceNiche, FrontKind::ApplianceFront}),
            true);
    r.token("overlay", f.overlay, furnitureEnum<OverlayKind>(),
            furnitureTokens({OverlayKind::Full, OverlayKind::Half, OverlayKind::Inset}));
    r.token("hingeSide", f.hingeSide, furnitureEnum<HingeSide>(), furnitureTokens({HingeSide::Left, HingeSide::Right}));
    r.boolean("hinges", f.hinges);
    r.token("handle", f.handle, furnitureEnum<HandlePosition>(),
            furnitureTokens({HandlePosition::None, HandlePosition::Center, HandlePosition::Top, HandlePosition::Bottom}));
    r.limitArray("drawerHeights", furniture::limits::kMaxDrawerHeights, "drawer heights");
    r.array("drawerHeights", f.drawerHeights, sizeFromJson);
    r.nested("drawerBox", f.drawerBox, drawerBoxFromJson);
    r.limitArray("drawerBoxes", furniture::limits::kMaxDrawerHeights, "per-drawer boxes");
    r.array("drawerBoxes", f.drawerBoxes, drawerBoxEntryFromJson);
    r.nested("sliding", f.sliding, slidingFromJson);
    r.nested("niche", f.niche, nicheFromJson);
    r.token("style", f.style, furnitureEnum<FrontStyle>(), furnitureTokens({FrontStyle::Slab, FrontStyle::FramePanel}));
    r.nested("frame", f.frame, frameFromJson);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    return f;
}

/// "supports" / "rail" only when not the generic default.
Json hangingRailJson(const furniture::HangingRailSpec& h) {
    const furniture::HangingRailSpec defaults;
    Json j = Json::object();
    j["heightFromTop"] = h.heightFromTop;
    if (h.rail != defaults.rail) j["rail"] = h.rail.str();
    if (h.supports != defaults.supports) j["supports"] = h.supports.str();
    return j;
}

core::Result<furniture::HangingRailSpec> hangingRailFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "a hanging rail");
    furniture::HangingRailSpec h;
    std::optional<std::string> rail, supports;
    r.number("heightFromTop", h.heightFromTop, Num::Positive);
    r.optionalText("rail", rail, true);
    r.optionalText("supports", supports, true);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    if (rail) h.rail = domain::HardwareId(*rail);
    if (supports) h.supports = domain::HardwareId(*supports);
    return h;
}

/// "joint" only when not Dowel, "handle" only for a Facia front.
Json innerDrawersJson(const furniture::InnerDrawerSpec& d) {
    Json j = Json::object();
    Json heights = Json::array();
    for (const auto& h : d.heights) heights.push_back(sizeJson(h));
    j["heights"] = std::move(heights);
    j["slide"] = d.slide.str();
    j["bottom"] = furniture::toString(d.bottom);
    if (d.joint != furniture::JointFastener::Dowel) j["joint"] = furniture::toString(d.joint);
    j["front"] = furniture::toString(d.front);
    if (d.front == furniture::InnerDrawerFront::Facia) j["handle"] = furniture::toString(d.handle);
    return j;
}

core::Result<furniture::InnerDrawerSpec> innerDrawersFromJson(const Json& json, std::string_view path) {
    using namespace furniture;
    Reader r(json, path, "inner drawers");
    InnerDrawerSpec d;
    std::string slide;
    r.limitArray("heights", furniture::limits::kMaxDrawerHeights, "inner drawer heights");
    r.array("heights", d.heights, sizeFromJson);
    r.text("slide", slide, true, true);
    r.token("bottom", d.bottom, furnitureEnum<DrawerBottomMount>(),
            furnitureTokens({DrawerBottomMount::Grooved, DrawerBottomMount::NailedUnder}));
    r.token("joint", d.joint, furnitureEnum<JointFastener>(),
            furnitureTokens({JointFastener::None, JointFastener::Confirmat, JointFastener::Dowel}));
    r.token("front", d.front, furnitureEnum<InnerDrawerFront>(),
            furnitureTokens({InnerDrawerFront::Box, InnerDrawerFront::Facia}));
    r.token("handle", d.handle, furnitureEnum<InnerFaciaHandle>(),
            furnitureTokens({InnerFaciaHandle::None, InnerFaciaHandle::CutOut}));
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    d.slide = domain::HardwareId(slide);
    return d;
}

/// Only the field of the rule's mode is written.
Json spacingRuleJson(const furniture::SpacingRule& rule) {
    Json j = Json::object();
    j["mode"] = furniture::toString(rule.mode);
    switch (rule.mode) {
    case furniture::SpacingMode::Count: j["count"] = rule.count; break;
    case furniture::SpacingMode::Step: j["step"] = rule.step; break;
    case furniture::SpacingMode::MinGap: j["minGap"] = rule.minGap; break;
    case furniture::SpacingMode::Positions: j["positions"] = rule.positions; break;
    }
    return j;
}

core::Result<double> positionFromJson(const Json& json, std::string_view path) {
    return readNumber(json, path, Num::NonNegative);
}

core::Result<furniture::SpacingRule> spacingRuleFromJson(const Json& json, std::string_view path) {
    using furniture::SpacingMode;
    Reader r(json, path, "a spacing rule");
    furniture::SpacingRule rule;
    r.token("mode", rule.mode, furnitureEnum<SpacingMode>(),
            furnitureTokens({SpacingMode::Count, SpacingMode::Step, SpacingMode::MinGap, SpacingMode::Positions}), true);
    r.integerInRange("count", rule.count, 0, furniture::limits::kMaxShelvesPerSection);
    r.number("step", rule.step, Num::NonNegative);
    r.number("minGap", rule.minGap, Num::NonNegative);
    r.limitArray("positions", static_cast<std::size_t>(furniture::limits::kMaxShelvesPerSection), "positions");
    r.array("positions", rule.positions, positionFromJson);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    return rule;
}

} // namespace

Json toJson(const furniture::Section& s) {
    Json j = Json::object();
    j["size"] = sizeJson(s.size);
    j["split"] = furniture::toString(s.split);
    j["shelfCount"] = s.shelfCount;
    if (s.front) j["front"] = frontJson(*s.front);
    // Written only when set, so files without hanging rails stay byte-identical.
    if (s.hangingRail) j["hangingRail"] = hangingRailJson(*s.hangingRail);
    // Written only when set, so files without inner drawers stay byte-identical.
    if (s.innerDrawers) j["innerDrawers"] = innerDrawersJson(*s.innerDrawers);
    // Written only when set, so files without spacing rules stay byte-identical.
    if (s.shelfRule) j["shelfRule"] = spacingRuleJson(*s.shelfRule);
    if (s.dividerRule) j["dividerRule"] = spacingRuleJson(*s.dividerRule);
    Json children = Json::array();
    for (const auto& c : s.children) children.push_back(toJson(c));
    j["children"] = std::move(children);
    return j;
}

core::Result<furniture::Section> sectionFromJson(const Json& json, std::string_view path) {
    using namespace furniture;
    Reader r(json, path, "a section");
    Section s;
    r.nested("size", s.size, sizeFromJson);
    r.token("split", s.split, furnitureEnum<SplitDirection>(),
            furnitureTokens({SplitDirection::None, SplitDirection::Vertical, SplitDirection::Horizontal}));
    r.integerInRange("shelfCount", s.shelfCount, 0, furniture::limits::kMaxShelvesPerSection);
    if (const Json* f = r.find("front"); f != nullptr && !f->is_null()) r.nested("front", s.front, frontFromJson);
    r.nested("hangingRail", s.hangingRail, hangingRailFromJson);
    r.nested("innerDrawers", s.innerDrawers, innerDrawersFromJson);
    r.nested("shelfRule", s.shelfRule, spacingRuleFromJson);
    r.nested("dividerRule", s.dividerRule, spacingRuleFromJson);
    r.limitArray("children", furniture::limits::kMaxSectionChildren, "child sections");
    r.array("children", s.children, sectionFromJson);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    return s;
}
} // namespace fos::project

