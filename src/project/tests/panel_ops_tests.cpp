// SPDX-License-Identifier: AGPL-3.0-only
// Per-panel properties and user machining operations (panel_ops.hpp).
#include "fos/project/codec.hpp"
#include "fos/project/panel_ops.hpp"
#include "test_support.hpp"

#include <cmath>
#include <limits>

using namespace fos;
using namespace fos::project;
using domain::Face;

namespace {

/// Free panel 600 x 300 of particleboard 18 (makePanel defaults), item id `id`, part "<id>/panel".
Item panelItem(const std::string& id, double length = 600, double width = 300) {
    PanelItem p;
    p.id = domain::AssemblyId(id);
    p.placement = geometry::Transform::identity();
    p.panel = furniture::makePanel(domain::PartId(id + "/panel"), "Panel " + id, domain::MaterialId(defaults::kParticleboard18));
    EXPECT_TRUE(p.panel.parameters.setValue(furniture::panel_param::kLength, length).ok());
    EXPECT_TRUE(p.panel.parameters.setValue(furniture::panel_param::kWidth, width).ok());
    Item item;
    item.definition = std::move(p);
    return item;
}

Project projectWith(std::vector<Item> items) {
    Project p = newProject(test::meta());
    p.items = std::move(items);
    return p;
}

PanelOperation op(std::string id, PanelOperationShape shape, std::string note = {}) {
    return PanelOperation{std::move(id), std::move(shape), std::move(note)};
}

HoleRow row(double u, double v, int count, FaceAxis axis = FaceAxis::U) {
    HoleRow r;
    r.face = Face::A;
    r.u = u;
    r.v = v;
    r.axis = axis;
    r.pitch = 32;
    r.count = count;
    r.diameter = 5;
    r.depth = 13;
    return r;
}

const domain::Hole& holeOf(const domain::Operation& o) { return std::get<domain::Hole>(o.shape); }
const domain::Groove& grooveOf(const domain::Operation& o) { return std::get<domain::Groove>(o.shape); }

bool hasCode(const core::Diagnostics& d, const std::string& code) {
    for (const auto& x : d)
        if (x.code == code) return true;
    return false;
}

} // namespace

TEST(PanelOps, FaceExtents) {
    EXPECT_EQ(panelFaceExtent(Face::A, 600, 300, 18), (geometry::Vec2{600, 300}));
    EXPECT_EQ(panelFaceExtent(Face::L2, 600, 300, 18), (geometry::Vec2{600, 18}));
    EXPECT_EQ(panelFaceExtent(Face::W1, 600, 300, 18), (geometry::Vec2{300, 18}));
}

