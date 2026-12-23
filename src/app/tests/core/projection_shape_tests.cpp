// SPDX-License-Identifier: AGPL-3.0-only
// Shaping a free panel in a projection view. Panels are 600 x 300 mm; expected outlines and areas
// are hand-computed.
#include "fos/app/panel_tools.hpp"
#include "fos/app/projection_shape.hpp"
#include "fos/app/templates.hpp"
#include "test_support.hpp"

#include "fos/furniture/panel.hpp"
#include "fos/geometry/contour.hpp"
#include "fos/project/panel_ops.hpp"

#include <cmath>

namespace fos::app::test {
namespace {

using furniture::PanelOrientation;
using geometry::Rect2;
using geometry::Vec2;
using PV = ProjectionView;
using Points = std::vector<std::pair<double, double>>;

constexpr double kPi = 3.14159265358979323846;
constexpr double kBox = 600.0 * 300.0;

/// One 600 x 300 panel. VerticalFront at (100, 50, 200): Front u = 100 + x, v = 200 + y; Back
/// u = -(100 + x). Horizontal at (100, 50, 300): Top u = 100 + x, v = 50 + y.
struct Fixture {
    Session s;
    std::string id;
    explicit Fixture(PanelOrientation o, bool banded = false) {
        s.newProject();
        AddPanelRequest r;
        r.length = 600;
        r.width = 300;
        r.orientation = o;
        r.materialId = project::defaults::kParticleboard18;
        if (banded) {
            const std::string band = s.project().libraries.edgeBands.front().id.str();
            r.edges = {band, std::nullopt, std::nullopt, band}; // L1 and W2
        }
        auto added = applyAddPanel(s, r);
        EXPECT_TRUE(added.ok()) << (added.ok() ? "" : added.error().message);
        id = added.value();
        const double z = o == PanelOrientation::Horizontal ? 300 : 200;
        EXPECT_TRUE(s.execute(project::commands::setPlacement(id, geometry::Transform::translation({100, 50, z}))).ok());
    }
    const project::Project& p() const { return s.project(); }
    const project::Resolved& r() const { return *s.resolved(); }
    const domain::Part& shaped() const { return r().model.findAssembly(domain::AssemblyId(id))->parts.front(); }
    void run(const core::Result<project::Command>& c) {
        ASSERT_TRUE(c.ok()) << c.error().message;
        const auto done = s.execute(c.value());
        ASSERT_TRUE(done.ok()) << done.error().message;
        ASSERT_NE(s.resolved()->model.findAssembly(domain::AssemblyId(id)), nullptr);
    }
    Points outline() const {
        Points out;
        const auto& part = shaped();
        const auto c = part.shape ? part.shape->outer : geometry::rectangleContour(part.length, part.width);
        for (const auto& v : c.vertices) out.emplace_back(v.point.x, v.point.y);
        return out;
    }
    double area() const {
        const auto& part = shaped();
        if (!part.shape) return part.length * part.width;
        double a = geometry::signedArea(part.shape->outer);
        for (const auto& h : part.shape->cutouts) a -= std::abs(geometry::signedArea(h));
        return a;
    }
    ShapeCorner corner(PV view, Vec2 at) const {
        const auto c = cornerAt(r(), projectParts(s, view), at, 1.0);
        EXPECT_TRUE(c.has_value()) << at.x << ", " << at.y;
        return c.value_or(ShapeCorner{});
    }
    core::Result<project::Command> notch(PV view, Rect2 rect) const { return notchCommand(p(), r(), view, id, rect); }
};

void expectPoints(const Points& actual, const Points& expected) {
    ASSERT_EQ(actual.size(), expected.size());
    // The same ring, wherever it starts.
    std::size_t start = 0;
    while (start < actual.size() && (std::abs(actual[start].first - expected[0].first) > 1e-6 ||
                                     std::abs(actual[start].second - expected[0].second) > 1e-6))
        ++start;
    ASSERT_LT(start, actual.size()) << "no vertex at " << expected[0].first << ", " << expected[0].second;
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const auto& a = actual[(start + i) % actual.size()];
        EXPECT_NEAR(a.first, expected[i].first, 1e-6) << "vertex " << i;
        EXPECT_NEAR(a.second, expected[i].second, 1e-6) << "vertex " << i;
    }
}

void expectRefused(const core::Result<project::Command>& c, const std::string& text) {
    ASSERT_FALSE(c.ok());
    EXPECT_NE(c.error().message.find(text), std::string::npos) << c.error().message;
}

TEST(ProjectionShape, CornerAtFindsOutlineCornersInViewCoordinates) {
    Fixture f(PanelOrientation::VerticalFront);
    const auto front = projectParts(f.s, PV::Front);
    const auto c = cornerAt(f.r(), front, {697, 498}, 5.0); // near (700, 500) = part (600, 300)
    ASSERT_TRUE(c.has_value());
    EXPECT_EQ(c->itemId, f.id);
    EXPECT_EQ(c->vertex, 2u);
    EXPECT_NEAR(c->point.x, 700, 1e-9);
    EXPECT_NEAR(c->point.y, 500, 1e-9);
    EXPECT_FALSE(cornerAt(f.r(), front, {400, 350}, 5.0).has_value());
    // From behind the part's x = 600 end is on the left.
    const auto back = cornerAt(f.r(), projectParts(f.s, PV::Back), {-700, 200}, 1.0);
    ASSERT_TRUE(back.has_value());
    EXPECT_EQ(back->vertex, 1u);
    // Edge-on: no corners.
    EXPECT_FALSE(cornerAt(f.r(), projectParts(f.s, PV::Top), {100, 50}, 100.0).has_value());
}

TEST(ProjectionShape, RoundsCornersKeepingRoundedCornersKind) {
    Fixture f(PanelOrientation::VerticalFront);
    f.run(roundCornerCommand(f.p(), f.r(), PV::Front, f.corner(PV::Front, {700, 500}), 50));
    const auto& spec = f.p().findItem(f.id)->panel()->panel.contour;
    ASSERT_TRUE(spec.has_value());
    EXPECT_EQ(spec->kind, furniture::ContourKind::RoundedCorners);
    EXPECT_EQ(spec->radii[2], "50");
    EXPECT_NEAR(f.area(), kBox - 2500 * (1 - kPi / 4), 1e-6);
    // Second corner, from the back view: part (600, 0) is at u = -700, v = 200.
    f.run(roundCornerCommand(f.p(), f.r(), PV::Back, f.corner(PV::Back, {-700, 200}), 100));
    EXPECT_EQ(f.p().findItem(f.id)->panel()->panel.contour->radii[1], "100");
    EXPECT_NEAR(f.area(), kBox - 12500 * (1 - kPi / 4), 1e-6);
    ASSERT_TRUE(f.s.undo().ok());
    EXPECT_NEAR(f.area(), kBox - 2500 * (1 - kPi / 4), 1e-6);
    ASSERT_TRUE(f.s.undo().ok());
    EXPECT_FALSE(f.p().findItem(f.id)->panel()->panel.contour.has_value());
}

TEST(ProjectionShape, RoundRefusals) {
    Fixture f(PanelOrientation::VerticalFront);
    const auto corner = f.corner(PV::Front, {700, 500});
    expectRefused(roundCornerCommand(f.p(), f.r(), PV::Front, corner, 301), "maximum is 300 mm");
    expectRefused(roundCornerCommand(f.p(), f.r(), PV::Front, corner, 0), "greater than 0");
    f.run(roundCornerCommand(f.p(), f.r(), PV::Front, corner, 50));
    // The tangent point (600, 250) now touches the arc.
    expectRefused(roundCornerCommand(f.p(), f.r(), PV::Front, f.corner(PV::Front, {700, 450}), 10), "touches an arc");
}

TEST(ProjectionShape, ChamfersInTopViewAndKeepsBands) {
    Fixture f(PanelOrientation::Horizontal, true);
    // Corner (600, 0): A = 40 along the horizontal side, B = 20 up the end.
    f.run(chamferCornerCommand(f.p(), f.r(), PV::Top, f.corner(PV::Top, {700, 50}), 40, 20));
    expectPoints(f.outline(), {{0, 0}, {560, 0}, {600, 20}, {600, 300}, {0, 300}});
    EXPECT_NEAR(f.area(), kBox - 400, 1e-6);
    const auto band = f.p().findItem(f.id)->panel()->panel.edges[0];
    const auto& edges = f.shaped().shape->outerEdges;
    ASSERT_EQ(edges.size(), 5u);
    EXPECT_EQ(edges[0], band); // L1
    EXPECT_EQ(edges[1], band); // the chamfer
    EXPECT_EQ(edges[2], band); // W2
    EXPECT_FALSE(edges[3].has_value());
    EXPECT_FALSE(edges[4].has_value());
    // A second chamfer on another corner: (0, 300), 30 x 30.
    f.run(chamferCornerCommand(f.p(), f.r(), PV::Top, f.corner(PV::Top, {100, 350}), 30, 30));
    expectPoints(f.outline(), {{0, 0}, {560, 0}, {600, 20}, {600, 300}, {30, 300}, {0, 270}});
    EXPECT_NEAR(f.area(), kBox - 400 - 450, 1e-6);
    expectRefused(chamferCornerCommand(f.p(), f.r(), PV::Top, f.corner(PV::Top, {700, 350}), 10, 281),
                  "maximum along that side is 280 mm");
}

TEST(ProjectionShape, CornerNotchFollowsResizeAndRoundsConcaveCorner) {
    Fixture f(PanelOrientation::VerticalFront);
    // Top right in Front: part x 500..600, y 250..300.
    f.run(f.notch(PV::Front, {{600, 450}, {750, 550}}));
    expectPoints(f.outline(), {{0, 0}, {600, 0}, {600, 250}, {500, 250}, {500, 300}, {0, 300}});
    EXPECT_NEAR(f.area(), kBox - 5000, 1e-6);
    ASSERT_TRUE(f.s.execute(project::commands::setParameter(f.id, "length", 800)).ok());
    expectPoints(f.outline(), {{0, 0}, {800, 0}, {800, 250}, {700, 250}, {700, 300}, {0, 300}});
    ASSERT_TRUE(f.s.undo().ok());
    // The inner corner (500, 250) is concave: rounding adds material.
    f.run(roundCornerCommand(f.p(), f.r(), PV::Front, f.corner(PV::Front, {600, 450}), 20));
    expectPoints(f.outline(), {{0, 0}, {600, 0}, {600, 250}, {520, 250}, {500, 270}, {500, 300}, {0, 300}});
    EXPECT_NEAR(f.area(), kBox - 5000 + 400 * (1 - kPi / 4), 1e-6);
    ASSERT_TRUE(f.s.undo().ok());
    ASSERT_TRUE(f.s.undo().ok());
    EXPECT_NEAR(f.area(), kBox, 1e-9);
}

TEST(ProjectionShape, SideNotchesInBackViewKeepSizeAndBands) {
    Fixture f(PanelOrientation::VerticalFront, true);
    // Back view u = -(100 + x): u -250..-150 is part x 50..150; bottom 40 mm.
    f.run(f.notch(PV::Back, {{-250, 100}, {-150, 240}}));
    expectPoints(f.outline(), {{0, 0}, {50, 0}, {50, 40}, {150, 40}, {150, 0}, {600, 0}, {600, 300}, {0, 300}});
    EXPECT_NEAR(f.area(), kBox - 4000, 1e-6);
    const auto band = f.p().findItem(f.id)->panel()->panel.edges[0];
    const auto edges = f.shaped().shape->outerEdges;
    ASSERT_EQ(edges.size(), 8u);
    std::size_t banded = 0;
    for (const auto& e : edges) banded += e == band ? 1u : 0u;
    EXPECT_EQ(banded, 3u); // two pieces of L1 and W2; the walls are raw
    // A second notch near the far end of the top side: x 450..550, y 260..300.
    f.run(f.notch(PV::Back, {{-650, 460}, {-550, 600}}));
    EXPECT_NEAR(f.area(), kBox - 8000, 1e-6);
    ASSERT_TRUE(f.s.execute(project::commands::setParameter(f.id, "length", 1000)).ok());
    expectPoints(f.outline(), {{0, 0},      {50, 0},    {50, 40},   {150, 40},  {150, 0},   {1000, 0},
                               {1000, 300}, {950, 300}, {950, 260}, {850, 260}, {850, 300}, {0, 300}});
}

TEST(ProjectionShape, FlushSecondNotchExtendsTheFirst) {
    Fixture f(PanelOrientation::Horizontal);
    f.run(f.notch(PV::Top, {{100, 50}, {200, 90}}));
    f.run(f.notch(PV::Top, {{200, 50}, {250, 90}}));
    expectPoints(f.outline(), {{0, 40}, {150, 40}, {150, 0}, {600, 0}, {600, 300}, {0, 300}});
    EXPECT_NEAR(f.area(), kBox - 6000, 1e-6);
}

TEST(ProjectionShape, NotchInBottomViewAndRotatedPanel) {
    Fixture f(PanelOrientation::Horizontal);
    // Bottom view: u = x + 100, v = -(y + 50). Part x 0..100, y 0..50.
    f.run(f.notch(PV::Bottom, {{0, -100}, {200, 0}}));
    expectPoints(f.outline(), {{100, 0}, {600, 0}, {600, 300}, {0, 300}, {0, 50}, {100, 50}});
    ASSERT_TRUE(f.s.undo().ok());
    // Turned 180 degrees about Z at (700, 350): Top u = 700 - x, v = 350 - y.
    ASSERT_TRUE(f.s.execute(project::commands::setPlacement(
                                f.id, geometry::Transform::fromAxes({-1, 0, 0}, {0, -1, 0}, {700, 350, 300})))
                    .ok());
    f.run(f.notch(PV::Top, {{600, 300}, {800, 400}}));
    expectPoints(f.outline(), {{100, 0}, {600, 0}, {600, 300}, {0, 300}, {0, 50}, {100, 50}});
}

TEST(ProjectionShape, NotchRefusals) {
    Fixture f(PanelOrientation::VerticalFront);
    expectRefused(f.notch(PV::Front, {{300, 300}, {400, 350}}), "Use an opening");
    expectRefused(f.notch(PV::Front, {{800, 300}, {900, 350}}), "does not overlap");
    expectRefused(f.notch(PV::Front, {{300, 100}, {400, 600}}), "split");
    expectRefused(f.notch(PV::Front, {{600, 100}, {800, 600}}), "whole side");
    expectRefused(f.notch(PV::Front, {{0, 0}, {900, 900}}), "whole of");
    expectRefused(f.notch(PV::Top, {{0, 0}, {200, 200}}), "edge-on or tilted");
    f.run(roundCornerCommand(f.p(), f.r(), PV::Front, f.corner(PV::Front, {700, 500}), 50));
    expectRefused(f.notch(PV::Front, {{680, 480}, {800, 600}}), "arcs");
    // Clear of the arc it works on the same panel.
    f.run(f.notch(PV::Front, {{0, 0}, {150, 250}}));
    EXPECT_NEAR(f.area(), kBox - 2500 * (1 - kPi / 4) - 2500, 1e-6);
}

TEST(ProjectionShape, MachiningInTheRemovedAreaIsRefused) {
    Fixture f(PanelOrientation::Horizontal);
    domain::Hole hole;
    hole.face = domain::Face::A;
    hole.u = 30;
    hole.v = 30;
    hole.diameter = 8;
    hole.depth = 10;
    ASSERT_TRUE(f.s.execute(project::commands::setPanelOperations(f.id, {{"u1", hole, ""}})).ok());
    expectRefused(f.notch(PV::Top, {{0, 0}, {200, 100}}), "Hole");
    EXPECT_FALSE(f.p().findItem(f.id)->panel()->panel.contour.has_value());
    f.run(f.notch(PV::Top, {{600, 300}, {800, 400}}));
}

TEST(ProjectionShape, OpeningsAddFindRemoveAndReset) {
    Fixture f(PanelOrientation::VerticalFront);
    // Part x 450..550, y 100..150.
    f.run(cutoutRectCommand(f.p(), f.r(), PV::Front, f.id, {{550, 300}, {650, 350}}, 10));
    EXPECT_NEAR(f.area(), kBox - (5000 - 100 * (4 - kPi)), 1e-6);
    // Back view: centre u = -200 is part x 100.
    f.run(cutoutCircleCommand(f.p(), f.r(), PV::Back, f.id, {-200, 300}, 30));
    EXPECT_NEAR(f.area(), kBox - (5000 - 100 * (4 - kPi)) - 900 * kPi, 1e-6);
    ASSERT_TRUE(f.s.execute(project::commands::setParameter(f.id, "length", 800)).ok());
    const auto front = projectParts(f.s, PV::Front);
    // The rectangle stays 50 mm from the far end (x 650..750), the circle 100 mm from the near one.
    const auto rect = cutoutAt(f.r(), front, {800, 325});
    ASSERT_TRUE(rect.has_value());
    EXPECT_EQ(rect->index, 0u);
    const auto circle = cutoutAt(f.r(), front, {200, 300});
    ASSERT_TRUE(circle.has_value());
    EXPECT_EQ(circle->index, 1u);
    EXPECT_FALSE(cutoutAt(f.r(), front, {400, 300}).has_value());
    f.run(removeCutoutCommand(f.p(), *rect));
    EXPECT_NEAR(f.area(), 800.0 * 300 - 900 * kPi, 1e-6);
    f.run(resetShapeCommand(f.p(), f.id));
    EXPECT_NEAR(f.area(), 800.0 * 300, 1e-9);
    ASSERT_TRUE(f.s.undo().ok());
    EXPECT_NEAR(f.area(), 800.0 * 300 - 900 * kPi, 1e-6);
}

TEST(ProjectionShape, OpeningRefusals) {
    Fixture f(PanelOrientation::VerticalFront);
    expectRefused(cutoutRectCommand(f.p(), f.r(), PV::Front, f.id, {{600, 300}, {750, 350}}), "cut-out 1");
    expectRefused(cutoutCircleCommand(f.p(), f.r(), PV::Front, f.id, {130, 300}, 30), "cut-out 1");
    expectRefused(cutoutCircleCommand(f.p(), f.r(), PV::Front, f.id, {300, 300}, 0), "greater than 0");
    f.run(cutoutCircleCommand(f.p(), f.r(), PV::Front, f.id, {300, 300}, 30));
    expectRefused(cutoutCircleCommand(f.p(), f.r(), PV::Front, f.id, {350, 300}, 30), "overlaps");
    expectRefused(removeCutoutCommand(f.p(), {f.id, 3}), "has no opening 4");
}

TEST(ProjectionShape, ConvertingAnArcedEdgeSurvivesResize) {
    Fixture f(PanelOrientation::VerticalFront);
    furniture::ContourSpec arc;
    arc.kind = furniture::ContourKind::ArcEdge;
    arc.arcEdge = domain::EdgeSide::L2;
    arc.arcRise = "30";
    ASSERT_TRUE(f.s.execute(project::commands::setPanelContour(f.id, arc)).ok());
    f.run(chamferCornerCommand(f.p(), f.r(), PV::Front, f.corner(PV::Front, {100, 200}), 25, 25));
    EXPECT_TRUE(f.s.execute(project::commands::setParameter(f.id, "length", 900)).ok());
    ASSERT_NE(f.s.resolved()->model.findAssembly(domain::AssemblyId(f.id)), nullptr);
    // The bulge 30 / 300 = 0.1 now spans 900 mm: ends at y = 300 - 900 * 0.05 = 255.
    expectPoints(f.outline(), {{25, 0}, {900, 0}, {900, 255}, {0, 255}, {0, 25}});
}

TEST(ProjectionShape, RefusesCabinetsBentPanelsAndPlainReset) {
    Fixture f(PanelOrientation::Horizontal);
    expectRefused(resetShapeCommand(f.p(), f.id), "already a plain rectangle");
    auto bent = f.p().findItem(f.id)->panel()->panel;
    domain::PartBend bend;
    bend.radius = 200;
    bend.angle = 45;
    bend.straightBefore = 100;
    bent.bend = bend;
    ASSERT_TRUE(f.s.execute(project::commands::setPanel(f.id, bent)).ok());
    expectRefused(f.notch(PV::Top, {{0, 0}, {200, 100}}), "bent");

    Session s;
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet, TemplateSize{800, 820, 560}).ok());
    const std::string cabinet = s.project().items.front().id();
    expectRefused(notchCommand(s.project(), *s.resolved(), PV::Front, cabinet, {{0, 0}, {100, 100}}),
                  "convert it to panels first");
}

