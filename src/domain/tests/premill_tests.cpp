// SPDX-License-Identifier: AGPL-3.0-only
/// Pre-milling allowance (ADR-0004): cut = finished - band thickness + allowance per banded edge.
#include "fos/domain/fixtures.hpp"

#include <gtest/gtest.h>

using namespace fos;
using namespace fos::domain;

namespace {

/// Bands "thick" (2 mm) and "thin" (0.4 mm) with the given allowances.
Model bands(double thickAllowance, double thinAllowance) {
    Model m;
    EdgeBand thick;
    thick.id = EdgeBandId("thick");
    thick.thickness = 2;
    thick.preMillAllowance = thickAllowance;
    EdgeBand thin;
    thin.id = EdgeBandId("thin");
    thin.thickness = 0.4;
    thin.preMillAllowance = thinAllowance;
    m.edgeBands = {thick, thin};
    return m;
}

const EdgeBandId kThick("thick"), kThin("thin");

Part panel600x400() {
    Part p;
    p.id = PartId("p");
    p.length = 600;
    p.width = 400;
    p.thickness = 18;
    return p;
}

Part rounded50(const std::optional<EdgeBandId>& band) {
    Part p = panel600x400();
    auto c = geometry::roundedRectangleContour(600, 400, {50, 50, 50, 50});
    p.shape = PartShape{c.value(), {}, std::vector<std::optional<EdgeBandId>>(8, band)};
    return p;
}

} // namespace

TEST(PreMill, HandWorkedExample600x400) {
    const Model m = bands(0.5, 0);
    Part p = panel600x400();
    p.edges = {kThick, kThick, kThick, kThick};
    // 600 - 2*(2 - 0.5) = 597; 400 - 2*(2 - 0.5) = 397.
    const CutSize cut = cutSize(p, m);
    EXPECT_DOUBLE_EQ(cut.length, 597.0);
    EXPECT_DOUBLE_EQ(cut.width, 397.0);
    // The band itself stays 2 mm; the saw edge lies 1.5 mm inside the finished edge.
    EXPECT_DOUBLE_EQ(edgeBandThickness(p, EdgeSide::L1, m), 2.0);
    EXPECT_DOUBLE_EQ(edgeBlankInset(p, EdgeSide::L1, m), 1.5);
    const auto raw = cutContour(p, m);
    ASSERT_TRUE(raw.ok());
    const geometry::Rect2 b = geometry::bounds(raw.value());
    EXPECT_NEAR(b.min.x, 1.5, 1e-9);
    EXPECT_NEAR(b.min.y, 1.5, 1e-9);
    EXPECT_NEAR(b.max.x, 598.5, 1e-9);
    EXPECT_NEAR(b.max.y, 398.5, 1e-9);
}

TEST(PreMill, OnlyBandedEdgesGetTheAllowance) {
    const Model m = bands(0.5, 0.3);
    Part p = panel600x400();
    EXPECT_DOUBLE_EQ(cutSize(p, m).length, 600.0); // all raw
    EXPECT_DOUBLE_EQ(cutSize(p, m).width, 400.0);
    p.edge(EdgeSide::L1) = kThick; // width 400 - 2 + 0.5 = 398.5
    p.edge(EdgeSide::W2) = kThin;  // length 600 - 0.4 + 0.3 = 599.9
    EXPECT_DOUBLE_EQ(cutSize(p, m).width, 398.5);
    EXPECT_NEAR(cutSize(p, m).length, 599.9, 1e-9);
    EXPECT_DOUBLE_EQ(edgeBlankInset(p, EdgeSide::L2, m), 0.0);
    // Raw outline [0, 599.9] x [1.5, 400]: the raw edges stay on the finished ones.
    const geometry::Rect2 b = geometry::bounds(cutContour(p, m).value());
    EXPECT_NEAR(b.min.x, 0.0, 1e-9);
    EXPECT_NEAR(b.max.x, 599.9, 1e-9);
    EXPECT_NEAR(b.min.y, 1.5, 1e-9);
    EXPECT_NEAR(b.max.y, 400.0, 1e-9);
    // A band missing from the model counts as raw: no thickness, no allowance.
    p.edge(EdgeSide::W2) = EdgeBandId("ghost");
    EXPECT_DOUBLE_EQ(cutSize(p, m).length, 600.0);
}

