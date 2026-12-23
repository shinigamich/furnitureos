// SPDX-License-Identifier: AGPL-3.0-only
// StockState::SawBlank: rectangular parts machined before pre-milling and edge banding. Every
// expected number is worked out by hand from the finished size and the band, not from setup.cpp.
#include "cam_test_fixtures.hpp"

#include "fos/cam/generate.hpp"
#include "fos/cam/generic_iso.hpp"
#include "fos/cam/pocket.hpp"
#include "fos/cam/simulate.hpp"

#include <gtest/gtest.h>

using namespace fos;
using namespace fos::cam;
using domain::EdgeSide;
using domain::Face;

namespace {

const domain::EdgeBandId kBand{"band"};

domain::Model bandModel(double thickness, double allowance = 0) {
    domain::Model m;
    domain::EdgeBand b;
    b.id = kBand;
    b.thickness = thickness;
    b.preMillAllowance = allowance;
    m.edgeBands.push_back(b);
    return m;
}

domain::Part banded(std::initializer_list<EdgeSide> sides) { // 600 x 400 x 18
    auto p = test::panel();
    for (EdgeSide s : sides) p.edge(s) = kBand;
    return p;
}
domain::Part bandedAll() { return banded({EdgeSide::L1, EdgeSide::L2, EdgeSide::W1, EdgeSide::W2}); }

Setup blankSetup(const domain::Model& m, Face face = Face::A) {
    cam::Setup s{face, {20, 20, 0}};
    s.stockState = StockState::SawBlank;
    s.model = &m;
    return s;
}

void expectStock(const domain::Part& p, const Setup& s, double length, double width) {
    auto f = makeSetupFrame(p, s);
    ASSERT_TRUE(f) << f.error().message;
    EXPECT_NEAR(f.value().stock.min.x, 20, 1e-9);
    EXPECT_NEAR(f.value().stock.min.y, 20, 1e-9);
    EXPECT_NEAR(f.value().stock.max.x, 20 + length, 1e-9);
    EXPECT_NEAR(f.value().stock.max.y, 20 + width, 1e-9);
    EXPECT_NEAR(f.value().stock.max.z, 18, 1e-9);
}

/// Generates, simulates (no error allowed) and returns the XY of the deepest feed move of `id`.
geometry::Vec2 drilledAt(const domain::Part& p, const Setup& s, const std::string& id) {
    auto g = generateProgram(p, s, test::testProfile(), test::testTools());
    EXPECT_TRUE(g) << (g ? "" : g.error().message);
    if (!g) return {};
    const auto sim = simulate(g.value().program, p, s, test::testProfile(), test::testTools());
    EXPECT_FALSE(sim.hasErrors()) << sim.diagnostics.front().message;
    for (const auto& m : g.value().program.motions)
        if (m.kind == MotionKind::Linear && m.source.str() == id) return {m.target.x, m.target.y};
    ADD_FAILURE() << "no feed move for " << id;
    return {};
}

int count(const core::Diagnostics& ds, const std::string& code) {
    int n = 0;
    for (const auto& d : ds) n += d.code == code;
    return n;
}

} // namespace

TEST(CamSawBlank, TwoMillimetreBandAllRoundFaceA) {
    const auto m = bandModel(2);
    auto p = bandedAll();
    p.operations.push_back(test::op("h", domain::Hole{Face::A, 50, 50, 8, 10, false}));
    expectStock(p, blankSetup(m), 596, 396); // 600 - 2 - 2, 400 - 2 - 2
    // The blank lacks the 2 mm band on W1 and L1: 50 - 2 = 48 from both blank edges.
    const auto at = drilledAt(p, blankSetup(m), "h");
    EXPECT_NEAR(at.x, 20 + 48, 1e-9);
    EXPECT_NEAR(at.y, 20 + 48, 1e-9);
    // The finished panel stays the default: 50 from the finished corner.
    const auto fin = drilledAt(p, {Face::A, {20, 20, 0}}, "h");
    EXPECT_NEAR(fin.x, 70, 1e-9);
    EXPECT_NEAR(fin.y, 70, 1e-9);
}