// Row (37, 37) along U, pitch 32, 3 holes -> u = 37, 69, 101. Full-length groove on B measured 20
// from the far edge -> v = 300 - 20 = 280, u 0..600. Partial groove along V at u = 50 from v 10 to 100.
// Pocket (100, 50) 200 x 80 -> CCW rectangle. Edge groove on L1 at v = 9 runs u 0..600 (extent L x T).
TEST(PanelOps, ExpandProducesDomainOperations) {
    PanelGroove far;
    far.face = Face::B;
    far.offset = 20;
    far.fromFarEdge = true;
    PanelGroove part;
    part.face = Face::A;
    part.axis = FaceAxis::V;
    part.offset = 50;
    part.fullLength = false;
    part.start = 10;
    part.end = 100;
    PanelGroove edge;
    edge.face = Face::L1;
    edge.offset = 9;
    edge.width = 4;
    edge.depth = 10;
    RectPocket pocket;
    pocket.u = 100;
    pocket.v = 50;
    pocket.sizeU = 200;
    pocket.sizeV = 80;
    pocket.cornerRadius = 6;
    const std::vector<PanelOperation> ops = {op("r1", row(37, 37, 3), "line boring"), op("g1", far), op("g2", part),
                                             op("g3", edge), op("k1", pocket)};
    auto r = expandPanelOperations(ops, domain::PartId("p1/panel"), 600, 300, 18);
    ASSERT_TRUE(r) << r.error().message;
    const auto& out = r.value();
    ASSERT_EQ(out.size(), 7u);
    EXPECT_EQ(out[0].id.str(), "p1/panel/op.user.r1.1");
    EXPECT_EQ(out[2].id.str(), "p1/panel/op.user.r1.3");
    EXPECT_EQ(out[0].source, "user");
    EXPECT_EQ(out[0].note, "line boring");
    EXPECT_DOUBLE_EQ(holeOf(out[0]).u, 37);
    EXPECT_DOUBLE_EQ(holeOf(out[1]).u, 69);
    EXPECT_DOUBLE_EQ(holeOf(out[2]).u, 101);
    EXPECT_DOUBLE_EQ(holeOf(out[2]).v, 37);
    EXPECT_DOUBLE_EQ(holeOf(out[2]).depth, 13);
    const auto& g1 = grooveOf(out[3]);
    EXPECT_EQ(g1.face, Face::B);
    EXPECT_EQ((std::array<double, 4>{g1.u1, g1.v1, g1.u2, g1.v2}), (std::array<double, 4>{0, 280, 600, 280}));
    const auto& g2 = grooveOf(out[4]);
    EXPECT_EQ((std::array<double, 4>{g2.u1, g2.v1, g2.u2, g2.v2}), (std::array<double, 4>{50, 10, 50, 100}));
    const auto& g3 = grooveOf(out[5]);
    EXPECT_EQ((std::array<double, 4>{g3.u1, g3.v1, g3.u2, g3.v2}), (std::array<double, 4>{0, 9, 600, 9}));
    const auto& k = std::get<domain::Pocket>(out[6].shape);
    const std::vector<geometry::Vec2> expected = {{100, 50}, {300, 50}, {300, 130}, {100, 130}};
    EXPECT_EQ(k.contour, expected);
    EXPECT_DOUBLE_EQ(k.cornerRadius, 6);
    EXPECT_DOUBLE_EQ(k.depth, 5);
    EXPECT_EQ(out[6].id.str(), "p1/panel/op.user.k1");
}

TEST(PanelOps, StructuralChecksNameTheOperation) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    auto fails = [](std::vector<PanelOperation> ops, const std::string& part) {
        auto r = checkPanelOperations(ops);
        ASSERT_FALSE(r);
        EXPECT_NE(r.error().message.find(part), std::string::npos) << r.error().message;
    };
    fails({op("", domain::Hole{})}, "position 1 has an empty id");
    domain::Hole h{Face::A, 50, 50, 5, 10, false};
    fails({op("a", h), op("a", h)}, "share the id \"a\"");
    fails({op("r", row(37, 37, 0))}, "count must be 1..1000 (got 0)");
    auto badPitch = row(37, 37, 2);
    badPitch.pitch = 0;
    fails({op("r", badPitch)}, "pitch must be > 0");
    fails({op("h", domain::Hole{Face::A, nan, 50, 5, 10, false})}, "non-finite");
    fails({op("h", domain::Hole{Face::A, 50, 50, 5, 0, false})}, "hole depth must be > 0 mm");
    EXPECT_TRUE(checkPanelOperations({op("h", domain::Hole{Face::A, 50, 50, 5, 0, true})})); // through: depth ignored
    PanelGroove g;
    g.fullLength = false;
    g.start = g.end = 40;
    fails({op("g", g)}, "\"g\": groove start and end are both 40 mm");
    RectPocket k;
    k.sizeU = 40;
    k.sizeV = 20;
    k.cornerRadius = 11; // > 20 / 2
    fails({op("k", k)}, "corner radius 11 mm");
}

