// SPDX-License-Identifier: AGPL-3.0-only
// Profile parts (ADR-0010) in assembly views: section outline at the cuts, lengthwise lines at
// corners and arc silhouettes, the approximation note. Values derived by hand.
#include "test_util.hpp"

#include "fos/domain/profile.hpp"
#include "fos/drawings/pictorial.hpp"

#include <cmath>

using namespace fos;
using namespace fos::drawings;
using namespace fos::drawings::testing;

namespace {

domain::Assembly profileAssembly(domain::ProfileOutline outline, double length, double startAngle = 0) {
    domain::ProfilePart p;
    p.id = domain::PartId("rail/profile");
    p.name = "Rail";
    p.section = domain::ProfileSectionId("prof.x");
    p.outline = std::move(outline);
    p.length = length;
    p.startCut.angle = startAngle;
    domain::Assembly a;
    a.id = domain::AssemblyId("rail");
    a.name = "Rail";
    a.profiles.push_back(p);
    return a;
}

/// Is there a visible segment from (x0, y) to (x1, y) (either direction)?
bool hasHorizontal(const View& v, double x0, double x1, double y) {
    for (const auto& s : v.segments) {
        const bool along = std::fabs(s.a.y - y) < 1e-6 && std::fabs(s.b.y - y) < 1e-6;
        const double lo = std::min(s.a.x, s.b.x), hi = std::max(s.a.x, s.b.x);
        if (along && std::fabs(lo - x0) < 1e-6 && std::fabs(hi - x1) < 1e-6) return true;
    }
    return false;
}

bool hasCode(const core::Diagnostics& ds, const std::string& code) {
    for (const auto& d : ds)
        if (d.code == code) return true;
    return false;
}

} // namespace

TEST(ProfileView, BarFrontViewIsItsSideRectangle) {
    // 40 x 20 bar along X: front view (x right, z up) shows x 0..500, z 0..20.
    const auto a = profileAssembly(domain::rectangleBarOutline(40, 20).value(), 500);
    const View v = generateAssemblyView(a, ViewKind::Front, {});
    EXPECT_NEAR(v.bounds.min.x, 0, 1e-9);
    EXPECT_NEAR(v.bounds.max.x, 500, 1e-9);
    EXPECT_NEAR(v.bounds.min.y, 0, 1e-9);
    EXPECT_NEAR(v.bounds.max.y, 20, 1e-9);
    EXPECT_TRUE(hasHorizontal(v, 0, 500, 0));
    EXPECT_TRUE(hasHorizontal(v, 0, 500, 20));
    ASSERT_EQ(v.footprints.size(), 1u);
    EXPECT_EQ(v.footprints[0].partId, "rail/profile");
    EXPECT_TRUE(hasCode(v.diagnostics, "drawings.profile.approximate"));
}

TEST(ProfileView, EndViewShowsTheSectionOutline) {
    // Looking along -X from the right end (Right view: y right, z up): the 40 x 20 rectangle.
    const auto a = profileAssembly(domain::rectangleBarOutline(40, 20).value(), 500);
    const View v = generateAssemblyView(a, ViewKind::Right, {});
    EXPECT_NEAR(v.bounds.max.x - v.bounds.min.x, 40, 1e-9);
    EXPECT_NEAR(v.bounds.max.y - v.bounds.min.y, 20, 1e-9);
    EXPECT_TRUE(hasHorizontal(v, 0, 40, 0));
    EXPECT_TRUE(hasHorizontal(v, 0, 40, 20));
}

TEST(ProfileView, MitredTopViewShowsTheCut) {
    // Top view (x right, y up) of a 45 degree start mitre: the start cut runs from (0, 0) to (40, 40);
    // the long edge y = 0 spans 0..500, the short edge y = 40 spans 40..500.
    const auto a = profileAssembly(domain::rectangleBarOutline(40, 20).value(), 500, 45);
    const View v = generateAssemblyView(a, ViewKind::Top, {});
    EXPECT_TRUE(hasHorizontal(v, 0, 500, 0));
    EXPECT_TRUE(hasHorizontal(v, 40, 500, 40));
    bool diagonal = false;
    for (const auto& s : v.segments)
        if ((std::fabs(s.a.x) < 1e-6 && std::fabs(s.a.y) < 1e-6 && std::fabs(s.b.x - 40) < 1e-6 &&
             std::fabs(s.b.y - 40) < 1e-6) ||
            (std::fabs(s.b.x) < 1e-6 && std::fabs(s.b.y) < 1e-6 && std::fabs(s.a.x - 40) < 1e-6 &&
             std::fabs(s.a.y - 40) < 1e-6))
            diagonal = true;
    EXPECT_TRUE(diagonal);
}

TEST(ProfileView, RoundTubeHasSilhouetteLines) {
    // Tube d 25, wall 2, centre (12.5, 12.5): front view silhouettes at z = 0 and 25 (outer) and
    // 2 and 23 (bore); top view at y = 0 / 25 and 2 / 23 (arc end points there).
    const auto a = profileAssembly(domain::roundTubeOutline(25, 2).value(), 1000);
    const View front = generateAssemblyView(a, ViewKind::Front, {});
    for (const double z : {0.0, 25.0, 2.0, 23.0}) EXPECT_TRUE(hasHorizontal(front, 0, 1000, z)) << z;
    const View top = generateAssemblyView(a, ViewKind::Top, {});
    for (const double y : {0.0, 25.0, 2.0, 23.0}) EXPECT_TRUE(hasHorizontal(top, 0, 1000, y)) << y;
}

TEST(ProfileView, PictorialViewsNoteTheOmission) {
    auto a = profileAssembly(domain::rectangleBarOutline(40, 20).value(), 500);
    domain::Part shelf;
    shelf.id = domain::PartId("rail/shelf");
    shelf.name = "Shelf";
    shelf.length = 500;
    shelf.width = 300;
    shelf.thickness = 18;
    shelf.placement = geometry::Transform::translation({0, 0, 20});
    a.parts.push_back(shelf);
    PictorialViewOptions o;
    auto pv = generatePictorialView(a, o);
    ASSERT_TRUE(pv.ok()) << pv.error().message;
    EXPECT_TRUE(hasCode(pv.value().diagnostics, "drawings.pictorial.profile_omitted"));
}
