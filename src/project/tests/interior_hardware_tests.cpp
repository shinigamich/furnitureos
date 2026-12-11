// SPDX-License-Identifier: AGPL-3.0-only
// Shelf / divider rules in project files and commands, joint pattern editing (max spacing,
// cam locks with dowels), copy / mirror / replace of connectors and "close with edge band".
#include "fos/machining/face.hpp"
#include "fos/project/codec.hpp"
#include "fos/project/edge_banding.hpp"
#include "joints_support.hpp"

#include <gmock/gmock.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <tuple>

namespace fos::project::test {
using domain::EdgeSide;
using domain::Face;
using furniture::PanelOrientation;
using ::testing::HasSubstr;

namespace {
furniture::SpacingRule stepRule(double step) {
    furniture::SpacingRule r;
    r.mode = furniture::SpacingMode::Step;
    r.step = step;
    return r;
}
std::tuple<long, long, long> mm(double x, double y, double z) {
    return {std::lround(x * 1000), std::lround(y * 1000), std::lround(z * 1000)};
}
/// Centres (assembly frame, 0.001 mm) of the holes of `part` written by `source`.
std::set<std::tuple<long, long, long>> centresFrom(const domain::Part& part, const std::string& source) {
    std::set<std::tuple<long, long, long>> out;
    for (const auto& op : part.operations)
        if (const auto* h = std::get_if<domain::Hole>(&op.shape); h != nullptr && op.source == source) {
            const auto s = machining::holeAxisInAssembly(part, *h).start;
            out.insert(mm(s.x, s.y, s.z));
        }
    return out;
}
const domain::HardwareInstance* hardwareOf(const Resolved& r, const std::string& id) {
    for (const auto& a : r.model.assemblies)
        for (const auto& h : a.hardware)
            if (h.id.str() == id) return &h;
    return nullptr;
}
/// Left side x 0..18, right side x 782..800 (720 high, 560 deep), shelf x 18..782 at z 300..318.
Project carcassOfPanels() {
    Project p = newProject(meta());
    p.items.push_back(panelItem("left", PanelOrientation::VerticalSide, 720, 560, 0, 0, 0));
    p.items.push_back(panelItem("right", PanelOrientation::VerticalSide, 720, 560, 782, 0, 0));
    p.items.push_back(panelItem("shelf", PanelOrientation::Horizontal, 764, 560, 18, 0, 300));
    return p;
}
/// Bottom x 0..800, z 0..18; sides 720 high standing on it at x 0..18 and 782..800.
Project sidesOnBottom() {
    Project p = newProject(meta());
    p.items.push_back(panelItem("bottom", PanelOrientation::Horizontal, 800, 560, 0, 0, 0));
    p.items.push_back(panelItem("left", PanelOrientation::VerticalSide, 720, 560, 0, 0, 18));
    p.items.push_back(panelItem("right", PanelOrientation::VerticalSide, 720, 560, 782, 0, 18));
    return p;
}
} // namespace

TEST(SpacingRuleFiles, RulesRoundTripAndAreOnlyWrittenWhenSet) {
    Project p = newProject(meta());
    p.items.push_back(baseCabinetItem());
    EXPECT_EQ(projectToJson(p).dump().find("Rule"), std::string::npos); // nothing written without rules

    furniture::CabinetDefinition& cab = *p.items[0].cabinet();
    cab.interior.shelfCount = 0;
    cab.interior.split = furniture::SplitDirection::Vertical;
    cab.interior.dividerRule = furniture::SpacingRule{furniture::SpacingMode::Positions, 0, 0, 0, {200, 400}};
    furniture::Section compartment;
    compartment.shelfRule = stepRule(320);
    cab.interior.children = {compartment};
    const auto json = projectToJson(p);
    const auto& interior = json["items"][0]["interior"];
    EXPECT_EQ(interior["dividerRule"]["mode"], "Positions");
    EXPECT_EQ(interior["dividerRule"]["positions"], formats::Json::parse("[200.0, 400.0]"));
    EXPECT_FALSE(interior["dividerRule"].contains("step")); // only the field of the mode
    EXPECT_EQ(interior["children"][0]["shelfRule"], formats::Json::parse(R"({"mode":"Step","step":320.0})"));
    auto back = projectFromJson(json);
    ASSERT_TRUE(back.ok()) << back.error().message;
    EXPECT_EQ(back.value().items[0].cabinet()->interior, cab.interior);
    EXPECT_EQ(projectToJson(back.value()).dump(), json.dump());

    auto bad = json;
    bad["items"][0]["interior"]["dividerRule"]["mode"] = "Random";
    auto r = projectFromJson(bad, "/payload");
    ASSERT_FALSE(r.ok());
    EXPECT_THAT(r.error().message, HasSubstr("/payload/items/0/interior/dividerRule/mode"));
}

TEST(SpacingRuleCommands, ShelfAndDividerRulesAreOneUndoStepEach) {
    Project p = newProject(meta());
    p.items.push_back(baseCabinetItem());
    Document doc(p);
    ASSERT_TRUE(doc.execute(commands::setShelfRule("cab1", "", stepRule(250))).ok());
    EXPECT_EQ(doc.project().items[0].cabinet()->interior.shelfCount, 0);
    EXPECT_EQ(doc.project().items[0].cabinet()->interior.shelfRule, stepRule(250));
    furniture::SpacingRule two;
    two.count = 2; // Count mode
    ASSERT_TRUE(doc.execute(commands::setDividerRule("cab1", "", furniture::SplitDirection::Vertical, two)).ok());
    const Resolved r = resolved(doc.project());
    EXPECT_NE(findPart(r, "cab1/partition.2"), nullptr);
    EXPECT_NE(findPart(r, "cab1/shelf.3.1"), nullptr); // the template's shelf rule in compartment 3
    ASSERT_TRUE(doc.undo().ok());
    ASSERT_TRUE(doc.undo().ok());
    EXPECT_EQ(doc.project().items[0].cabinet()->interior, p.items[0].cabinet()->interior);
    EXPECT_FALSE(doc.execute(commands::setShelfRule("cab1", "9", stepRule(250))).ok()); // no such section
}

TEST(JointPattern, MaxSpacingSetsTheAutomaticCount) {
    ConnectorSettings s;
    s.maxSpacing = 200;
    // 560 - 2 * 50 = 460 -> ceil(460 / 200) + 1 = 4 connectors, 460 / 3 apart.
    const auto pos = connectorPositions(560, s).value();
    ASSERT_EQ(pos.size(), 4u);
    EXPECT_NEAR(pos[1], 50 + 460.0 / 3, 1e-9);
    EXPECT_NEAR(pos[3], 510, 1e-9);
    s.count = 2; // an explicit count wins
    EXPECT_EQ(connectorPositions(560, s).value(), (std::vector<double>{50, 510}));
    s.count = 0;
    s.maxSpacing = -1;
    EXPECT_FALSE(connectorPositions(560, s).ok());

    Joint j;
    j.id = "joint.1";
    j.a = {"side", "side/panel", Face::W2};
    j.b = {"top", "top/panel", Face::B};
    j.connector.addDowels = true; // confirmat + dowels is refused
    EXPECT_THAT(validateJoint(j).error().message, HasSubstr("companion dowels go only with cam locks"));
    j.connector.type = ConnectorType::CamLock;
    EXPECT_TRUE(validateJoint(j).ok());
    j.connector.dowelOffset = 0;
    EXPECT_FALSE(validateJoint(j).ok());

    // 50 -> 82, 280 (= middle of 560) -> 312, 510 -> 478; 20 + 32 would pass 40.
    EXPECT_EQ(companionDowelPositions(560, {50, 280, 510}, 32).value(), (std::vector<double>{82, 312, 478}));
    EXPECT_FALSE(companionDowelPositions(40, {20}, 32).ok());
}

TEST(JointPattern, EditedPatternIsSavedAndRegenerated) {
    Document doc(sideAndTop());
    ASSERT_TRUE(doc.execute(commands::autoConnect({}, ConnectorSettings{})).ok());
    Joint edited = doc.project().joints[0];
    edited.connector.edgeOffset = 80;
    edited.connector.maxSpacing = 150;
    ASSERT_TRUE(doc.execute(commands::setJoint(edited)).ok());
    // 560 - 160 = 400 -> ceil(400 / 150) + 1 = 4 confirmats at 80, 213.33, 346.67, 480.
    const Resolved r = resolved(doc.project());
    EXPECT_EQ(hardwareOf(r, "joint.1")->quantity, 4);
    EXPECT_EQ(centresFrom(*findPart(r, "side/panel"), "joint.1").count(mm(9, 80, 720)), 1u);
    const auto json = projectToJson(doc.project());
    EXPECT_EQ(json["joints"][0]["connector"]["maxSpacing"], 150.0);
    EXPECT_FALSE(json["joints"][0]["connector"].contains("addDowels"));
    auto back = projectFromJson(json);
    ASSERT_TRUE(back.ok()) << back.error().message;
    EXPECT_EQ(back.value().joints, doc.project().joints);
}

TEST(JointReplace, ConfirmatsBecomeCamLocksWithDowelsInOneStep) {
    Document doc(sideAndTop());
    ASSERT_TRUE(doc.execute(commands::autoConnect({}, ConnectorSettings{})).ok());
    ConnectorReplacement rep;
    rep.from = ConnectorType::Confirmat;
    rep.to = ConnectorType::CamLock;
    rep.addDowels = true;
    ASSERT_TRUE(doc.execute(commands::replaceConnectors(rep)).ok());
    const Joint& j = doc.project().joints[0];
    EXPECT_EQ(j.connector.type, ConnectorType::CamLock);
    EXPECT_TRUE(j.connector.addDowels);
    const Resolved r = resolved(doc.project());
    // Cams at 50 / 280 / 510 along y; dowels 32 mm towards the middle: y = 82, 312, 478, on the
    // side's top edge (x = 9, z = 720) and in the top's face B (z = 720).
    EXPECT_EQ(centresFrom(*findPart(r, "side/panel"), "joint.1.dowels"),
              (std::set{mm(9, 82, 720), mm(9, 312, 720), mm(9, 478, 720)}));
    EXPECT_EQ(centresFrom(*findPart(r, "top/panel"), "joint.1.dowels"),
              (std::set{mm(9, 82, 720), mm(9, 312, 720), mm(9, 478, 720)}));
    EXPECT_EQ(hardwareOf(r, "joint.1")->definition.str(), "hw.cam_15");
    EXPECT_EQ(hardwareOf(r, "joint.1.dowels")->quantity, 3);
    EXPECT_EQ(hardwareOf(r, "joint.1.dowels")->definition.str(), "hw.dowel_8x30");
    EXPECT_FALSE(std::any_of(r.diagnostics.begin(), r.diagnostics.end(),
                             [](const core::Diagnostic& d) { return d.code.rfind("project.joint", 0) == 0; }));
    ASSERT_TRUE(doc.undo().ok());
    EXPECT_EQ(doc.project().joints[0].connector.type, ConnectorType::Confirmat);
    // Nothing left to replace.
    rep.from = ConnectorType::Screw;
    EXPECT_THAT(doc.execute(commands::replaceConnectors(rep)).error().message,
                HasSubstr("Nothing in the project uses Screw connectors"));
}

TEST(JointReplace, CabinetFastenersFollowWithinTheSelection) {
    Project p = sideAndTop();
    p.items.push_back(baseCabinetItem());
    Document doc(p);
    ConnectorReplacement rep;
    rep.from = ConnectorType::Confirmat;
    rep.to = ConnectorType::Dowel;
    rep.itemIds = {"cab1"};
    ASSERT_TRUE(doc.execute(commands::replaceConnectors(rep)).ok());
    const auto& o = doc.project().items[2].cabinet()->construction;
    EXPECT_EQ(o.topFastener, furniture::JointFastener::Dowel);
    EXPECT_EQ(o.bottomFastener, furniture::JointFastener::Dowel);
    EXPECT_EQ(o.dividerFastener, furniture::JointFastener::Dowel);
    // Cam locks do not exist in cabinet constructions: nothing to replace in the cabinet.
    rep.from = ConnectorType::Dowel;
    rep.to = ConnectorType::CamLock;
    EXPECT_THAT(doc.execute(commands::replaceConnectors(rep)).error().message,
                HasSubstr("Nothing in the selection uses Dowel connectors"));
    rep.itemIds = {"nope"};
    EXPECT_FALSE(doc.execute(commands::replaceConnectors(rep)).ok());
}

TEST(JointCopy, SameConnectorsOnTheOppositeEndOfTheShelf) {
    Document doc(carcassOfPanels());
    ASSERT_TRUE(doc.execute(commands::autoConnect({"left", "shelf"}, ConnectorSettings{})).ok());
    ASSERT_EQ(doc.project().joints.size(), 1u);
    EXPECT_EQ(doc.project().joints[0].a.face, Face::W1); // shelf end at x = 18
    ASSERT_TRUE(doc.execute(commands::copyJointToOppositeEnd("joint.1")).ok());
    ASSERT_EQ(doc.project().joints.size(), 2u);
    const Joint& copy = doc.project().joints[1];
    EXPECT_EQ(copy.id, "joint.2");
    EXPECT_EQ(copy.a, (JointEnd{"shelf", "shelf/panel", Face::W2}));
    EXPECT_EQ(copy.b.item, "right");
    // Right side: confirmat through holes at x = 800 (its outer face), y = 50 / 280 / 510, z = 309.
    const Resolved r = resolved(doc.project());
    EXPECT_EQ(centresFrom(*findPart(r, "right/panel"), "joint.2"),
              (std::set{mm(800, 50, 309), mm(800, 280, 309), mm(800, 510, 309)}));
    // Nothing touches the shelf's front edge's opposite... a face-to-face joint cannot be copied.
    EXPECT_FALSE(doc.execute(commands::copyJointToOppositeEnd("joint.9")).ok());
    Document lone(sideAndTop());
    ASSERT_TRUE(lone.execute(commands::autoConnect({}, ConnectorSettings{})).ok());
    EXPECT_THAT(lone.execute(commands::copyJointToOppositeEnd("joint.1")).error().message,
                HasSubstr("touches edge W1 of 'side/panel'"));
}

TEST(JointMirror, SideOnBottomIsMirroredToTheOtherSide) {
    Document doc(sidesOnBottom());
    ASSERT_TRUE(doc.execute(commands::autoConnect({"left", "bottom"}, ConnectorSettings{})).ok());
    ASSERT_EQ(doc.project().joints.size(), 1u);
    ASSERT_TRUE(doc.execute(commands::mirrorJoint("joint.1")).ok());
    ASSERT_EQ(doc.project().joints.size(), 2u);
    const Joint& m = doc.project().joints[1];
    EXPECT_EQ(m.a, (JointEnd{"right", "right/panel", Face::W1})); // the right side's lower end
    EXPECT_EQ(m.b, doc.project().joints[0].b);                     // the same face of the bottom
    // Bottom: through holes from its underside (z = 0) under the right side's middle x = 791.
    const Resolved r = resolved(doc.project());
    EXPECT_EQ(centresFrom(*findPart(r, "bottom/panel"), "joint.2"),
              (std::set{mm(791, 50, 0), mm(791, 280, 0), mm(791, 510, 0)}));

    Project single = sidesOnBottom();
    single.items.pop_back(); // no right side
    Document one(single);
    ASSERT_TRUE(one.execute(commands::autoConnect({}, ConnectorSettings{})).ok());
    EXPECT_THAT(one.execute(commands::mirrorJoint("joint.1")).error().message,
                HasSubstr("at the mirrored position (791, 280, 18)"));
}

TEST(EdgeBandingClose, VisibleOrAllOpenEdgesOfFreePanels) {
    Document doc(carcassOfPanels());
    const std::vector<EdgeTarget> shelf{{"shelf", ""}};
    // Shelf ends W1 / W2 lie on the sides (covered), front L1 and back L2 are free.
    const auto open = openEdges(doc.project(), resolved(doc.project()).model, shelf);
    ASSERT_EQ(open.size(), 4u);
    EXPECT_FALSE(open[0].covered); // L1
    EXPECT_FALSE(open[1].covered); // L2
    EXPECT_TRUE(open[2].covered);  // W1
    EXPECT_TRUE(open[3].covered);  // W2
    ASSERT_TRUE(doc.execute(commands::bandOpenEdges(shelf, defaults::kAbs2, EdgeFilter::Visible)).ok());
    const auto& edges = doc.project().items[2].panel()->panel.edges;
    EXPECT_EQ(edges[0], domain::EdgeBandId(defaults::kAbs2));
    EXPECT_EQ(edges[1], domain::EdgeBandId(defaults::kAbs2));
    EXPECT_FALSE(edges[2].has_value());
    EXPECT_FALSE(edges[3].has_value());
    // A second "visible" run finds nothing; "all" bands the two ends with another band.
    EXPECT_THAT(doc.execute(commands::bandOpenEdges(shelf, defaults::kAbs2, EdgeFilter::Visible)).error().message,
                HasSubstr("no visible edge without an edge band"));
    ASSERT_TRUE(doc.execute(commands::bandOpenEdges(shelf, defaults::kAbs04, EdgeFilter::All)).ok());
    EXPECT_EQ(doc.project().items[2].panel()->panel.edges[3], domain::EdgeBandId(defaults::kAbs04));
    EXPECT_EQ(doc.project().items[2].panel()->panel.edges[0], domain::EdgeBandId(defaults::kAbs2)); // kept
    ASSERT_TRUE(doc.undo().ok());
    EXPECT_FALSE(doc.project().items[2].panel()->panel.edges[3].has_value());
    EXPECT_FALSE(doc.execute(commands::bandOpenEdges(shelf, "eb.none", EdgeFilter::All)).ok());
}

TEST(EdgeBandingClose, CabinetPartsGetSlotOverrides) {
    Project p = newProject(meta());
    p.items.push_back(baseCabinetItem());
    Document doc(p);
    const auto open = [&](const std::string& part) {
        return openEdges(doc.project(), resolved(doc.project()).model, {{"cab1", part}});
    };
    // Rear top rail: its lower edge L1 faces the inside of the cabinet; its upper edge (L2) lies
    // under the top and its ends (W1 / W2) against the sides.
    const auto rail = open("cab1/rail.back");
    ASSERT_EQ(rail.size(), 4u);
    EXPECT_EQ(rail[0].side, EdgeSide::L1);
    EXPECT_FALSE(rail[0].covered);
    EXPECT_TRUE(rail[1].covered && rail[2].covered && rail[3].covered);
    // The plinth board's lower edge (L1) stands on the floor and counts as covered; the others
    // lie under the bottom and against the sides.
    const auto plinth = open("cab1/plinth");
    ASSERT_EQ(plinth.size(), 4u);
    for (const OpenEdge& e : plinth) EXPECT_TRUE(e.covered) << domain::toString(e.side);
    // The side: front edge banded by the cabinet rule, rear edge against the back.
    for (const OpenEdge& e : open("cab1/side.left")) EXPECT_TRUE(e.covered) << domain::toString(e.side);

    const std::vector<EdgeTarget> targets{{"cab1", "cab1/rail.back"}, {"cab1", "cab1/side.left"}};
    {
        auto banded = doc.execute(commands::bandOpenEdges(targets, defaults::kAbs04, EdgeFilter::Visible));
        ASSERT_TRUE(banded.ok()) << banded.error().message;
    }
    const auto& overrides = doc.project().items[0].cabinet()->materials.overrides;
    ASSERT_EQ(overrides.count("rail.back"), 1u);
    EXPECT_EQ(overrides.at("rail.back").edges.size(), 1u);
    EXPECT_EQ(overrides.at("rail.back").edges.at(EdgeSide::L1), std::optional<domain::EdgeBandId>(defaults::kAbs04));
    EXPECT_EQ(overrides.count("side.left"), 0u); // nothing visible to band there
    EXPECT_EQ(findPart(resolved(doc.project()), "cab1/rail.back")->edge(EdgeSide::L1),
              std::optional<domain::EdgeBandId>(defaults::kAbs04));
    ASSERT_TRUE(doc.execute(commands::bandOpenEdges(targets, defaults::kAbs04, EdgeFilter::All)).ok());
    EXPECT_TRUE(open("cab1/rail.back").empty());
    EXPECT_TRUE(open("cab1/side.left").empty());
    ASSERT_TRUE(doc.undo().ok());
    ASSERT_TRUE(doc.undo().ok());
    EXPECT_EQ(doc.project().items[0].cabinet()->materials, p.items[0].cabinet()->materials);
}

} // namespace fos::project::test