// Length mirror (x -> 600 - x): hole (100, 50) -> (500, 50); row 37/69/101 -> first = 600 - 101 = 499;
// W1 hole -> W2 with the same (u, v); partial groove 10..100 along U -> 500..590; pocket u 100 + 200
// -> 600 - 300 = 300. Width mirror (y -> 300 - y): near-edge groove becomes far-edge; L1 -> L2;
// hole v 50 -> 250; pocket v 50 + 80 -> 300 - 130 = 170. Mirroring twice restores the input.
TEST(PanelOps, MirrorAcrossCentre) {
    PanelGroove g;
    g.face = Face::A;
    g.fullLength = false;
    g.start = 10;
    g.end = 100;
    g.offset = 20;
    RectPocket k;
    k.u = 100;
    k.v = 50;
    k.sizeU = 200;
    k.sizeV = 80;
    const std::vector<PanelOperation> ops = {op("h", domain::Hole{Face::A, 100, 50, 5, 10, false}), op("r", row(37, 37, 3)),
                                             op("w", domain::Hole{Face::W1, 150, 9, 8, 30, false}),
                                             op("l", domain::Hole{Face::L1, 200, 9, 8, 30, false}), op("g", g), op("k", k)};
    const auto m = mirrorPanelOperations(ops, MirrorPlane::Length, 600, 300, 18);
    EXPECT_DOUBLE_EQ(std::get<domain::Hole>(m[0].shape).u, 500);
    EXPECT_DOUBLE_EQ(std::get<domain::Hole>(m[0].shape).v, 50);
    EXPECT_DOUBLE_EQ(std::get<HoleRow>(m[1].shape).u, 499);
    EXPECT_EQ(std::get<domain::Hole>(m[2].shape).face, Face::W2);
    EXPECT_DOUBLE_EQ(std::get<domain::Hole>(m[2].shape).u, 150);
    EXPECT_EQ(std::get<domain::Hole>(m[3].shape).face, Face::L1);
    EXPECT_DOUBLE_EQ(std::get<domain::Hole>(m[3].shape).u, 400);
    EXPECT_DOUBLE_EQ(std::get<PanelGroove>(m[4].shape).start, 500);
    EXPECT_DOUBLE_EQ(std::get<PanelGroove>(m[4].shape).end, 590);
    EXPECT_FALSE(std::get<PanelGroove>(m[4].shape).fromFarEdge);
    EXPECT_DOUBLE_EQ(std::get<RectPocket>(m[5].shape).u, 300);
    EXPECT_EQ(mirrorPanelOperations(m, MirrorPlane::Length, 600, 300, 18), ops);

    const auto w = mirrorPanelOperations(ops, MirrorPlane::Width, 600, 300, 18);
    EXPECT_DOUBLE_EQ(std::get<domain::Hole>(w[0].shape).v, 250);
    EXPECT_DOUBLE_EQ(std::get<HoleRow>(w[1].shape).v, 263);           // 300 - 37
    EXPECT_DOUBLE_EQ(std::get<domain::Hole>(w[2].shape).u, 150);      // W1 face: u = y -> 300 - 150
    EXPECT_EQ(std::get<domain::Hole>(w[3].shape).face, Face::L2);
    EXPECT_TRUE(std::get<PanelGroove>(w[4].shape).fromFarEdge);
    EXPECT_DOUBLE_EQ(std::get<PanelGroove>(w[4].shape).start, 10);    // along U: unchanged
    EXPECT_DOUBLE_EQ(std::get<RectPocket>(w[5].shape).v, 170);
    EXPECT_EQ(mirrorPanelOperations(w, MirrorPlane::Width, 600, 300, 18), ops);

    // A row running along V across the width plane: v 37, 69, 101 -> first = 300 - 101 = 199.
    const auto v = mirrorPanelOperations({op("rv", row(37, 37, 3, FaceAxis::V))}, MirrorPlane::Width, 600, 300, 18);
    EXPECT_DOUBLE_EQ(std::get<HoleRow>(v[0].shape).v, 199);
}

TEST(PanelOps, NextIdSkipsUsedIds) {
    EXPECT_EQ(nextPanelOperationId({}), "u1");
    EXPECT_EQ(nextPanelOperationId({op("u1", domain::Hole{}), op("u3", domain::Hole{})}), "u2");
}

TEST(PanelOps, ResolveAppliesGrainAndOperations) {
    Item item = panelItem("p1");
    item.panel()->grain = domain::GrainDirection::AlongWidth;
    PanelGroove g; // B, full length, 20 from the near edge
    item.panel()->operations = {op("r1", row(37, 37, 2)), op("g1", g)};
    const Project p = projectWith({item});
    const Resolved r = test::resolved(p);
    const domain::Part* part = test::findPart(r, "p1/panel");
    ASSERT_NE(part, nullptr);
    EXPECT_EQ(part->grain, domain::GrainDirection::AlongWidth);
    ASSERT_EQ(part->operations.size(), 3u);
    EXPECT_EQ(part->operations[1].id.str(), "p1/panel/op.user.r1.2");
    EXPECT_DOUBLE_EQ(grooveOf(part->operations[2]).u2, 600); // follows the panel length

    // Without user data the grain is automatic: pb18 has no grain -> None.
    const Resolved plain = test::resolved(projectWith({panelItem("p2")}));
    EXPECT_EQ(test::findPart(plain, "p2/panel")->grain, domain::GrainDirection::None);
}

