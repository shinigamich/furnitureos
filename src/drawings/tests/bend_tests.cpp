// SPDX-License-Identifier: AGPL-3.0-only
// Bent parts (ADR-0009) in drawings: tessellated outlines in assembly and pictorial views,
// flat blank with bend-zone lines and note in the part drawing. Values derived by hand.
#include "test_util.hpp"

#include "fos/drawings/pictorial.hpp"

#include <numbers>

using namespace fos;
using namespace fos::drawings;
using namespace fos::drawings::testing;

namespace {
constexpr double kPi = std::numbers::pi;

/// Bend toward face A: R_i 300, T 18, lead-in 100, lead-out 50, 600 wide, at the origin.
/// Neutral radius 309; the arc centre is at (100, *, 318).
domain::Part bentPart(double angleDeg) {
    domain::Part p;
    p.id = domain::PartId("asm/bent");
    p.name = "Radius panel";
    p.thickness = 18;
    p.width = 600;
    domain::PartBend b;
    b.radius = 300;
    b.angle = angleDeg;
    b.straightBefore = 100;
    p.bend = b;
    p.length = 150 + angleDeg * kPi / 180 * 309;
    return p;
}

domain::Part box(std::string id, double l, double w, double t, geometry::Transform placement) {
    domain::Part p;
    p.id = domain::PartId(std::move(id));
    p.name = p.id.str();
    p.length = l;
    p.width = w;
    p.thickness = t;
    p.placement = placement;
    return p;
}

domain::Assembly assemblyOf(std::vector<domain::Part> parts) {
    domain::Assembly a;
    a.id = domain::AssemblyId("asm");
    a.parts = std::move(parts);
    return a;
}

std::size_t count(const View& v, const std::string& src, LineStyle style) {
    std::size_t n = 0;
    for (const ViewSegment& s : v.segments) n += (s.sourceId == src && s.style == style) ? 1 : 0;
    return n;
}

bool hasCode(const core::Diagnostics& ds, const std::string& code) {
    for (const auto& d : ds)
        if (d.code == code) return true;
    return false;
}
} // namespace

// Front view (right = +X, up = +Z): the side y = 0 shows the bent profile.
TEST(BentDrawing, FrontViewShowsTheBentProfile) {
    const View v = generateAssemblyView(assemblyOf({bentPart(90)}), ViewKind::Front);
    ASSERT_EQ(v.footprints.size(), 1u);
    EXPECT_EQ(v.footprints[0].aspect, PanelAspect::Oblique);
    EXPECT_NEAR(v.bounds.min.x, 0, 1e-9);
    EXPECT_NEAR(v.bounds.max.x, 418, 1e-9);
    EXPECT_NEAR(v.bounds.max.y, 368, 1e-9);
    EXPECT_TRUE(hasCode(v.diagnostics, "drawings.hlr.bent_approximate"));
    // End lines: the lead-in start (0,0)-(0,18) and the lead-out end (400,368)-(418,368).
    EXPECT_NE(findSegment(v, {0, 0}, {0, 18}), nullptr);
    EXPECT_NE(findSegment(v, {400, 368}, {418, 368}), nullptr);
    // The flat lead-in on face B: (0,0)-(100,0).
    EXPECT_NE(findSegment(v, {0, 0}, {100, 0}), nullptr);
    // Every arc vertex of the outer face lies on the circle of radius 318 about (100, 318).
    std::size_t onArc = 0;
    for (const ViewSegment& s : v.segments)
        for (const Vec2 p : {s.a, s.b}) {
            const double r = std::hypot(p.x - 100, p.y - 318);
            if (p.x > 100 + 1e-6 && p.y < 318 - 1e-6 && near(r, 318, 1e-6)) ++onArc;
        }
    EXPECT_GT(onArc, 10u);
    EXPECT_EQ(count(v, "asm/bent", LineStyle::Hidden), 0u);
}

// Top view (toViewer +Z) of a 120 degree bend: face A and face B turn away from the viewer at
// phi = 90 degrees, so silhouette lines across the width appear at x = 100 + 300 = 400 (face A)
// and x = 100 + 318 = 418 (face B), within the 0.1 mm chord tolerance.
TEST(BentDrawing, TopViewHasTheSilhouettesAcrossTheWidth) {
    const View v = generateAssemblyView(assemblyOf({bentPart(120)}), ViewKind::Top);
    bool faceA = false, faceB = false;
    for (const ViewSegment& s : v.segments) {
        if (!near(s.a.x, s.b.x, 1e-9) || !near(std::fabs(s.b.y - s.a.y), 600, 1e-9)) continue;
        if (near(s.a.x, 400, 0.1)) faceA = true;
        if (near(s.a.x, 418, 0.1)) faceB = true;
    }
    EXPECT_TRUE(faceA);
    EXPECT_TRUE(faceB);
    EXPECT_NEAR(v.bounds.max.x, 418, 1e-9);
}