TEST(CamSawBlank, FaceBUsesTheInsetOfL2InY) {
    auto p = bandedAll();
    p.operations.push_back(test::op("h", domain::Hole{Face::B, 50, 50, 8, 10, false}));
    const auto m = bandModel(2);
    // Turned over about the length axis: L2 at minimum Y. The hole is 400 - 50 = 350 from the
    // finished L2 edge and 350 - 2 = 348 from the blank edge.
    auto at = drilledAt(p, blankSetup(m, Face::B), "h");
    EXPECT_NEAR(at.x, 68, 1e-9);
    EXPECT_NEAR(at.y, 20 + 348, 1e-9);

    // Only L1 banded: L2 is raw, so nothing shifts in Y with face B up.
    p.edges = {};
    p.edge(EdgeSide::L1) = kBand;
    expectStock(p, blankSetup(m, Face::B), 600, 398);
    at = drilledAt(p, blankSetup(m, Face::B), "h");
    EXPECT_NEAR(at.x, 70, 1e-9);
    EXPECT_NEAR(at.y, 20 + 350, 1e-9);
    // Only L2 banded: 348 again.
    p.edges = {};
    p.edge(EdgeSide::L2) = kBand;
    at = drilledAt(p, blankSetup(m, Face::B), "h");
    EXPECT_NEAR(at.x, 70, 1e-9);
    EXPECT_NEAR(at.y, 20 + 348, 1e-9);
}

TEST(CamSawBlank, OneBandedEdgeShiftsOnlyItsOwnDirection) {
    const auto m = bandModel(2);
    const struct { EdgeSide side; double length, width, x, y; } cases[] = {
        {EdgeSide::L1, 600, 398, 70, 68}, {EdgeSide::L2, 600, 398, 70, 70},
        {EdgeSide::W1, 598, 400, 68, 70}, {EdgeSide::W2, 598, 400, 70, 70}};
    for (const auto& c : cases) {
        auto p = banded({c.side});
        p.operations.push_back(test::op("h", domain::Hole{Face::A, 50, 50, 8, 10, false}));
        expectStock(p, blankSetup(m), c.length, c.width);
        const auto at = drilledAt(p, blankSetup(m), "h");
        EXPECT_NEAR(at.x, c.x, 1e-9) << domain::toString(c.side);
        EXPECT_NEAR(at.y, c.y, 1e-9) << domain::toString(c.side);
    }
}

TEST(CamSawBlank, PreMillingAllowance) {
    auto p = bandedAll();
    p.operations.push_back(test::op("h", domain::Hole{Face::A, 50, 50, 8, 10, false}));
    // Band 2, allowance 0.5: inset 1.5 per edge, blank 597 x 397, hole 48.5 from the blank edges.
    const auto half = bandModel(2, 0.5);
    expectStock(p, blankSetup(half), 597, 397);
    auto at = drilledAt(p, blankSetup(half), "h");
    EXPECT_NEAR(at.x, 68.5, 1e-9);
    EXPECT_NEAR(at.y, 68.5, 1e-9);
    // Band 2, allowance 3: inset -1, the blank overhangs by 1: 602 x 402, hole 51 from its edges.
    const auto over = bandModel(2, 3);
    expectStock(p, blankSetup(over), 602, 402);
    at = drilledAt(p, blankSetup(over), "h");
    EXPECT_NEAR(at.x, 71, 1e-9);
    EXPECT_NEAR(at.y, 71, 1e-9);
}