/// Bounds of opening `k` in the part frame.
Rect2 opening(const Fixture& f, std::size_t k) {
    const auto& part = f.shaped();
    EXPECT_TRUE(part.shape && k < part.shape->cutouts.size());
    return part.shape && k < part.shape->cutouts.size() ? geometry::bounds(part.shape->cutouts[k]) : Rect2{};
}
void expectRect(const Rect2& r, double x0, double y0, double x1, double y1) {
    EXPECT_NEAR(r.min.x, x0, 1e-6);
    EXPECT_NEAR(r.min.y, y0, 1e-6);
    EXPECT_NEAR(r.max.x, x1, 1e-6);
    EXPECT_NEAR(r.max.y, y1, 1e-6);
}
const furniture::CutoutSpec& cut(const Fixture& f, std::size_t k) {
    return f.p().findItem(f.id)->panel()->panel.contour->cutouts.at(k);
}
/// The part 100 x 50 opening at x 50..150, y 100..150: view (150, 300) .. (250, 350).
void addRect(Fixture& f, double radius = 0) {
    f.run(cutoutRectCommand(f.p(), f.r(), PV::Front, f.id, {{150, 300}, {250, 350}}, radius));
}

TEST(ProjectionShape, MovedOpeningIsMeasuredFromTheNearerEnd) {
    Fixture f(PanelOrientation::VerticalFront);
    addRect(f);
    const std::string y = cut(f, 0).y;
    f.run(moveCutoutCommand(f.p(), f.r(), PV::Front, {f.id, 0}, {400, 0}));
    expectRect(opening(f, 0), 450, 100, 550, 150);
    EXPECT_EQ(cut(f, 0).y, y); // the other coordinate is left alone
    // 50 mm from the far end: it follows that end when the panel gets 200 mm longer.
    ASSERT_TRUE(f.s.execute(project::commands::setParameter(f.id, "length", 800)).ok());
    expectRect(opening(f, 0), 650, 100, 750, 150);
    ASSERT_TRUE(f.s.undo().ok());
    // From behind, to the right is towards x = 0.
    f.run(moveCutoutCommand(f.p(), f.r(), PV::Back, {f.id, 0}, {430, -40}));
    expectRect(opening(f, 0), 20, 60, 120, 110);
    ASSERT_TRUE(f.s.execute(project::commands::setParameter(f.id, "length", 800)).ok());
    expectRect(opening(f, 0), 20, 60, 120, 110);
    ASSERT_TRUE(f.s.undo().ok());
    ASSERT_TRUE(f.s.undo().ok()); // one step per move
    expectRect(opening(f, 0), 450, 100, 550, 150);
}

