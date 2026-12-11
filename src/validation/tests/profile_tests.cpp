// SPDX-License-Identifier: AGPL-3.0-only
/// Profile parts (ADR-0010): invalid profiles and bounding-box interference with panels and
/// other profiles. Expected depths derived by hand from the box extents.
#include "test_support.hpp"

#include "fos/domain/profile.hpp"

using namespace fos;
using namespace fos::validation;
using namespace fos::validation::test;
using geometry::Transform;

namespace {

/// A 40 x 20 bar of `length` (x 0..length, y 0..40, z 0..20 in its frame).
domain::ProfilePart bar(const std::string& id, double length, Transform placement = {}) {
    domain::ProfilePart p;
    p.id = domain::PartId(id);
    p.name = "Bar " + id;
    p.section = domain::ProfileSectionId("prof.generic.bar40x20");
    p.outline = domain::rectangleBarOutline(40, 20).value();
    p.length = length;
    p.placement = placement;
    return p;
}

domain::Part cube(const std::string& id, double x, double y, double z, double size = 100) {
    return board(id, size, size, Transform::translation({x, y, z}), "mat.pb18", size);
}

domain::Model withProfiles(std::vector<domain::Part> parts, std::vector<domain::ProfilePart> profiles) {
    domain::Model m = libraryModel(std::move(parts));
    m.assemblies[0].profiles = std::move(profiles);
    return m;
}

} // namespace

TEST(ProfileValidation, OverlapWithAPanelIsAWarning) {
    // Bar x 0..500, y 0..40, z 0..20; cube x 450..550, y 0..100, z 0..100: overlaps 50 / 40 / 20.
    const auto r = validateModel(withProfiles({cube("c", 450, 0, 0)}, {bar("rail", 500)}));
    const Finding f = only(r, "validation.profile.interference");
    EXPECT_EQ(f.severity, core::Severity::Warning);
    EXPECT_EQ(f.partId, "rail");
    EXPECT_NE(f.message.find("by 20 mm along Z"), std::string::npos) << f.message;
    EXPECT_NE(f.message.find("bounding boxes"), std::string::npos) << f.message;
    EXPECT_EQ(count(r, "validation.profile.invalid"), 0u);
}

TEST(ProfileValidation, TouchingPanelsAreAccepted) {
    const auto r = validateModel(withProfiles({cube("c", 500, 0, 0)}, {bar("rail", 500)}));
    EXPECT_EQ(count(r, "validation.profile.interference"), 0u) << toText(r);
}

TEST(ProfileValidation, CrossingProfilesAreReported) {
    // Post standing up: profile X -> world Z, section u -> world X, v -> world Y, at x = 200:
    // x 200..240, y 0..20, z 0..720 against the rail x 0..500, y 0..40, z 0..20 -> 40 / 20 / 20.
    const Transform up = Transform::fromAxes({0, 0, 1}, {1, 0, 0}, {200, 0, 0});
    const auto r = validateModel(withProfiles({}, {bar("rail", 500), bar("post", 720, up)}));
    const Finding f = only(r, "validation.profile.interference");
    EXPECT_NE(f.message.find("by 20 mm"), std::string::npos) << f.message;
    // Moved clear of the rail (z from 20): no finding.
    const Transform above = Transform::fromAxes({0, 0, 1}, {1, 0, 0}, {200, 0, 20});
    EXPECT_EQ(count(validateModel(withProfiles({}, {bar("rail", 500), bar("post", 720, above)})),
                    "validation.profile.interference"),
              0u);
}

TEST(ProfileValidation, InvalidProfileIsAnError) {
    domain::ProfilePart crossed = bar("short", 60);
    crossed.startCut.angle = 45;
    crossed.endCut.angle = 45; // 60 - 2 x 40 < 0: the mitres cross
    const auto r = validateModel(withProfiles({}, {crossed}));
    const Finding f = only(r, "validation.profile.invalid");
    EXPECT_EQ(f.severity, core::Severity::Error);
    EXPECT_NE(f.message.find("mitres meet"), std::string::npos) << f.message;
}