TEST(CamSawBlank, OpenGrooveEndsStayOpenAtTheBlankEdge) {
    auto p = bandedAll();
    p.operations.push_back(test::op("g", domain::Groove{Face::A, 0, 100, 600, 100, 6, 8}));
    const auto over = bandModel(2, 3); // inset -1, blank x 20 .. 622, finished edges at 21 and 621
    auto frame = makeSetupFrame(p, blankSetup(over));
    ASSERT_TRUE(frame);
    const GrooveTarget t = grooveTarget(p, frame.value(), p.operations[0]);
    EXPECT_TRUE(t.startOpen);
    EXPECT_TRUE(t.endOpen);
    EXPECT_NEAR(t.start.x, 20, 1e-9);
    EXPECT_NEAR(t.end.x, 622, 1e-9);
    EXPECT_NEAR(t.start.y, 121, 1e-9); // 20 + 100 + 1
    // Even without any lead-out the 6 mm tool leaves the stock by its radius: 20 - 3 and 622 + 3.
    CamOptions o;
    o.grooveLeadOut = 0;
    auto g = generateProgram(p, blankSetup(over), test::testProfile(), test::testTools(), o);
    ASSERT_TRUE(g) << g.error().message;
    double x0 = 1e9, x1 = -1e9;
    for (const auto& mo : g.value().program.motions)
        if (mo.kind == MotionKind::Linear) { x0 = std::min(x0, mo.target.x); x1 = std::max(x1, mo.target.x); }
    EXPECT_NEAR(x0, 17, 1e-9);
    EXPECT_NEAR(x1, 625, 1e-9);
    EXPECT_FALSE(simulate(g.value().program, p, blankSetup(over), test::testProfile(), test::testTools()).hasErrors());
    EXPECT_EQ(count(g.value().diagnostics, "cam.blank.band_closes_opening"), 1);

    // Positive inset (band 2, blank x 20 .. 616): the finished edge is outside the blank at 18.
    const auto m = bandModel(2);
    auto gp = generateProgram(p, blankSetup(m), test::testProfile(), test::testTools());
    ASSERT_TRUE(gp) << gp.error().message;
    EXPECT_FALSE(simulate(gp.value().program, p, blankSetup(m), test::testProfile(), test::testTools()).hasErrors());
    EXPECT_EQ(count(gp.value().diagnostics, "cam.groove.rounded_end"), 0);
    EXPECT_EQ(count(gp.value().diagnostics, "cam.blank.band_closes_opening"), 1);
    // The same groove in the finished panel cuts through the bands: no such warning.
    auto gf = generateProgram(p, {Face::A, {20, 20, 0}}, test::testProfile(), test::testTools());
    ASSERT_TRUE(gf);
    EXPECT_EQ(count(gf.value().diagnostics, "cam.blank.band_closes_opening"), 0);
}

TEST(CamSawBlank, OpenPocketSideStaysOpenAtTheBlankEdge) {
    auto p = bandedAll();
    domain::Pocket pk;
    pk.face = Face::A;
    pk.contour = {{0, 100}, {60, 100}, {60, 140}, {0, 140}};
    pk.depth = 5;
    pk.cornerRadius = 6;
    p.operations.push_back(test::op("p", pk));
    const auto over = bandModel(2, 3);
    auto frame = makeSetupFrame(p, blankSetup(over));
    ASSERT_TRUE(frame);
    const PocketTarget t = pocketTarget(p, frame.value(), p.operations[0], 0);
    EXPECT_TRUE(t.open[0]);
    EXPECT_NEAR(t.x0, 20, 1e-9);  // blank edge, not the finished edge at 21
    EXPECT_NEAR(t.x1, 81, 1e-9);  // 21 + 60
    EXPECT_NEAR(t.y0, 121, 1e-9); // 21 + 100
    auto g = generateProgram(p, blankSetup(over), test::testProfile(), test::testTools());
    ASSERT_TRUE(g) << g.error().message;
    EXPECT_FALSE(simulate(g.value().program, p, blankSetup(over), test::testProfile(), test::testTools()).hasErrors());
}

TEST(CamSawBlank, OperationsInTheBandStripAreUnsupported) {
    const auto m = bandModel(2);
    auto p = bandedAll();
    p.operations.push_back(test::op("edge", domain::Hole{Face::A, 5, 50, 8, 10, false}));  // from x 1
    p.operations.push_back(test::op("clear", domain::Hole{Face::A, 6, 90, 8, 10, false})); // from x 2
    auto plan = planSetup(p, blankSetup(m));
    ASSERT_TRUE(plan);
    ASSERT_EQ(plan.value().unsupported.size(), 1u);
    EXPECT_EQ(plan.value().unsupported[0].id.str(), "edge");
    EXPECT_NE(plan.value().unsupported[0].reason.find("reaches 1 mm into the strip of edge W1"), std::string::npos)
        << plan.value().unsupported[0].reason;
    EXPECT_EQ(plan.value().machinableNow.size(), 1u);
    auto finished = planSetup(p, {Face::A, {20, 20, 0}});
    ASSERT_TRUE(finished);
    EXPECT_EQ(finished.value().machinableNow.size(), 2u);
}

