// SPDX-License-Identifier: AGPL-3.0-only
// Profile parts (ADR-0010): section builders, areas, end cuts, validation.
#include "fos/core/units.hpp"
#include "fos/domain/model.hpp"
#include "fos/domain/profile.hpp"

#include <gtest/gtest.h>

#include <cmath>

using namespace fos;
using namespace fos::domain;

namespace {

ProfilePart bar(double length, ProfileEndCut start = {}, ProfileEndCut end = {}) {
    ProfilePart p;
    p.id = PartId("p1");
    p.name = "Rail";
    p.section = ProfileSectionId("bar");
    p.outline = rectangleBarOutline(40, 20).value();
    p.length = length;
    p.startCut = start;
    p.endCut = end;
    return p;
}

} // namespace

TEST(ProfileSection, AreasOfTheBuildersAreExact) {
    EXPECT_NEAR(sectionArea(rectangleBarOutline(40, 20).value()), 800.0, 1e-9);
    // 20 x 20 outside, 16 x 16 inside: 400 - 256.
    EXPECT_NEAR(sectionArea(rectangularTubeOutline(20, 20, 2).value()), 144.0, 1e-9);
    // pi * (12.5^2 - 10.5^2) = 46 pi.
    EXPECT_NEAR(sectionArea(roundTubeOutline(25, 2).value()), 46.0 * core::kPi, 1e-9);
    EXPECT_NEAR(sectionArea(roundTubeOutline(25, 0).value()), 156.25 * core::kPi, 1e-9);
    // 30 x 3 leg + 27 x 3 leg.
    EXPECT_NEAR(sectionArea(angleOutline(30, 30, 3).value()), 171.0, 1e-9);
    // Quarter disc: pi * 20^2 / 4.
    EXPECT_NEAR(sectionArea(quarterRoundOutline(20).value()), 100.0 * core::kPi, 1e-9);
    // 60 x 60 minus the quarter disc of the cove, r = 60 - 15 = 45.
    EXPECT_NEAR(sectionArea(coveCorniceOutline(60, 60, 15).value()), 3600.0 - 506.25 * core::kPi, 1e-9);
}

TEST(ProfileSection, BuildersStartAtTheOrigin) {
    for (const auto& s : builtinProfileSections()) {
        SCOPED_TRACE(s.id.str());
        EXPECT_TRUE(validateProfileSection(s)) << validateProfileSection(s).error().message;
        const auto b = sectionBounds(s.outline);
        EXPECT_NEAR(b.min.x, 0.0, 1e-9);
        EXPECT_NEAR(b.min.y, 0.0, 1e-9);
        EXPECT_EQ(s.custom.at("origin"), "generic");
        EXPECT_EQ(s.pricePerMetre, 0.0); // generic: unpriced
    }
    const auto cornice = coveCorniceOutline(60, 80, 15).value();
    const auto b = sectionBounds(cornice);
    EXPECT_NEAR(b.max.x, 60.0, 1e-9);
    EXPECT_NEAR(b.max.y, 80.0, 1e-9);
    const auto tube = roundTubeOutline(25, 2).value();
    EXPECT_NEAR(sectionBounds(tube).max.x, 25.0, 1e-9);
    EXPECT_EQ(builtinProfileSections().size(), 6u);
}

TEST(ProfileSection, BuildersRefuseImpossibleSizes) {
    EXPECT_FALSE(rectangleBarOutline(0, 20));
    EXPECT_FALSE(rectangularTubeOutline(20, 20, 10)); // 2 * wall = width
    EXPECT_FALSE(roundTubeOutline(25, 12.5));
    EXPECT_FALSE(angleOutline(30, 30, 30));
    EXPECT_FALSE(quarterRoundOutline(-1));
    EXPECT_FALSE(coveCorniceOutline(60, 40, 15)); // height 40 <= cove radius 45
    EXPECT_FALSE(coveCorniceOutline(15, 60, 15)); // no cove left
    EXPECT_FALSE(rectangleBarOutline(std::nan(""), 20));
}

TEST(ProfileSection, OutlineValidationFindsBadHoles) {
    ProfileOutline o = rectangularTubeOutline(20, 20, 2).value();
    EXPECT_TRUE(validateProfileOutline(o));
    ProfileOutline outside = o;
    outside.holes[0] = geometry::translated(geometry::rectangleContour(5, 5), {30, 30});
    EXPECT_FALSE(validateProfileOutline(outside));
    ProfileOutline touching = o;
    touching.holes[0] = geometry::rectangleContour(10, 10); // shares the corner (0,0)
    EXPECT_FALSE(validateProfileOutline(touching));
    ProfileOutline overlapping = o;
    overlapping.holes.push_back(geometry::translated(geometry::rectangleContour(4, 4), {5, 5}));
    EXPECT_FALSE(validateProfileOutline(overlapping));
    ProfileOutline clockwise{geometry::reversed(geometry::rectangleContour(10, 10)), {}};
    const auto r = validateProfileOutline(clockwise);
    ASSERT_FALSE(r);
    EXPECT_NE(r.error().message.find("counter-clockwise"), std::string::npos);

    ProfileSection s;
    s.id = ProfileSectionId("x");
    s.name = "X";
    s.outline = o;
    s.stockLength = -1;
    EXPECT_FALSE(validateProfileSection(s));
    s.stockLength = 6000;
    s.pricePerMetre = -2;
    EXPECT_FALSE(validateProfileSection(s));
    s.pricePerMetre = 3.5;
    EXPECT_TRUE(validateProfileSection(s));
    s.name.clear();
    EXPECT_FALSE(validateProfileSection(s));
}