TEST(PanelOps, DiagnosticsComeFromMachiningValidation) {
    const Project p = projectWith({panelItem("p1")});
    PanelGroove deep;
    deep.depth = 18; // = thickness: cuts the panel apart
    auto d = panelOperationDiagnostics(
        p, "p1",
        {op("out", domain::Hole{Face::A, 650, 50, 5, 10, false}), op("g", deep),
         op("a", domain::Hole{Face::A, 100, 100, 8, 10, false}), op("b", domain::Hole{Face::A, 104, 100, 8, 10, false})});
    ASSERT_TRUE(d) << d.error().message;
    EXPECT_TRUE(hasCode(d.value(), "machining.hole.out_of_bounds"));
    EXPECT_TRUE(hasCode(d.value(), "machining.groove.too_deep"));
    EXPECT_TRUE(hasCode(d.value(), "machining.hole.collision"));
    auto ok = panelOperationDiagnostics(p, "p1", {op("r", row(37, 37, 5))});
    ASSERT_TRUE(ok);
    EXPECT_TRUE(ok.value().empty());
    EXPECT_FALSE(panelOperationDiagnostics(p, "nope", {}));
}

TEST(PanelOps, CodecWritesKeysOnlyWhenSetAndRoundTrips) {
    Item item = panelItem("p1");
    const formats::Json plain = toJson(item);
    EXPECT_FALSE(plain.contains("grain"));
    EXPECT_FALSE(plain.contains("userOperations"));

    item.panel()->grain = domain::GrainDirection::AlongLength;
    PanelGroove g;
    g.fullLength = false;
    g.start = 5;
    g.end = 50;
    RectPocket k;
    k.through = true;
    k.cornerRadius = 4;
    item.panel()->operations = {op("h", domain::Hole{Face::W2, 150, 9, 8, 30, false}, "dowel"), op("r", row(37, 37, 4)),
                                op("g", g), op("k", k)};
    const formats::Json j = toJson(item);
    EXPECT_EQ(j["grain"], "along_length");
    ASSERT_EQ(j["userOperations"].size(), 4u);
    EXPECT_EQ(j["userOperations"][1]["type"], "hole_row");
    EXPECT_EQ(j["userOperations"][0]["note"], "dowel");
    EXPECT_FALSE(j["userOperations"][1].contains("note"));
    auto back = itemFromJson(j, "items[0]");
    ASSERT_TRUE(back) << back.error().message;
    EXPECT_EQ(back.value().panel()->grain, item.panel()->grain);
    EXPECT_EQ(back.value().panel()->operations, item.panel()->operations);
    EXPECT_EQ(toJson(back.value()), j);

    formats::Json bad = j;
    bad["userOperations"][1]["count"] = 0;
    auto e = itemFromJson(bad, "items[0]");
    ASSERT_FALSE(e);
    EXPECT_NE(e.error().message.find("items[0]/userOperations[1]/count"), std::string::npos) << e.error().message;
    bad = j;
    bad["userOperations"][2]["type"] = "dovetail";
    EXPECT_FALSE(itemFromJson(bad, "items[0]"));
    bad = j;
    bad["userOperations"][3]["id"] = "h"; // duplicate id
    e = itemFromJson(bad, "items[0]");
    ASSERT_FALSE(e);
    EXPECT_NE(e.error().message.find("share the id \"h\""), std::string::npos) << e.error().message;
}

