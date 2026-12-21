// SPDX-License-Identifier: AGPL-3.0-only
// Object snaps, typed coordinate input and gaps around a part. Projections are built by hand;
// expectations are computed in the comments.
#include "fos/app/projection_osnap.hpp"

#include <gtest/gtest.h>

#include <cmath>

namespace fos::app::test {
namespace {

using geometry::Rect2;
using geometry::Vec2;

ProjectedPart part(const std::string& id, Vec2 min, Vec2 max) {
    ProjectedPart p;
    p.itemId = id;
    p.partId = id + "/p";
    p.rect = {min, max};
    return p;
}

Projection proj(std::vector<ProjectedPart> parts) {
    Projection p;
    p.parts = std::move(parts);
    return p;
}

/// A: [0,100] x [0,50]; B: [200,300] x [100,200].
Projection twoPanels() { return proj({part("A", {0, 0}, {100, 50}), part("B", {200, 100}, {300, 200})}); }

void expectPt(Vec2 p, double x, double y) {
    EXPECT_NEAR(p.x, x, 1e-9);
    EXPECT_NEAR(p.y, y, 1e-9);
}

TEST(Osnap, CornerBeatsMidpointAndCentre) {
    // Cursor 3 mm from A's corner (100,50) and 1 mm from the midpoint (50,50) is not near; use a
    // tiny part so corner and midpoint are both within tolerance 10: [0,10] x [0,10].
    const auto p = proj({part("S", {0, 0}, {10, 10})});
    const auto s = objectSnap(p, {4.5, 0.5}, 10);  // midpoint (5,0) is 1.1 mm away, corner (0,0) 4.5 mm
    ASSERT_TRUE(s);
    EXPECT_EQ(s->kind, OsnapKind::Corner);
    expectPt(s->point, 0, 0);
    EXPECT_EQ(s->itemId, "S");
}

TEST(Osnap, MidpointAndCentre) {
    const auto p = twoPanels();
    auto s = objectSnap(p, {52, 1}, 5);  // bottom edge midpoint (50,0)
    ASSERT_TRUE(s);
    EXPECT_EQ(s->kind, OsnapKind::Midpoint);
    expectPt(s->point, 50, 0);
    s = objectSnap(p, {248, 152}, 5);  // centre of B (250,150)
    ASSERT_TRUE(s);
    EXPECT_EQ(s->kind, OsnapKind::Centre);
    expectPt(s->point, 250, 150);
}

TEST(Osnap, IntersectionOfTwoPanelsEdges) {
    // A's right edge u=100 and ... build a cross: H spans u [0,300] at v [100,110], V spans v [0,300] at u [200,210].
    const auto p = proj({part("H", {0, 100}, {300, 110}), part("V", {200, 0}, {210, 300})});
    OsnapModes m = OsnapModes::none();
    m.set(OsnapMode::Intersection);
    const auto s = objectSnap(p, {201, 99}, 5, m);  // V's left edge u=200 x H's bottom edge v=100
    ASSERT_TRUE(s);
    EXPECT_EQ(s->kind, OsnapKind::Intersection);
    expectPt(s->point, 200, 100);
}

TEST(Osnap, IntersectionUsesEdgeExtensions) {
    // A's right edge u=100 (v 0..50) extended meets B's bottom edge v=100 (u 200..300)? u=100 is not
    // within 200..300; use C: v=60 line u [0,80]... instead: vertical edge u=100,v[0,50]; horizontal
    // edge v=52,u[103,300]: crossing (100,52) is 2 mm above and 3 mm left of the ends.
    const auto p = proj({part("A", {0, 0}, {100, 50}), part("B", {103, 52}, {300, 80})});
    OsnapModes m = OsnapModes::none();
    m.set(OsnapMode::Intersection);
    auto s = objectSnap(p, {100, 52}, 4, m);
    ASSERT_TRUE(s);
    expectPt(s->point, 100, 52);
    EXPECT_FALSE(objectSnap(p, {100, 52}, 1, m));  // extensions need 2 / 3 mm of tolerance
}

TEST(Osnap, NearestOnEdge) {
    const auto p = twoPanels();
    OsnapModes m;
    m.set(OsnapMode::Nearest);
    const auto s = objectSnap(p, {30, 3}, 5, m);  // 3 mm above A's bottom edge, 27 from the midpoint
    ASSERT_TRUE(s);
    EXPECT_EQ(s->kind, OsnapKind::Nearest);
    expectPt(s->point, 30, 0);
    EXPECT_NEAR(s->distance, 3, 1e-9);
}

TEST(Osnap, ToleranceIsRespected) {
    const auto p = twoPanels();
    EXPECT_FALSE(objectSnap(p, {106, 56}, 5));        // corner (100,50) is 7.8 mm away
    EXPECT_TRUE(objectSnap(p, {103, 54}, 5));         // 5.0 mm: on the limit
    EXPECT_FALSE(objectSnap(p, {103, 54}, -1));
}

TEST(Osnap, ExcludedItemsAreIgnored) {
    const auto p = twoPanels();
    EXPECT_TRUE(objectSnap(p, {1, 1}, 5));
    EXPECT_FALSE(objectSnap(p, {1, 1}, 5, {}, {"A"}));
    const auto s = objectSnap(p, {201, 101}, 5, {}, {"A"});
    ASSERT_TRUE(s);
    EXPECT_EQ(s->itemId, "B");
}

TEST(Osnap, PerpendicularAndTrackingNeedLastPoint) {
    const auto p = twoPanels();
    OsnapModes m = OsnapModes::none();
    m.set(OsnapMode::Perpendicular).set(OsnapMode::Tracking);
    EXPECT_FALSE(objectSnap(p, {70, 52}, 5, m));
    // From (70, 80): foot on A's top edge v=50 is (70,50).
    auto s = objectSnap(p, {72, 52}, 5, m, {}, Vec2{70, 80});
    ASSERT_TRUE(s);
    EXPECT_EQ(s->kind, OsnapKind::Perpendicular);
    expectPt(s->point, 70, 50);
    // Far from any edge: tracking onto the horizontal line v=80 through the last point.
    s = objectSnap(p, {150, 82}, 5, m, {}, Vec2{70, 80});
    ASSERT_TRUE(s);
    EXPECT_EQ(s->kind, OsnapKind::Tracking);
    expectPt(s->point, 150, 80);
}

// --- parser --------------------------------------------------------------------------------------

Vec2 parsed(std::string_view t, std::optional<Vec2> dir = std::nullopt, CoordinateKind* k = nullptr) {
    const auto r = parseCoordinateInput(t, {100, 50}, dir);
    EXPECT_TRUE(r.ok()) << t << ": " << (r.ok() ? "" : r.error().message);
    if (!r.ok()) return {};
    if (k) *k = r.value().kind;
    return r.value().point;
}

TEST(CoordinateInput, AbsoluteRelativePolarDistance) {
    CoordinateKind k{};
    expectPt(parsed("600,300", {}, &k), 600, 300);
    EXPECT_EQ(k, CoordinateKind::Absolute);
    expectPt(parsed("@50,-20", {}, &k), 150, 30);
    EXPECT_EQ(k, CoordinateKind::Relative);
    expectPt(parsed("@200<90", {}, &k), 100, 250);  // straight up
    EXPECT_EQ(k, CoordinateKind::Polar);
    expectPt(parsed("200<0"), 200, 0);               // from the origin
    expectPt(parsed("@1,5<0"), 101.5, 50);           // comma is decimal in polar
    expectPt(parsed("40", Vec2{0, 3}, &k), 100, 90); // 40 mm along +v
    EXPECT_EQ(k, CoordinateKind::Distance);
    expectPt(parsed("-40", Vec2{2, 0}), 60, 50);
}

TEST(CoordinateInput, DecimalCommaWithSemicolon) {
    expectPt(parsed("12,5;3,5"), 12.5, 3.5);
    expectPt(parsed("@12,5;3,5"), 112.5, 53.5);
    expectPt(parsed("12.5,3.5"), 12.5, 3.5);
    expectPt(parsed("12,5"), 12, 5);                 // one comma, no ';': x,y
    expectPt(parsed("12,5;", Vec2{1, 0}), 112.5, 50);  // trailing ';': a single decimal-comma distance
    expectPt(parsed("12.5", Vec2{1, 0}), 112.5, 50);
    EXPECT_FALSE(parseCoordinateInput("1,2,3", {0, 0}).ok());  // ambiguous
}

TEST(CoordinateInput, Expressions) {
    expectPt(parsed("600-18,2*300"), 582, 600);
    expectPt(parsed("@(1200-4*18)/3;-(10+5)"), 476, 35);  // 1128/3 = 376 -> 100+376
    expectPt(parsed(" 600 - 18 , 2 * 300 "), 582, 600);
    expectPt(parsed("@100<90+90"), 0, 50);  // angle 180: (-100,0) from (100,50)
}

TEST(CoordinateInput, GarbageIsRefused) {
    for (const char* bad : {"", "abc", "1,", ",5", "@", "@5", "1,2<3", "5/0,1", "(1,2", "1;2;3", "2**3,1", "1e5,2", "10<"}) {
        SCOPED_TRACE(bad);
        const auto r = parseCoordinateInput(bad, {0, 0}, Vec2{1, 0});
        // "@5" has no pair; "1,2<3" is polar with a bad distance "1,2" -> accepted as 1.2<3 (decimal comma).
        if (std::string(bad) == "1,2<3") { EXPECT_TRUE(r.ok()); continue; }
        EXPECT_FALSE(r.ok());
        if (!r.ok()) {
            EXPECT_FALSE(r.error().message.empty());
        }
    }
    const auto r = parseCoordinateInput("50", {0, 0});  // no drag direction
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.error().message.find("direction"), std::string::npos);
    EXPECT_FALSE(parseCoordinateInput("50", {0, 0}, Vec2{0, 0}).ok());
}

// --- gaps ------------------------------------------------------------------------------------------

TEST(Gaps, PanelBetweenTwoOthers) {
    // L [0,100] x [0,500]; M [120,300] x [50,450]; R [350,450] x [0,500]; floor F [0,450] x [-20,-2] below, T above [100,400]x[460,478].
    const auto p = proj({part("L", {0, 0}, {100, 500}), part("M", {120, 50}, {300, 450}),
                         part("R", {350, 0}, {450, 500}), part("F", {0, -20}, {450, -2}),
                         part("T", {100, 460}, {400, 478})});
    const auto g = gapsAround(p, "M");
    ASSERT_TRUE(g.ok());
    ASSERT_TRUE(g.value().left && g.value().right && g.value().below && g.value().above);
    EXPECT_NEAR(g.value().left->distance, 20, 1e-9);
    EXPECT_EQ(g.value().left->itemId, "L");
    expectPt(g.value().left->from, 120, 250);
    expectPt(g.value().left->to, 100, 250);
    EXPECT_NEAR(g.value().right->distance, 50, 1e-9);
    EXPECT_NEAR(g.value().below->distance, 52, 1e-9);  // 50 - (-2)
    EXPECT_NEAR(g.value().above->distance, 10, 1e-9);  // 460 - 450
    EXPECT_EQ(g.value().above->itemId, "T");
}

TEST(Gaps, NoNeighbourAndUnknownId) {
    const auto p = twoPanels();
    const auto g = gapsAround(p, "A/p");  // B overlaps neither A's u nor v range
    ASSERT_TRUE(g.ok());
    EXPECT_FALSE(g.value().left || g.value().right || g.value().below || g.value().above);
    const auto bad = gapsAround(p, "nope");
    ASSERT_FALSE(bad.ok());
    EXPECT_NE(bad.error().message.find("nope"), std::string::npos);
}

} // namespace
} // namespace fos::app::test