TEST(ProjectionShape, MoveOpeningRefusals) {
    Fixture f(PanelOrientation::VerticalFront);
    addRect(f);
    f.run(cutoutCircleCommand(f.p(), f.r(), PV::Front, f.id, {500, 325}, 30)); // part x 370..430
    const auto rev = f.s.revision();
    const ShapeCutout rect{f.id, 0};
    expectRefused(moveCutoutCommand(f.p(), f.r(), PV::Front, rect, {-50, 0}), "completely inside"); // touches x = 0
    expectRefused(moveCutoutCommand(f.p(), f.r(), PV::Front, rect, {0, 200}), "completely inside");
    expectRefused(moveCutoutCommand(f.p(), f.r(), PV::Front, rect, {250, 0}), "opening 2");  // x 300..400
    expectRefused(moveCutoutCommand(f.p(), f.r(), PV::Front, rect, {220, 0}), "opening 2");  // touches x = 370
    expectRefused(moveCutoutCommand(f.p(), f.r(), PV::Front, rect, {0, 0}), "already there");
    expectRefused(moveCutoutCommand(f.p(), f.r(), PV::Front, {f.id, 5}, {1, 0}), "has no opening 6");
    expectRefused(moveCutoutCommand(f.p(), f.r(), PV::Top, rect, {1, 0}), "edge-on");
    EXPECT_EQ(f.s.revision(), rev);
    // A hole at part (250, 125): the opening must not swallow it.
    domain::Hole h{domain::Face::A, 250, 125, 5, 10, false};
    ASSERT_TRUE(f.s.execute(project::commands::setPanelOperations(f.id, {{"u1", h, ""}})).ok());
    EXPECT_FALSE(moveCutoutCommand(f.p(), f.r(), PV::Front, rect, {120, 0}).ok()); // x 170..270
    EXPECT_TRUE(moveCutoutCommand(f.p(), f.r(), PV::Front, rect, {60, 0}).ok());   // x 110..210
}