// A panel in front hides the bent part's lines; the bent part hides nothing behind it.
TEST(BentDrawing, OtherPanelsHideItButItHidesNothing) {
    const auto at = [](double x, double y, double z) {
        geometry::Transform t;
        t.origin = {x, y, z};
        return t;
    };
    // Front view looks along +Y (toViewer = -Y). A 1000 x 1000 x 18 board standing in the plane
    // y = -100: x axis = +X, y axis = +Z, thickness along -Y... simpler: a box rotated so that its
    // thickness runs along Y.
    geometry::Transform front = at(-50, -100, -50);
    front.yAxis = {0, 0, 1};
    front.zAxis = {0, -1, 0}; // right-handed: x cross y = (1,0,0) x (0,0,1) = (0,-1,0)
    geometry::Transform back = at(-50, 718, -50);
    back.yAxis = {0, 0, 1};
    back.zAxis = {0, -1, 0};
    {
        const View v = generateAssemblyView(assemblyOf({bentPart(90), box("asm/front", 1000, 1000, 18, front)}),
                                            ViewKind::Front);
        EXPECT_EQ(count(v, "asm/bent", LineStyle::Visible), 0u);
        EXPECT_GT(count(v, "asm/bent", LineStyle::Hidden), 0u);
    }
    {
        const View v = generateAssemblyView(assemblyOf({bentPart(90), box("asm/back", 1000, 1000, 18, back)}),
                                            ViewKind::Front);
        EXPECT_EQ(count(v, "asm/back", LineStyle::Hidden), 0u);
        EXPECT_GT(count(v, "asm/back", LineStyle::Visible), 0u);
        EXPECT_GT(count(v, "asm/bent", LineStyle::Visible), 0u);
    }
}

// Part drawing: the flat blank 635.38 x 600, bend-zone centre lines at x = 100 and
// x = 100 + pi/2 x 309 = 585.37, and the bend note.
TEST(BentDrawing, PartDrawingShowsTheFlatBlankAndNote) {
    domain::Model m;
    domain::Part p = bentPart(90);
    domain::Assembly a = assemblyOf({p});
    m.assemblies = {a};
    const View v = generatePartView(p);
    const double L = 150 + kPi / 2 * 309;
    EXPECT_NEAR(v.bounds.max.x, L, 1e-9);
    EXPECT_NEAR(v.bounds.max.y, 600, 1e-9);
    EXPECT_NE(findSegment(v, {0, 0}, {L, 0}), nullptr);
    EXPECT_EQ(count(v, "asm/bent/bend", LineStyle::Center), 2u);
    EXPECT_NE(findSegment(v, {100, 0}, {100, 600}), nullptr);
    EXPECT_NE(findSegment(v, {100 + kPi / 2 * 309, 0}, {100 + kPi / 2 * 309, 600}), nullptr);
    const ViewAnnotations ann = annotatePartView(m, p, v, 0.2, DimensionStyle{});
    const Note* note = nullptr;
    for (const Note& n : ann.notes)
        if (n.id == "asm/bent/view.faceA/note.bend") note = &n;
    ASSERT_NE(note, nullptr);
    EXPECT_EQ(note->text,
              "Bent: R 300 inner, 90\xC2\xB0, inside face A, straights 100 / 50 mm, developed on neutral; flat blank shown");

    // A bend with no lead-in draws only the line at the arc end.
    domain::Part q = p;
    q.bend->straightBefore = 0;
    q.length = kPi / 2 * 309 + 50;
    EXPECT_EQ(count(generatePartView(q), "asm/bent/bend", LineStyle::Center), 1u);
}

TEST(BentDrawing, PictorialDrawsTheBentBody) {
    auto r = generatePictorialView(assemblyOf({bentPart(90)}));
    ASSERT_TRUE(r);
    const PictorialView& v = r.value();
    EXPECT_TRUE(hasCode(v.diagnostics, "drawings.pictorial.bent_approximate"));
    // FrontLeft: v = (x + y) sin30 + z. Highest point: the lead-out end at z = 368, y = 600,
    // x = 418: (418 + 600) / 2 + 368 = 877.
    EXPECT_NEAR(v.bounds.max.y, 877, 1e-6);
    EXPECT_GT(v.segments.size(), 20u);
}