TEST(PreMill, AllowanceAboveTheBandThicknessGivesALargerBlank) {
    const Model m = bands(0, 0.5);
    Part p = panel600x400();
    p.edges = {kThin, kThin, kThin, kThin};
    // 600 + 2*(0.5 - 0.4) = 600.2: 0.5 milled off and 0.4 glued on per edge gives 600 again.
    EXPECT_NEAR(cutSize(p, m).length, 600.2, 1e-9);
    EXPECT_NEAR(cutSize(p, m).width, 400.2, 1e-9);
    const geometry::Rect2 b = geometry::bounds(cutContour(p, m).value());
    EXPECT_NEAR(b.min.x, -0.1, 1e-9);
    EXPECT_NEAR(b.max.y, 400.1, 1e-9);
    // Rounded outline: corners R 50 grow to 50.1, same blank.
    const Part r = rounded50(kThin);
    const auto raw = cutContour(r, m);
    ASSERT_TRUE(raw.ok()) << raw.error().message;
    EXPECT_NEAR(geometry::segmentInfo(raw.value(), 1).radius, 50.1, 1e-9);
    EXPECT_NEAR(cutSize(r, m).length, 600.2, 1e-9);
    EXPECT_NEAR(cutSize(r, m).width, 400.2, 1e-9);
}

TEST(PreMill, AllowanceEqualToTheThicknessKeepsTheFinishedSize) {
    const Model m = bands(2, 0);
    Part p = panel600x400();
    p.edges = {kThick, kThick, kThick, kThick};
    EXPECT_DOUBLE_EQ(cutSize(p, m).length, 600.0);
    EXPECT_EQ(cutContour(p, m).value(), finishedContour(p));
}

TEST(PreMill, ContouredPartFollowsTheSameRule) {
    const Model m = bands(0.5, 0.5);
    const Part p = rounded50(kThick);
    const auto raw = cutContour(p, m);
    ASSERT_TRUE(raw.ok()) << raw.error().message;
    for (std::size_t i = 1; i < 8; i += 2) // corners R 50 - 1.5
        EXPECT_NEAR(geometry::segmentInfo(raw.value(), i).radius, 48.5, 1e-9);
    EXPECT_NEAR(cutSize(p, m).length, 597.0, 1e-9);
    EXPECT_NEAR(cutSize(p, m).width, 397.0, 1e-9);
    EXPECT_DOUBLE_EQ(contourBandThickness(p, 0, m), 2.0);
    EXPECT_DOUBLE_EQ(contourBlankInset(p, 0, m), 1.5);
    EXPECT_DOUBLE_EQ(contourBlankInset(p, 99, m), 0.0);

    // Concave arc: notch of radius 100 (clockwise half circle) in the top edge, banded alone.
    // The band fills the notch by 2 mm and 0.5 mm is milled first, so it is cut to R 101.5.
    Part n = panel600x400();
    geometry::Contour c;
    c.vertices = {{{0, 0}, 0}, {{600, 0}, 0}, {{600, 400}, 0}, {{400, 400}, -1.0}, {{200, 400}, 0}, {{0, 400}, 0}};
    n.shape = PartShape{c, {}, std::vector<std::optional<EdgeBandId>>(6)};
    n.shape->outerEdges[3] = kThick;
    const auto notch = cutContour(n, m);
    ASSERT_TRUE(notch.ok()) << notch.error().message;
    bool found = false;
    for (std::size_t i = 0; i < notch.value().size(); ++i) {
        const auto s = geometry::segmentInfo(notch.value(), i);
        if (!s.isArc) continue;
        EXPECT_NEAR(s.radius, 101.5, 1e-9);
        found = true;
    }
    EXPECT_TRUE(found);
    EXPECT_NEAR(cutSize(n, m).width, 400.0, 1e-9);
}

TEST(PreMill, BentPartBlankIncludesTheAllowance) {
    const Model m = bands(0.5, 0);
    Part p = panel600x400();
    PartBend bend;
    bend.straightBefore = 100;
    bend.radius = 200;
    bend.angle = 45;
    p.bend = bend;
    ASSERT_TRUE(isBent(p));
    p.edges = {kThick, kThick, kThick, kThick};
    EXPECT_DOUBLE_EQ(cutSize(p, m).length, 597.0); // flat blank of the developed 600 mm
    EXPECT_DOUBLE_EQ(cutSize(p, m).width, 397.0);
}

TEST(PreMill, DefaultZeroIsExactlyTheOldRule) {
    EXPECT_EQ(EdgeBand{}.preMillAllowance, 0.0);
    const Model m = fixtures::basicCabinet();
    for (const EdgeBand& b : m.edgeBands) EXPECT_EQ(b.preMillAllowance, 0.0);
    for (const Part& p : m.assemblies.at(0).parts) {
        // Bitwise: finished minus the two thicknesses, as before the allowance existed.
        const CutSize c = cutSize(p, m);
        EXPECT_EQ(c.length, p.length - edgeBandThickness(p, EdgeSide::W1, m) - edgeBandThickness(p, EdgeSide::W2, m));
        EXPECT_EQ(c.width, p.width - edgeBandThickness(p, EdgeSide::L1, m) - edgeBandThickness(p, EdgeSide::L2, m));
        for (std::size_t i = 0; i < 4; ++i) EXPECT_EQ(contourBlankInset(p, i, m), contourBandThickness(p, i, m));
    }
}