TEST(ProjectionShape, OpeningDistancesFromSidesAndCentre) {
    Fixture f(PanelOrientation::VerticalFront);
    addRect(f, 10);
    f.run(cutoutCircleCommand(f.p(), f.r(), PV::Front, f.id, {500, 350}, 30)); // part (400, 150)
    const std::string part = f.shaped().id.str();
    const auto rect = cutoutOffsets(f.p(), f.r(), PV::Front, part, 0);
    ASSERT_TRUE(rect.ok()) << rect.error().message;
    EXPECT_EQ(rect.value().form, CutoutForm::Rectangle);
    EXPECT_NEAR(rect.value().cornerRadius, 10, 1e-6);
    EXPECT_NEAR(rect.value().at(ViewSide::Left), 50, 1e-6);
    EXPECT_NEAR(rect.value().at(ViewSide::Right), 450, 1e-6);
    EXPECT_NEAR(rect.value().at(ViewSide::Bottom), 100, 1e-6);
    EXPECT_NEAR(rect.value().at(ViewSide::Top), 150, 1e-6);
    // From behind left and right change places.
    EXPECT_NEAR(cutoutOffsets(f.p(), f.r(), PV::Back, part, 0).value().at(ViewSide::Left), 450, 1e-6);
    const auto circle = cutoutOffsets(f.p(), f.r(), PV::Front, part, 1);
    ASSERT_TRUE(circle.ok());
    EXPECT_EQ(circle.value().form, CutoutForm::Circle);
    EXPECT_NEAR(circle.value().at(ViewSide::Left), 400, 1e-6);
    EXPECT_NEAR(circle.value().at(ViewSide::Right), 200, 1e-6);
    EXPECT_NEAR(circle.value().at(ViewSide::Top), 150, 1e-6);
    EXPECT_FALSE(cutoutOffsets(f.p(), f.r(), PV::Top, part, 0).ok());

    f.run(setCutoutDistanceCommand(f.p(), f.r(), PV::Front, {f.id, 0}, ViewSide::Top, 20));
    expectRect(opening(f, 0), 50, 230, 150, 280);
    f.run(setCutoutDistanceCommand(f.p(), f.r(), PV::Back, {f.id, 0}, ViewSide::Right, 35));
    expectRect(opening(f, 0), 35, 230, 135, 280);
    f.run(setCutoutDistanceCommand(f.p(), f.r(), PV::Front, {f.id, 1}, ViewSide::Bottom, 60));
    expectRect(opening(f, 1), 370, 30, 430, 90);
    expectRefused(setCutoutDistanceCommand(f.p(), f.r(), PV::Front, {f.id, 1}, ViewSide::Bottom, 30), "completely inside");
    expectRefused(setCutoutDistanceCommand(f.p(), f.r(), PV::Front, {f.id, 0}, ViewSide::Left, 0), "greater than 0");
}