TEST(PanelOps, PropertiesCommandIsUndoable) {
    Document doc(projectWith({panelItem("p1")}));
    PanelProperties props = panelProperties(*doc.project().findItem("p1")->panel());
    props.name = "Shelf";
    props.role = domain::PartRole::Shelf;
    props.material = domain::MaterialId(defaults::kMdf18);
    props.edges[static_cast<std::size_t>(domain::EdgeSide::L1)] = domain::EdgeBandId(defaults::kAbs2);
    props.grain = domain::GrainDirection::AlongWidth;
    ASSERT_TRUE(doc.execute(commands::setPanelProperties("p1", props)));
    auto r = doc.resolve();
    ASSERT_TRUE(r);
    const domain::Part* part = test::findPart(r.value(), "p1/panel");
    EXPECT_EQ(part->name, "Shelf");
    EXPECT_EQ(part->role, domain::PartRole::Shelf);
    EXPECT_EQ(part->material.str(), defaults::kMdf18);
    EXPECT_EQ(part->edge(domain::EdgeSide::L1)->str(), defaults::kAbs2);
    EXPECT_EQ(part->grain, domain::GrainDirection::AlongWidth);
    ASSERT_TRUE(doc.undo());
    EXPECT_EQ(doc.project().findItem("p1")->panel()->panel.name, "Panel p1");
    EXPECT_FALSE(doc.project().findItem("p1")->panel()->grain.has_value());

    props.material = domain::MaterialId("mat.nope");
    auto e = doc.execute(commands::setPanelProperties("p1", props));
    ASSERT_FALSE(e);
    EXPECT_NE(e.error().message.find("Material \"mat.nope\""), std::string::npos);
    props.material = domain::MaterialId(defaults::kMdf18);
    props.edges[static_cast<std::size_t>(domain::EdgeSide::W2)] = domain::EdgeBandId("eb.nope");
    e = doc.execute(commands::setPanelProperties("p1", props));
    ASSERT_FALSE(e);
    EXPECT_NE(e.error().message.find("of edge W2"), std::string::npos) << e.error().message;
}

TEST(PanelOps, OperationCommandsCopyAndMirror) {
    Document doc(projectWith({panelItem("p1"), panelItem("p2"), panelItem("p3"), panelItem("small", 500, 300)}));
    ASSERT_TRUE(doc.execute(commands::setPanelOperations("p1", {op("u1", row(37, 37, 3))})));
    ASSERT_TRUE(doc.execute(commands::setPanelOperations("p3", {op("u1", domain::Hole{Face::B, 300, 150, 8, 10, false})})));
    EXPECT_FALSE(doc.execute(commands::setPanelOperations("p1", {op("x", row(37, 37, 0))})));

    ASSERT_TRUE(doc.execute(commands::copyPanelOperations("p1", {"p3", "p2"}, CopyMode::Append)));
    const auto& p3 = doc.project().findItem("p3")->panel()->operations;
    ASSERT_EQ(p3.size(), 2u);
    EXPECT_EQ(p3[1].id, "u2"); // "u1" was taken
    EXPECT_EQ(p3[1].shape, PanelOperationShape(row(37, 37, 3)));
    EXPECT_EQ(doc.project().findItem("p2")->panel()->operations.size(), 1u);
    ASSERT_TRUE(doc.undo());
    EXPECT_TRUE(doc.project().findItem("p2")->panel()->operations.empty()); // one step for all targets

    ASSERT_TRUE(doc.execute(commands::copyPanelOperations("p1", {"p3"}, CopyMode::Replace)));
    EXPECT_EQ(doc.project().findItem("p3")->panel()->operations, doc.project().findItem("p1")->panel()->operations);

    auto e = doc.execute(commands::copyPanelOperations("p1", {"small"}, CopyMode::Replace));
    ASSERT_FALSE(e);
    EXPECT_NE(e.error().message.find("is 500 x 300 x 18 mm but the source panel is 600 x 300 x 18 mm"), std::string::npos)
        << e.error().message;
    EXPECT_FALSE(doc.execute(commands::copyPanelOperations("p1", {"p1"}, CopyMode::Replace)));

    ASSERT_TRUE(doc.execute(commands::mirrorPanelOperations("p1", MirrorPlane::Length)));
    EXPECT_DOUBLE_EQ(std::get<HoleRow>(doc.project().findItem("p1")->panel()->operations[0].shape).u, 499);
    ASSERT_TRUE(doc.undo());
    EXPECT_DOUBLE_EQ(std::get<HoleRow>(doc.project().findItem("p1")->panel()->operations[0].shape).u, 37);
}
