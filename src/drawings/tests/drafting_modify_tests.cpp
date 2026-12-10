// SPDX-License-Identifier: AGPL-3.0-only
// Drafting modify commands: offset, trim, extend, fillet, chamfer, explode (hand-derived values).
#include "fos/drawings/drafting_modify.hpp"
#include "test_util.hpp"

#include <cmath>
#include <numbers>

namespace fos::drawings {
namespace {

using testing::near;
using testing::samePoint;

// A sheet with no views: user geometry only, paper mm.
DraftDocument emptyDocument() {
    DraftDocument doc;
    doc.layers = {defaultLayer()};
    DraftSheet s;
    s.id = "s1";
    s.name = "Sheet 1";
    doc.sheets.push_back(s);
    return doc;
}

DraftEntity lineE(std::string id, Vec2 a, Vec2 b) { return DraftEntity{std::move(id), {}, DraftLine{{a, {}}, {b, {}}}}; }

DraftEntity polyE(std::string id, std::vector<Vec2> pts, bool closed) {
    DraftPolyline pl;
    pl.closed = closed;
    for (const Vec2& p : pts) pl.points.push_back({p, {}});
    return DraftEntity{std::move(id), {}, pl};
}

DraftSheetRender renderOf(const DraftDocument& doc) {
    const domain::Model model;
    auto r = renderDraftSheet(doc, 0, model);
    EXPECT_TRUE(r.ok()) << (r.ok() ? "" : r.error().message);
    return r.value();
}

const DraftLine& lineOf(const DraftDocument& doc, const std::string& id) {
    return std::get<DraftLine>(findEntity(doc.sheets[0], id)->shape);
}

bool sameLine(const DraftLine& l, Vec2 a, Vec2 b, double eps = 1e-9) {
    return (samePoint(l.a.paper, a, eps) && samePoint(l.b.paper, b, eps)) ||
           (samePoint(l.a.paper, b, eps) && samePoint(l.b.paper, a, eps));
}

TEST(DraftingModify, OffsetLineGoesToThePickedSide) {
    DraftDocument doc = emptyDocument();
    doc.sheets[0].entities.push_back(lineE("l1", {10, 10}, {110, 10}));
    const auto r = offsetEntity(doc, 0, renderOf(doc), "l1", 5, {50, 0});
    ASSERT_TRUE(r.ok()) << r.error().message;
    ASSERT_EQ(r.value().added.size(), 1u);
    EXPECT_TRUE(sameLine(lineOf(doc, r.value().added[0]), {10, 5}, {110, 5}));
    EXPECT_TRUE(sameLine(lineOf(doc, "l1"), {10, 10}, {110, 10})); // original untouched
}

TEST(DraftingModify, OffsetClosedRectangleOutwardsMitresTheCorners) {
    DraftDocument doc = emptyDocument();
    doc.sheets[0].entities.push_back(polyE("r", {{0, 0}, {100, 0}, {100, 50}, {0, 50}}, true));
    const auto r = offsetEntity(doc, 0, renderOf(doc), "r", 10, {50, -20});
    ASSERT_TRUE(r.ok()) << r.error().message;
    const auto& pl = std::get<DraftPolyline>(findEntity(doc.sheets[0], r.value().added[0])->shape);
    ASSERT_EQ(pl.points.size(), 4u);
    EXPECT_TRUE(pl.closed);
    EXPECT_TRUE(samePoint(pl.points[0].paper, {-10, -10}));
    EXPECT_TRUE(samePoint(pl.points[1].paper, {110, -10}));
    EXPECT_TRUE(samePoint(pl.points[2].paper, {110, 60}));
    EXPECT_TRUE(samePoint(pl.points[3].paper, {-10, 60}));
}

TEST(DraftingModify, OffsetCircleInwardsAndRefusesPastTheCentre) {
    DraftDocument doc = emptyDocument();
    doc.sheets[0].entities.push_back(DraftEntity{"c", {}, DraftCircle{{{50, 50}, {}}, 20}});
    const auto r = offsetEntity(doc, 0, renderOf(doc), "c", 5, {52, 50});
    ASSERT_TRUE(r.ok());
    EXPECT_TRUE(near(std::get<DraftCircle>(findEntity(doc.sheets[0], r.value().added[0])->shape).radius, 15));
    const DraftDocument before = doc;
    EXPECT_FALSE(offsetEntity(doc, 0, renderOf(doc), "c", 25, {52, 50}).ok());
    EXPECT_EQ(doc, before);
    EXPECT_FALSE(offsetEntity(doc, 0, renderOf(doc), "c", 0, {52, 50}).ok());
}

TEST(DraftingModify, TrimLineBetweenTwoCrossingsSplitsIt) {
    DraftDocument doc = emptyDocument();
    auto& es = doc.sheets[0].entities;
    es.push_back(lineE("h", {0, 0}, {100, 0}));
    es.push_back(lineE("v1", {30, -10}, {30, 10}));
    es.push_back(lineE("v2", {60, -10}, {60, 10}));
    const auto r = trimEntity(doc, 0, renderOf(doc), "h", {45, 0.5});
    ASSERT_TRUE(r.ok()) << r.error().message;
    EXPECT_EQ(r.value().changed, std::vector<std::string>{"h"});
    ASSERT_EQ(r.value().added.size(), 1u);
    EXPECT_TRUE(sameLine(lineOf(doc, "h"), {0, 0}, {30, 0}));
    EXPECT_TRUE(sameLine(lineOf(doc, r.value().added[0]), {60, 0}, {100, 0}));
}

TEST(DraftingModify, TrimLineEndToTheCrossing) {
    DraftDocument doc = emptyDocument();
    auto& es = doc.sheets[0].entities;
    es.push_back(lineE("h", {0, 0}, {100, 0}));
    es.push_back(lineE("v", {30, -10}, {30, 10}));
    ASSERT_TRUE(trimEntity(doc, 0, renderOf(doc), "h", {80, 0}).ok());
    EXPECT_TRUE(sameLine(lineOf(doc, "h"), {0, 0}, {30, 0}));
    // Nothing crosses a lone line.
    DraftDocument lone = emptyDocument();
    lone.sheets[0].entities.push_back(lineE("x", {0, 0}, {10, 0}));
    EXPECT_FALSE(trimEntity(lone, 0, renderOf(lone), "x", {5, 0}).ok());
}

TEST(DraftingModify, TrimCircleLeavesTheArcOutsideTheCut) {
    DraftDocument doc = emptyDocument();
    auto& es = doc.sheets[0].entities;
    es.push_back(DraftEntity{"c", {}, DraftCircle{{{0, 0}, {}}, 10}});
    es.push_back(lineE("v", {0, -20}, {0, 20})); // crosses at 90 and 270 degrees
    // Pick on the right half (0 degrees): the right half goes, the left arc 90 -> 270 stays.
    const auto r = trimEntity(doc, 0, renderOf(doc), "c", {10, 0});
    ASSERT_TRUE(r.ok()) << r.error().message;
    const auto& arc = std::get<DraftArc>(findEntity(doc.sheets[0], "c")->shape);
    EXPECT_TRUE(near(arc.startDeg, 90, 1e-6));
    EXPECT_TRUE(near(arc.endDeg, 270, 1e-6));
    EXPECT_TRUE(near(arc.radius, 10));
}

TEST(DraftingModify, TrimClosedRectangleOpensIt) {
    DraftDocument doc = emptyDocument();
    auto& es = doc.sheets[0].entities;
    es.push_back(polyE("r", {{0, 0}, {100, 0}, {100, 50}, {0, 50}}, true));
    es.push_back(lineE("cut", {40, -10}, {40, 60})); // crosses bottom (40,0) and top (40,50)
    // Pick the left part of the bottom edge: the left piece (round x = 0) goes.
    const auto r = trimEntity(doc, 0, renderOf(doc), "r", {20, 0});
    ASSERT_TRUE(r.ok()) << r.error().message;
    const auto& pl = std::get<DraftPolyline>(findEntity(doc.sheets[0], "r")->shape);
    EXPECT_FALSE(pl.closed);
    ASSERT_EQ(pl.points.size(), 4u);
    EXPECT_TRUE(samePoint(pl.points[0].paper, {40, 0}));
    EXPECT_TRUE(samePoint(pl.points[1].paper, {100, 0}));
    EXPECT_TRUE(samePoint(pl.points[2].paper, {100, 50}));
    EXPECT_TRUE(samePoint(pl.points[3].paper, {40, 50}));
}

TEST(DraftingModify, TrimOpenPolylineInTheMiddleMakesTwoPolylines) {
    DraftDocument doc = emptyDocument();
    auto& es = doc.sheets[0].entities;
    es.push_back(polyE("p", {{0, 0}, {100, 0}, {100, 100}}, false));
    es.push_back(lineE("a", {50, -10}, {50, 10}));
    es.push_back(lineE("b", {90, 50}, {110, 50}));
    const auto r = trimEntity(doc, 0, renderOf(doc), "p", {100, 20});
    ASSERT_TRUE(r.ok()) << r.error().message;
    ASSERT_EQ(r.value().added.size(), 1u);
    const auto& first = std::get<DraftPolyline>(findEntity(doc.sheets[0], "p")->shape);
    const auto& second = std::get<DraftPolyline>(findEntity(doc.sheets[0], r.value().added[0])->shape);
    ASSERT_EQ(first.points.size(), 2u);
    EXPECT_TRUE(samePoint(first.points[1].paper, {50, 0}));
    ASSERT_EQ(second.points.size(), 2u);
    EXPECT_TRUE(samePoint(second.points[0].paper, {100, 50}));
    EXPECT_TRUE(samePoint(second.points[1].paper, {100, 100}));
}

TEST(DraftingModify, ExtendLineToTheNearestEdge) {
    DraftDocument doc = emptyDocument();
    auto& es = doc.sheets[0].entities;
    es.push_back(lineE("h", {0, 0}, {20, 0}));
    es.push_back(lineE("near", {50, -10}, {50, 10}));
    es.push_back(lineE("far", {80, -10}, {80, 10}));
    const auto r = extendEntity(doc, 0, renderOf(doc), "h", {18, 0});
    ASSERT_TRUE(r.ok()) << r.error().message;
    EXPECT_TRUE(sameLine(lineOf(doc, "h"), {0, 0}, {50, 0}));
    // Towards x < 0 there is nothing.
    EXPECT_FALSE(extendEntity(doc, 0, renderOf(doc), "h", {1, 0}).ok());
}

TEST(DraftingModify, ExtendArcAlongItsCircle) {
    DraftDocument doc = emptyDocument();
    auto& es = doc.sheets[0].entities;
    es.push_back(DraftEntity{"a", {}, DraftArc{{{0, 0}, {}}, 10, 0, 45}});
    es.push_back(lineE("v", {0, 0}, {0, 20})); // meets the circle at 90 degrees
    const Vec2 endPoint{10 * std::cos(std::numbers::pi / 4), 10 * std::sin(std::numbers::pi / 4)};
    ASSERT_TRUE(extendEntity(doc, 0, renderOf(doc), "a", endPoint).ok());
    const auto& arc = std::get<DraftArc>(findEntity(doc.sheets[0], "a")->shape);
    EXPECT_TRUE(near(arc.startDeg, 0, 1e-6));
    EXPECT_TRUE(near(arc.endDeg, 90, 1e-6));
}

TEST(DraftingModify, FilletTwoLinesWithRadius) {
    DraftDocument doc = emptyDocument();
    auto& es = doc.sheets[0].entities;
    es.push_back(lineE("a", {0, 0}, {100, 0}));
    es.push_back(lineE("b", {100, 0}, {100, 100}));
    const auto r = filletLines(doc, 0, renderOf(doc), "a", {50, 0}, "b", {100, 50}, 10);
    ASSERT_TRUE(r.ok()) << r.error().message;
    EXPECT_TRUE(sameLine(lineOf(doc, "a"), {0, 0}, {90, 0}));
    EXPECT_TRUE(sameLine(lineOf(doc, "b"), {100, 10}, {100, 100}));
    ASSERT_EQ(r.value().added.size(), 1u);
    const auto& arc = std::get<DraftArc>(findEntity(doc.sheets[0], r.value().added[0])->shape);
    EXPECT_TRUE(samePoint(arc.center.paper, {90, 10}, 1e-9));
    EXPECT_TRUE(near(arc.radius, 10));
    EXPECT_TRUE(near(arc.startDeg, 270, 1e-6));
    EXPECT_TRUE(near(arc.endDeg, 0, 1e-6) || near(arc.endDeg, 360, 1e-6));
}

TEST(DraftingModify, FilletRadiusZeroMakesASharpCornerFromAGap) {
    DraftDocument doc = emptyDocument();
    auto& es = doc.sheets[0].entities;
    es.push_back(lineE("a", {0, 0}, {80, 0}));       // stops short of the corner
    es.push_back(lineE("b", {100, -20}, {100, 100})); // overshoots below it
    ASSERT_TRUE(filletLines(doc, 0, renderOf(doc), "a", {40, 0}, "b", {100, 60}, 0).ok());
    EXPECT_TRUE(sameLine(lineOf(doc, "a"), {0, 0}, {100, 0}));
    EXPECT_TRUE(sameLine(lineOf(doc, "b"), {100, 0}, {100, 100}));
}

TEST(DraftingModify, FilletRefusesParallelLinesAndTooLargeRadius) {
    DraftDocument doc = emptyDocument();
    auto& es = doc.sheets[0].entities;
    es.push_back(lineE("a", {0, 0}, {100, 0}));
    es.push_back(lineE("b", {0, 10}, {100, 10}));
    es.push_back(lineE("c", {100, 0}, {100, 5}));
    const DraftDocument before = doc;
    EXPECT_FALSE(filletLines(doc, 0, renderOf(doc), "a", {50, 0}, "b", {50, 10}, 5).ok());
    EXPECT_FALSE(filletLines(doc, 0, renderOf(doc), "a", {50, 0}, "c", {100, 3}, 20).ok());
    EXPECT_FALSE(filletLines(doc, 0, renderOf(doc), "a", {50, 0}, "a", {60, 0}, 5).ok());
    EXPECT_EQ(doc, before);
}

TEST(DraftingModify, ChamferCutsTheCorner) {
    DraftDocument doc = emptyDocument();
    auto& es = doc.sheets[0].entities;
    es.push_back(lineE("a", {0, 0}, {100, 0}));
    es.push_back(lineE("b", {100, 0}, {100, 100}));
    const auto r = chamferLines(doc, 0, renderOf(doc), "a", {50, 0}, "b", {100, 50}, 10, 20);
    ASSERT_TRUE(r.ok()) << r.error().message;
    EXPECT_TRUE(sameLine(lineOf(doc, "a"), {0, 0}, {90, 0}));
    EXPECT_TRUE(sameLine(lineOf(doc, "b"), {100, 20}, {100, 100}));
    EXPECT_TRUE(sameLine(lineOf(doc, r.value().added[0]), {90, 0}, {100, 20}));
}

TEST(DraftingModify, ExplodeRectangleIntoFourLinesInPlace) {
    DraftDocument doc = emptyDocument();
    auto& es = doc.sheets[0].entities;
    es.push_back(lineE("first", {0, 200}, {10, 200}));
    es.push_back(polyE("r", {{0, 0}, {100, 0}, {100, 50}, {0, 50}}, true));
    es.push_back(lineE("last", {0, 300}, {10, 300}));
    const auto r = explodeEntity(doc, 0, renderOf(doc), "r");
    ASSERT_TRUE(r.ok()) << r.error().message;
    EXPECT_EQ(r.value().removed, std::vector<std::string>{"r"});
    ASSERT_EQ(r.value().added.size(), 4u);
    const auto& ents = doc.sheets[0].entities;
    ASSERT_EQ(ents.size(), 6u);
    EXPECT_EQ(ents.front().id, "first");
    EXPECT_EQ(ents.back().id, "last");
    EXPECT_TRUE(sameLine(lineOf(doc, r.value().added[3]), {0, 50}, {0, 0}));
    EXPECT_TRUE(checkDocument(doc).ok());
}

TEST(DraftingModify, TrimToModelViewEdges) {
    // A user line across the front view of the fixture cabinet is trimmed at the cabinet side.
    DraftDocument doc = emptyDocument();
    SheetView v;
    v.id = "v1";
    v.assemblyIds = {"cab1"};
    v.kind = SheetViewKind::Front;
    v.scale = {1, 10};
    v.origin = {100, 100};
    doc.sheets[0].views.push_back(v);
    // Cabinet: x 0..800, z 0..720 -> paper x 100..180, y 100..172; the left side x 0..18 is
    // paper 100..101.8. Picked right of the side, the line keeps its part up to the side's inner face.
    doc.sheets[0].entities.push_back(lineE("h", {50, 150}, {120, 150}));
    const domain::Model model = domain::fixtures::basicCabinet();
    auto rr = renderDraftSheet(doc, 0, model);
    ASSERT_TRUE(rr.ok());
    ASSERT_TRUE(trimEntity(doc, 0, rr.value(), "h", {110, 150}).ok());
    const DraftLine& got = lineOf(doc, "h");
    EXPECT_TRUE(sameLine(got, {50, 150}, {101.8, 150}, 1e-6)) << got.a.paper.x << " " << got.b.paper.x;
}

} // namespace
} // namespace fos::drawings