TEST(ProjectionShape, OpeningSizeChangesAboutItsCentre) {
    Fixture f(PanelOrientation::VerticalFront);
    addRect(f, 10); // centre (100, 125)
    f.run(setCutoutSizeCommand(f.p(), f.r(), PV::Front, {f.id, 0}, {.width = 140, .height = 80}));
    expectRect(opening(f, 0), 30, 85, 170, 165);
    EXPECT_NEAR(f.area(), kBox - (140 * 80 - 100 * (4 - kPi)), 1e-6); // the radius stays 10
    f.run(setCutoutSizeCommand(f.p(), f.r(), PV::Front, {f.id, 0}, {.cornerRadius = 0}));
    EXPECT_NEAR(f.area(), kBox - 140 * 80, 1e-6);
    f.run(setCutoutSizeCommand(f.p(), f.r(), PV::Front, {f.id, 0}, {.cornerRadius = 25}));
    EXPECT_NEAR(f.area(), kBox - (140 * 80 - 625 * (4 - kPi)), 1e-6);
    f.run(cutoutCircleCommand(f.p(), f.r(), PV::Front, f.id, {500, 350}, 30));
    f.run(setCutoutSizeCommand(f.p(), f.r(), PV::Front, {f.id, 1}, {.diameter = 100}));
    expectRect(opening(f, 1), 350, 100, 450, 200);

    const ShapeCutout rect{f.id, 0}, circle{f.id, 1};
    expectRefused(setCutoutSizeCommand(f.p(), f.r(), PV::Front, rect, {.diameter = 40}), "no diameter");
    expectRefused(setCutoutSizeCommand(f.p(), f.r(), PV::Front, circle, {.width = 40}), "only has a diameter");
    expectRefused(setCutoutSizeCommand(f.p(), f.r(), PV::Front, rect, {.cornerRadius = 41}), "maximum is 40");
    expectRefused(setCutoutSizeCommand(f.p(), f.r(), PV::Front, rect, {.height = 40}), "maximum is 20"); // radius 25 stays
    expectRefused(setCutoutSizeCommand(f.p(), f.r(), PV::Front, rect, {.width = 0}), "greater than 0");
    expectRefused(setCutoutSizeCommand(f.p(), f.r(), PV::Front, rect, {.width = 200}), "completely inside"); // x 0..200
    expectRefused(setCutoutSizeCommand(f.p(), f.r(), PV::Front, circle, {.diameter = 300}), "completely inside");
    expectRefused(setCutoutSizeCommand(f.p(), f.r(), PV::Front, rect, {.width = 140}), "already has this size");
}