TEST(ProfilePart, SquareEndsKeepTheFullLength) {
    const ProfilePart p = bar(500);
    EXPECT_TRUE(validateProfilePart(p));
    EXPECT_NEAR(profileShortLength(p), 500.0, 1e-12);
    EXPECT_NEAR(profileStartX(p, {40, 20}), 0.0, 1e-12);
    EXPECT_NEAR(profileEndX(p, {0, 0}), 500.0, 1e-12);
    const auto b = p.localBounds();
    EXPECT_NEAR(b.max.x, 500.0, 1e-12);
    EXPECT_NEAR(b.max.y, 40.0, 1e-12);
    EXPECT_NEAR(b.max.z, 20.0, 1e-12);
}

TEST(ProfilePart, FortyFiveDegreeFrameMitres) {
    // Picture-frame piece: 40 mm wide, 500 mm at the long (u = 0) edge, +45 at both ends.
    // Each end loses tan 45 * 40 = 40 mm at the u = 40 edge: short edge = 500 - 80 = 420.
    const ProfilePart p = bar(500, {45, MitrePlane::Width}, {45, MitrePlane::Width});
    EXPECT_TRUE(validateProfilePart(p));
    EXPECT_NEAR(profileStartX(p, {0, 0}), 0.0, 1e-9);
    EXPECT_NEAR(profileStartX(p, {40, 0}), 40.0, 1e-9);
    EXPECT_NEAR(profileStartX(p, {10, 20}), 10.0, 1e-9); // v does not matter for a Width mitre
    EXPECT_NEAR(profileEndX(p, {40, 7}), 460.0, 1e-9);
    EXPECT_NEAR(profileShortLength(p), 420.0, 1e-9);
    // Long point on the other side (negative angle): the u = 40 edge stays 500 long.
    const ProfilePart q = bar(500, {-45, MitrePlane::Width}, {0, MitrePlane::Width});
    EXPECT_NEAR(profileStartX(q, {40, 0}), 0.0, 1e-9);
    EXPECT_NEAR(profileStartX(q, {0, 0}), 40.0, 1e-9);
    EXPECT_NEAR(profileShortLength(q), 460.0, 1e-9);
}

TEST(ProfilePart, HeightMitreUsesTheSectionHeight) {
    // 30 degrees over the 20 mm height: setback tan 30 * 20 = 11.5470054 at v = 20.
    const ProfilePart p = bar(300, {}, {30, MitrePlane::Height});
    EXPECT_NEAR(profileEndX(p, {0, 20}), 300.0 - std::tan(core::degToRad(30.0)) * 20.0, 1e-9);
    EXPECT_NEAR(profileEndX(p, {40, 0}), 300.0, 1e-9);
    EXPECT_NEAR(profileShortLength(p), 300.0 - 11.547005383792516, 1e-9);
}

TEST(ProfilePart, ValidationRefusesBadParts) {
    EXPECT_FALSE(validateProfilePart(bar(0)));
    EXPECT_FALSE(validateProfilePart(bar(std::nan(""))));
    // 60 mm long with two 45-degree mitres over 40 mm: short side 60 - 80 < 0.
    const auto crossing = validateProfilePart(bar(60, {45, MitrePlane::Width}, {45, MitrePlane::Width}));
    ASSERT_FALSE(crossing);
    EXPECT_NE(crossing.error().message.find("mitres meet"), std::string::npos);
    EXPECT_TRUE(validateProfilePart(bar(81, {45, MitrePlane::Width}, {45, MitrePlane::Width})));
    EXPECT_FALSE(validateProfilePart(bar(500, {81, MitrePlane::Width}, {})));
    ProfilePart noId = bar(500);
    noId.id = PartId();
    EXPECT_FALSE(validateProfilePart(noId));
    ProfilePart skew = bar(500);
    skew.placement.xAxis = {1, 1, 0};
    EXPECT_FALSE(validateProfilePart(skew));
}

TEST(ProfilePart, AssemblyBoundsIncludeProfiles) {
    Assembly a;
    ProfilePart post = bar(720);
    // Vertical post: profile X -> assembly Z, u -> X, v -> Y.
    post.placement.xAxis = {0, 0, 1};
    post.placement.yAxis = {1, 0, 0};
    post.placement.zAxis = {0, 1, 0};
    post.placement.origin = {100, 50, 0};
    ASSERT_TRUE(post.placement.isRigid());
    a.profiles.push_back(post);
    const auto b = a.bounds();
    EXPECT_NEAR(b.min.x, 100.0, 1e-9);
    EXPECT_NEAR(b.max.x, 140.0, 1e-9);
    EXPECT_NEAR(b.min.y, 50.0, 1e-9);
    EXPECT_NEAR(b.max.y, 70.0, 1e-9);
    EXPECT_NEAR(b.max.z, 720.0, 1e-9);
    EXPECT_NE(a.findProfile(PartId("p1")), nullptr);
    EXPECT_EQ(a.findPart(PartId("p1")), nullptr);
}
