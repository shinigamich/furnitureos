// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/machining/face.hpp"
#include "fos/project/codec.hpp"
#include "joints_support.hpp"

#include <algorithm>
#include <set>

namespace fos::project::test {
using domain::Face;
using furniture::PanelOrientation;

namespace {
const Joint* onlyJoint(const Project& p) { return p.joints.size() == 1 ? &p.joints[0] : nullptr; }
bool hasDiagnostic(const Resolved& r, const std::string& code) {
    return std::any_of(r.diagnostics.begin(), r.diagnostics.end(), [&](const core::Diagnostic& d) { return d.code == code; });
}
/// Hole centres in the part's ASSEMBLY frame, rounded to 0.001 mm.
std::set<std::tuple<long, long, long>> centres(const domain::Part& part) {
    std::set<std::tuple<long, long, long>> out;
    for (const auto* h : holesOf(part)) {
        const auto s = machining::holeAxisInAssembly(part, *h).start;
        out.insert({std::lround(s.x * 1000), std::lround(s.y * 1000), std::lround(s.z * 1000)});
    }
    return out;
}
std::tuple<long, long, long> mm(double x, double y, double z) {
    return {std::lround(x * 1000), std::lround(y * 1000), std::lround(z * 1000)};
}
} // namespace

TEST(JointRules, RuleOfThumbCount) {
    // 2 up to 400 mm, then +1 per started 300 mm.
    EXPECT_EQ(ruleOfThumbCount(300), 2);
    EXPECT_EQ(ruleOfThumbCount(400), 2);
    EXPECT_EQ(ruleOfThumbCount(401), 3);
    EXPECT_EQ(ruleOfThumbCount(700), 3);
    EXPECT_EQ(ruleOfThumbCount(701), 4);
    EXPECT_EQ(ruleOfThumbCount(1000), 4);
    EXPECT_EQ(ruleOfThumbCount(1001), 5);
}

TEST(JointRules, ConnectorPositions) {
    ConnectorSettings s;
    // 560: 3 connectors from 50 to 510, spacing 460 / 2 = 230.
    EXPECT_EQ(connectorPositions(560, s).value(), (std::vector<double>{50, 280, 510}));
    // 90 <= 2 * 50: one centred connector.
    EXPECT_EQ(connectorPositions(90, s).value(), (std::vector<double>{45}));
    s.count = 4; // 50 + k * 600 / 3
    EXPECT_EQ(connectorPositions(700, s).value(), (std::vector<double>{50, 250, 450, 650}));
    EXPECT_FALSE(connectorPositions(80, s).ok()); // explicit count on a too short contact
    s.positions = {200, 30};
    EXPECT_EQ(connectorPositions(560, s).value(), (std::vector<double>{30, 200}));
    s.positions = {600};
    const auto bad = connectorPositions(560, s);
    ASSERT_FALSE(bad.ok());
    EXPECT_NE(bad.error().message.find("outside the contact (0 to 560 mm)"), std::string::npos) << bad.error().message;
    ConnectorSettings pins;
    pins.type = ConnectorType::ShelfPin; // two pins whatever the length
    EXPECT_EQ(connectorPositions(1000, pins).value().size(), 2u);
}

TEST(JointRules, Validation) {
    Joint j;
    j.id = "joint.1";
    j.a = {"side", "side/panel", Face::W2};
    j.b = {"top", "top/panel", Face::B};
    EXPECT_TRUE(validateJoint(j).ok());
    j.connector.type = ConnectorType::Screw;
    EXPECT_TRUE(validateJoint(j).ok());
    j.kind = ContactKind::FaceToFace; // a's face is an edge
    EXPECT_FALSE(validateJoint(j).ok());
    j.a.face = Face::A;
    EXPECT_TRUE(validateJoint(j).ok());
    j.connector.type = ConnectorType::Confirmat; // not for face-to-face
    EXPECT_FALSE(validateJoint(j).ok());
    j.connector.type = ConnectorType::None;
    j.tolerance = 0;
    EXPECT_FALSE(validateJoint(j).ok());
}

TEST(JointDetect, ButtJointSideUnderTop) {
    const Project p = sideAndTop();
    const Resolved r = resolved(p);
    const auto contacts = detectContacts(p, r.model);
    ASSERT_EQ(contacts.size(), 1u);
    const Contact& c = contacts[0];
    EXPECT_EQ(c.kind, ContactKind::EdgeToFace);
    // The side's upper edge (local x = L = 720 -> W2) carries the top's lower face B (z = 720).
    EXPECT_EQ(c.a.item, "side");
    EXPECT_EQ(c.a.part, "side/panel");
    EXPECT_EQ(c.a.face, Face::W2);
    EXPECT_EQ(c.b.item, "top");
    EXPECT_EQ(c.b.face, Face::B);
    EXPECT_NEAR(c.length, 560, 1e-9); // side depth
    EXPECT_NEAR(c.width, 18, 1e-9);   // side thickness
    EXPECT_NEAR(c.origin.z, 720, 1e-9);
    EXPECT_NEAR(c.normal.z, 1, 1e-9);
    EXPECT_NEAR(std::fabs(c.uAxis.y), 1, 1e-9); // joint axis along the depth
    EXPECT_EQ(findJoint(p, c), nullptr);
}

TEST(JointDetect, ToleranceFaceToFaceEdgeToEdgeAndFilter) {
    Project p = sideAndTop();
    // Top lifted by 0.3: still a contact with tolerance 0.5, not with 0.2; lifted by 1: none.
    p.items[1] = panelItem("top", PanelOrientation::Horizontal, 800, 560, 0, 0, 720.3);
    EXPECT_EQ(detectContacts(p, resolved(p).model).size(), 1u);
    EXPECT_NEAR(detectContacts(p, resolved(p).model)[0].gap, 0.3, 1e-9);
    EXPECT_TRUE(detectContacts(p, resolved(p).model, {0.2, {}}).empty());

    Project q = newProject(meta());
    // p1 x 0..600, y 0..300, z 0..18; p2 x 200..800 on top (z 18..36): overlap 400 x 300.
    q.items.push_back(panelItem("p1", PanelOrientation::Horizontal, 600, 300, 0, 0, 0));
    q.items.push_back(panelItem("p2", PanelOrientation::Horizontal, 600, 300, 200, 0, 18));
    // p3 x 600..1200 next to p1: its W1 edge meets p1's W2 edge (300 long, 18 thick).
    q.items.push_back(panelItem("p3", PanelOrientation::Horizontal, 600, 300, 600, 0, 0));
    const auto c = detectContacts(q, resolved(q).model);
    ASSERT_EQ(c.size(), 3u);
    EXPECT_EQ(c[0].kind, ContactKind::FaceToFace);
    EXPECT_EQ(c[0].a.item, "p1");
    EXPECT_EQ(c[0].a.face, Face::A);
    EXPECT_EQ(c[0].b.face, Face::B);
    EXPECT_NEAR(c[0].length, 400, 1e-9);
    EXPECT_NEAR(c[0].width, 300, 1e-9);
    EXPECT_EQ(c[1].kind, ContactKind::EdgeToEdge);
    EXPECT_EQ(c[1].a.face, Face::W2);
    EXPECT_EQ(c[1].b.item, "p3");
    EXPECT_EQ(c[1].b.face, Face::W1);
    EXPECT_NEAR(c[1].length, 300, 1e-9);
    EXPECT_NEAR(c[1].width, 18, 1e-9);
    // p2 (x 200..800, z 18..36) lies on p3 (x 600..1200, z 0..18) too: 200 x 300.
    EXPECT_EQ(c[2].kind, ContactKind::FaceToFace);
    EXPECT_NEAR(c[2].length * c[2].width, 200.0 * 300.0, 1e-6);
    // Filter: only contacts with both parts among the items.
    EXPECT_EQ(detectContacts(q, resolved(q).model, {0.5, {"p1", "p3"}}).size(), 1u);
}

TEST(JointCommands, AutoConnectConfirmatAndUndo) {
    Document doc(sideAndTop());
    ASSERT_TRUE(doc.execute(commands::autoConnect({}, ConnectorSettings{})).ok());
    const Joint* j = onlyJoint(doc.project());
    ASSERT_NE(j, nullptr);
    EXPECT_EQ(j->id, "joint.1");
    const Resolved r = resolved(doc.project());
    EXPECT_FALSE(hasDiagnostic(r, "project.joint.no_contact"));
    const domain::Part* top = findPart(r, "top/panel");
    const domain::Part* side = findPart(r, "side/panel");
    // Rule: 560 mm -> 3 confirmats at 50 / 280 / 510 mm along y, centred in the side (x = 9).
    // Top: 7 mm through holes entered from face A (z = 738); side: 5 mm pilots 50 - 18 + 5 = 37 deep.
    ASSERT_EQ(holesOf(*top).size(), 3u);
    ASSERT_EQ(holesOf(*side).size(), 3u);
    for (const auto* h : holesOf(*top)) {
        EXPECT_EQ(h->face, Face::A);
        EXPECT_TRUE(h->through);
        EXPECT_DOUBLE_EQ(h->diameter, 7);
    }
    for (const auto* h : holesOf(*side)) {
        EXPECT_EQ(h->face, Face::W2);
        EXPECT_DOUBLE_EQ(h->depth, 37);
        EXPECT_DOUBLE_EQ(h->diameter, 5);
    }
    EXPECT_EQ(centres(*top), (std::set{mm(9, 50, 738), mm(9, 280, 738), mm(9, 510, 738)}));
    EXPECT_EQ(centres(*side), (std::set{mm(9, 50, 720), mm(9, 280, 720), mm(9, 510, 720)}));
    const auto& hw = r.model.assemblies[0].hardware; // instance in the assembly of a (side)
    ASSERT_EQ(hw.size(), 1u);
    EXPECT_EQ(hw[0].id.str(), "joint.1");
    EXPECT_EQ(hw[0].quantity, 3);
    EXPECT_EQ(hw[0].definition.str(), "hw.confirmat_7x50");
    // Setting dowels on the same ends replaces the joint (keeps its id).
    Joint dowels = *j;
    dowels.id.clear();
    dowels.connector.type = ConnectorType::Dowel;
    ASSERT_TRUE(doc.execute(commands::setJoint(dowels)).ok());
    ASSERT_NE(onlyJoint(doc.project()), nullptr);
    EXPECT_EQ(onlyJoint(doc.project())->connector.type, ConnectorType::Dowel);
    ASSERT_TRUE(doc.undo().ok());
    ASSERT_TRUE(doc.undo().ok());
    EXPECT_TRUE(doc.project().joints.empty());
    EXPECT_FALSE(doc.execute(commands::removeJoint("joint.1")).ok());
    // Nothing that can take a face screw-only connector in a butt joint? Screws are fine; dowels
    // between panels that do not touch fail.
    Project apart = sideAndTop();
    apart.items[1] = panelItem("top", PanelOrientation::Horizontal, 800, 560, 0, 0, 800);
    Document d2(apart);
    EXPECT_FALSE(d2.execute(commands::autoConnect({}, ConnectorSettings{})).ok());
}

TEST(JointCommands, RegenerationAfterMoveAndLostContact) {
    Document doc(sideAndTop());
    ASSERT_TRUE(doc.execute(commands::autoConnect({"side", "top"}, ConnectorSettings{})).ok());
    // Top moved 100 mm back (y 100..660): contact y 100..560 = 460 mm -> 3 confirmats at
    // 50 / 230 / 410 from y = 100 -> y = 150 / 330 / 510.
    ASSERT_TRUE(doc.execute(commands::setPlacement("top", geometry::Transform::translation({0, 100, 0}))).ok());
    Resolved r = resolved(doc.project());
    EXPECT_EQ(centres(*findPart(r, "side/panel")), (std::set{mm(9, 150, 720), mm(9, 330, 720), mm(9, 510, 720)}));
    // centres() is in the ASSEMBLY frame: the top's assembly is shifted by +100 in y.
    EXPECT_EQ(centres(*findPart(r, "top/panel")), (std::set{mm(9, 50, 738), mm(9, 230, 738), mm(9, 410, 738)}));
    // Hardware position is in the side's assembly frame (identity placement).
    EXPECT_NEAR(r.model.assemblies[0].hardware[0].position.z, 720, 1e-9);
    // Lifted 10 mm: no contact -> warning, joint kept, nothing generated.
    ASSERT_TRUE(doc.execute(commands::setPlacement("top", geometry::Transform::translation({0, 0, 10}))).ok());
    r = resolved(doc.project());
    ASSERT_TRUE(hasDiagnostic(r, "project.joint.no_contact"));
    for (const auto& d : r.diagnostics)
        if (d.code == "project.joint.no_contact") {
            EXPECT_EQ(d.entityId, "joint.1");
            EXPECT_NE(d.message.find("10 mm apart"), std::string::npos) << d.message;
        }
    EXPECT_EQ(doc.project().joints.size(), 1u);
    EXPECT_TRUE(holesOf(*findPart(r, "side/panel")).empty());
    EXPECT_TRUE(r.model.assemblies[0].hardware.empty());
    // Removing the top item: missing-part warning, joint still kept.
    ASSERT_TRUE(doc.execute(commands::removeItem("top")).ok());
    EXPECT_TRUE(hasDiagnostic(resolved(doc.project()), "project.joint.missing_part"));
}

TEST(JointConnectors, CamLockShelfPinsScrewsAndEdgeDowels) {
    // Cam lock on the side/top butt joint: 3 anchors in the top, bolt hole + housing per cam in the side.
    Project p = sideAndTop();
    ConnectorSettings cam;
    cam.type = ConnectorType::CamLock;
    Document doc(p);
    ASSERT_TRUE(doc.execute(commands::autoConnect({}, cam)).ok());
    Resolved r = resolved(doc.project());
    EXPECT_EQ(holesOf(*findPart(r, "top/panel")).size(), 3u);
    EXPECT_EQ(holesOf(*findPart(r, "side/panel")).size(), 6u);
    EXPECT_EQ(r.model.assemblies[0].hardware[0].definition.str(), "hw.cam_15");

    // Shelf x 18..782, z 300..318 against the side's inner face (x = 18): two pins 50 mm from
    // the ends (y = 50, 510), hole centre 5 / 2 below the shelf underside: z = 297.5, x = 18.
    Project s = newProject(meta());
    s.items.push_back(panelItem("side", PanelOrientation::VerticalSide, 720, 560, 0, 0, 0));
    s.items.push_back(panelItem("shelf", PanelOrientation::Horizontal, 764, 560, 18, 0, 300));
    ConnectorSettings pins;
    pins.type = ConnectorType::ShelfPin;
    Document sd(s);
    ASSERT_TRUE(sd.execute(commands::autoConnect({}, pins)).ok());
    r = resolved(sd.project());
    EXPECT_EQ(centres(*findPart(r, "side/panel")), (std::set{mm(18, 50, 297.5), mm(18, 510, 297.5)}));
    EXPECT_TRUE(holesOf(*findPart(r, "shelf/panel")).empty());

    // Face screws: overlap x 200..600 (400 -> 2 screws 50 from the ends: x = 250, 550) at y = 150.
    // Through 4.5 from p1's face B; pilot 2.5 x (30 - 18 + 2 = 14) in p2's face B.
    Project f = newProject(meta());
    f.items.push_back(panelItem("p1", PanelOrientation::Horizontal, 600, 300, 0, 0, 0));
    f.items.push_back(panelItem("p2", PanelOrientation::Horizontal, 600, 300, 200, 0, 18));
    ConnectorSettings screws;
    screws.type = ConnectorType::Screw;
    Document fd(f);
    ASSERT_TRUE(fd.execute(commands::autoConnect({}, screws)).ok());
    EXPECT_NE(std::find_if(fd.project().libraries.hardware.begin(), fd.project().libraries.hardware.end(),
                           [](const auto& h) { return h.id.str() == kGenericScrewId; }),
              fd.project().libraries.hardware.end()); // generic screw added to the library
    r = resolved(fd.project());
    EXPECT_EQ(centres(*findPart(r, "p1/panel")), (std::set{mm(250, 150, 0), mm(550, 150, 0)}));
    EXPECT_EQ(centres(*findPart(r, "p2/panel")), (std::set{mm(250, 150, 18), mm(550, 150, 18)}));
    for (const auto* h : holesOf(*findPart(r, "p2/panel"))) EXPECT_DOUBLE_EQ(h->depth, 14);

    // Edge dowels: p1 W2 (x = 600) to p3 W1, 300 long -> y = 50, 250, centred at z = 9.
    Project e = newProject(meta());
    e.items.push_back(panelItem("p1", PanelOrientation::Horizontal, 600, 300, 0, 0, 0));
    e.items.push_back(panelItem("p3", PanelOrientation::Horizontal, 600, 300, 600, 0, 0));
    ConnectorSettings dowels;
    dowels.type = ConnectorType::Dowel;
    dowels.glue = true;
    Document ed(e);
    ASSERT_TRUE(ed.execute(commands::autoConnect({}, dowels)).ok());
    r = resolved(ed.project());
    EXPECT_EQ(centres(*findPart(r, "p1/panel")), (std::set{mm(600, 50, 9), mm(600, 250, 9)}));
    EXPECT_EQ(centres(*findPart(r, "p3/panel")), (std::set{mm(600, 50, 9), mm(600, 250, 9)}));
    EXPECT_NE(r.model.assemblies[0].hardware[0].note.find("glued"), std::string::npos);
    // Confirmats are not available edge to edge.
    EXPECT_FALSE(ed.execute(commands::autoConnect({}, ConnectorSettings{})).ok());
}

TEST(JointCodec, RoundTripAndOldFilesUnchanged) {
    Project p = sideAndTop();
    EXPECT_FALSE(projectToJson(p).contains("joints")); // no joints -> no key
    Joint j;
    j.id = "joint.7";
    j.a = {"side", "side/panel", Face::W2};
    j.b = {"top", "top/panel", Face::B};
    j.connector.type = ConnectorType::CamLock;
    j.connector.count = 4;
    j.connector.edgeOffset = 60;
    j.connector.positions = {70, 300};
    j.connector.camFace = Face::A;
    j.connector.hardwareId = "hw.cam_15";
    j.tolerance = 1.5;
    Joint plain = j;
    plain.id = "joint.8";
    plain.b = {"top", "top/panel", Face::A};
    plain.connector = ConnectorSettings{};
    plain.tolerance = kDefaultContactTolerance;
    p.joints = {j, plain};
    const auto json = projectToJson(p);
    EXPECT_FALSE(json["joints"][1]["connector"].contains("count")); // defaults not written
    EXPECT_FALSE(json["joints"][1].contains("tolerance"));
    EXPECT_EQ(json["joints"][0]["a"]["face"], "w2");
    auto back = projectFromJson(json);
    ASSERT_TRUE(back.ok()) << back.error().message;
    EXPECT_EQ(back.value().joints, p.joints);
    EXPECT_EQ(projectToJson(back.value()).dump(), json.dump());
    // Strict: unknown token, duplicate id.
    auto bad = json;
    bad["joints"][0]["connector"]["type"] = "Nails";
    auto r = projectFromJson(bad, "/payload");
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.error().message.find("/payload/joints/0/connector/type"), std::string::npos) << r.error().message;
    bad = json;
    bad["joints"][1]["id"] = "joint.7";
    EXPECT_FALSE(projectFromJson(bad).ok());
}

} // namespace fos::project::test