TEST(ProjectionShape, OpeningSizeOnAQuarterTurnedPanel) {
    Fixture f(PanelOrientation::Horizontal);
    // Local x -> +Y, local y -> -X: the width in the top view runs along the part's y.
    ASSERT_TRUE(f.s.execute(project::commands::setPlacement(
                                f.id, geometry::Transform::fromAxes({0, 1, 0}, {-1, 0, 0}, {500, 0, 0}))).ok());
    // View u 300..340, v 200..300: part x 200..300, y 160..200.
    f.run(cutoutRectCommand(f.p(), f.r(), PV::Top, f.id, {{300, 200}, {340, 300}}));
    expectRect(opening(f, 0), 200, 160, 300, 200);
    f.run(setCutoutSizeCommand(f.p(), f.r(), PV::Top, {f.id, 0}, {.width = 60}));
    expectRect(opening(f, 0), 200, 150, 300, 210);
    // 10 mm to the right in the view is y - 10.
    f.run(moveCutoutCommand(f.p(), f.r(), PV::Top, {f.id, 0}, {10, 5}));
    expectRect(opening(f, 0), 205, 140, 305, 200);
    // Left to right: about y = 150.
    f.run(moveCutoutCommand(f.p(), f.r(), PV::Top, {f.id, 0}, {-60, 0})); // y 200..260
    const auto m = mirrorCutoutCommand(f.p(), f.r(), PV::Top, {f.id, 0}, ViewMirror::LeftRight);
    ASSERT_TRUE(m.ok()) << m.error().message;
    f.run(m.value().command);
    expectRect(opening(f, 1), 205, 40, 305, 100);
}