TEST(CamSawBlank, SimulatorUsesTheSameStock) {
    const auto m = bandModel(2);
    auto p = bandedAll();
    p.operations.push_back(test::op("h", domain::Hole{Face::A, 50, 50, 8, 10, false}));
    auto g = generateProgram(p, blankSetup(m), test::testProfile(), test::testTools());
    ASSERT_TRUE(g);
    // A program for the blank is 2 mm off on the finished panel: the simulator must see it.
    const auto wrong = simulate(g.value().program, p, {Face::A, {20, 20, 0}}, test::testProfile(), test::testTools());
    EXPECT_EQ(count(wrong.diagnostics, "cam.sim.hole_not_cut"), 1);
    EXPECT_EQ(count(wrong.diagnostics, "cam.sim.gouge"), 1);
}

TEST(CamSawBlank, RefusesWithoutTheBandData) {
    const auto p = bandedAll();
    cam::Setup s{Face::A, {20, 20, 0}};
    s.stockState = StockState::SawBlank;
    auto f = makeSetupFrame(p, s);
    ASSERT_FALSE(f);
    EXPECT_EQ(f.error().code, core::ErrorCode::InvalidArgument);
    EXPECT_NE(f.error().message.find("without the model"), std::string::npos) << f.error().message;
    const domain::Model empty;
    s.model = &empty;
    f = makeSetupFrame(p, s);
    ASSERT_FALSE(f);
    EXPECT_EQ(f.error().code, core::ErrorCode::NotFound);
    EXPECT_NE(f.error().message.find("edge band 'band' on edge L1 is not in the model"), std::string::npos)
        << f.error().message;
    // Raw edges need no model: blank = finished size.
    s.model = nullptr;
    expectStock(test::panel(), s, 600, 400);
    // Bands wider than the part leave nothing to clamp: 3 - 2 - 2 < 0.
    const auto m = bandModel(2);
    auto thin = bandedAll();
    thin.width = 3;
    f = makeSetupFrame(thin, blankSetup(m));
    ASSERT_FALSE(f);
    EXPECT_EQ(f.error().code, core::ErrorCode::ConstraintViolation);
}

TEST(CamSawBlank, RectangleDrawnAsContourAndShapedPart) {
    const auto m = bandModel(2);
    auto p = test::panel();
    domain::PartShape sh;
    sh.outer = domain::finishedContour(p); // segments L1, W2, L2, W1
    sh.outerEdges.resize(4);
    sh.outerEdges[3] = kBand; // W1
    p.shape = sh;
    p.operations.push_back(test::op("h", domain::Hole{Face::A, 50, 50, 8, 10, false}));
    expectStock(p, blankSetup(m), 598, 400);
    const auto at = drilledAt(p, blankSetup(m), "h");
    EXPECT_NEAR(at.x, 68, 1e-9);
    EXPECT_NEAR(at.y, 70, 1e-9);

    // A routed part keeps its own blank rule: 600 + 2 x 10, 400 + 2 x 10, part origin 10 inside.
    p.shape->outer.vertices[2].point = {560, 400};
    p.shape->outer.vertices.insert(p.shape->outer.vertices.begin() + 2, geometry::ContourVertex{{600, 360}, 0});
    p.shape->outerEdges.clear();
    cam::Setup s = blankSetup(m);
    s.blankAllowance = 10;
    expectStock(p, s, 620, 420);
    auto f = makeSetupFrame(p, s);
    ASSERT_TRUE(f);
    EXPECT_EQ(f.value().stockState, StockState::FinishedPanel);
    EXPECT_NEAR(f.value().origin.x, 30, 1e-9);
}

TEST(CamSawBlank, HeaderNamesTheBlank) {
    const auto m = bandModel(2);
    auto p = bandedAll();
    p.operations.push_back(test::op("h", domain::Hole{Face::A, 50, 50, 8, 10, false}));
    const cam::Setup s = blankSetup(m);
    const auto machine = test::testProfile();
    const auto tools = test::testTools();
    auto g = generateProgram(p, s, machine, tools);
    ASSERT_TRUE(g);
    auto out = GenericIsoPostprocessor().generate({g.value().program, p, s, machine, tools});
    ASSERT_TRUE(out) << out.error().message;
    const std::string& t = out.value().text;
    EXPECT_NE(t.find("STOCK: X20.000..616.000 Y20.000..416.000"), std::string::npos) << t;
    EXPECT_NE(t.find("SAW BLANK 596 x 396 MM BEFORE PRE-MILLING AND EDGE BANDING"), std::string::npos) << t;
    EXPECT_FALSE(out.value().verifiedForMachine);
}