TEST(ProjectionShape, CopyAndMirrorOpenings) {
    Fixture f(PanelOrientation::VerticalFront);
    addRect(f, 10);
    const auto copy = copyCutoutCommand(f.p(), f.r(), PV::Front, {f.id, 0}, {150, 20});
    ASSERT_TRUE(copy.ok()) << copy.error().message;
    EXPECT_EQ(copy.value().index, 1u);
    f.run(copy.value().command);
    expectRect(opening(f, 0), 50, 100, 150, 150);
    expectRect(opening(f, 1), 200, 120, 300, 170);
    ASSERT_TRUE(f.s.undo().ok());
    ASSERT_EQ(f.shaped().shape->cutouts.size(), 1u);
    EXPECT_FALSE(copyCutoutCommand(f.p(), f.r(), PV::Front, {f.id, 0}, {90, 0}).ok()); // overlaps the original
    EXPECT_FALSE(copyCutoutCommand(f.p(), f.r(), PV::Front, {f.id, 0}, {0, 0}).ok());

    const auto mirror = mirrorCutoutCommand(f.p(), f.r(), PV::Front, {f.id, 0}, ViewMirror::LeftRight);
    ASSERT_TRUE(mirror.ok()) << mirror.error().message;
    f.run(mirror.value().command);
    expectRect(opening(f, 1), 450, 100, 550, 150);
    EXPECT_NEAR(f.area(), kBox - 2 * (5000 - 100 * (4 - kPi)), 1e-6);
    // The pair stays symmetric when the panel grows.
    ASSERT_TRUE(f.s.execute(project::commands::setParameter(f.id, "length", 800)).ok());
    expectRect(opening(f, 0), 50, 100, 150, 150);
    expectRect(opening(f, 1), 650, 100, 750, 150);
    // y 100..150 mirrored about 150 is 150..200: it touches the original.
    const auto across = mirrorCutoutCommand(f.p(), f.r(), PV::Front, {f.id, 0}, ViewMirror::TopBottom);
    ASSERT_FALSE(across.ok());
    EXPECT_NE(across.error().message.find("middle line"), std::string::npos) << across.error().message;
}

} // namespace
} // namespace fos::app::test
