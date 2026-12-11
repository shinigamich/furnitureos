// SPDX-License-Identifier: AGPL-3.0-only
// Profile sections and profile parts in the JSON codecs and `.foslib` (ADR-0010).
#include "fos/domain/fixtures.hpp"
#include "fos/formats/codec.hpp"
#include "fos/formats/dxf_import.hpp"
#include "fos/formats/library.hpp"
#include "fos/formats/profile_import.hpp"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

using namespace fos;
using namespace fos::formats;
using ::testing::HasSubstr;

namespace {

domain::ProfileSection tube() {
    domain::ProfileSection s = domain::builtinProfileSections()[1]; // square tube 20 x 20 x 2
    s.pricePerMetre = 4.25;
    s.supplier = "Local metals";
    s.custom["note"] = "cut on the chop saw";
    return s;
}

domain::ProfilePart frameRail() {
    domain::ProfilePart p;
    p.id = domain::PartId("frame/top");
    p.name = "Top rail";
    p.section = domain::ProfileSectionId("prof.generic.tube_sq20x2");
    p.outline = domain::rectangularTubeOutline(20, 20, 2).value();
    p.length = 600;
    p.startCut = {45, domain::MitrePlane::Width};
    p.endCut = {-30, domain::MitrePlane::Height};
    p.placement = geometry::Transform::translation({10, 20, 700});
    return p;
}

} // namespace

TEST(ProfileCodec, SectionRoundTripIsLossless) {
    const auto s = tube();
    const Json j = toJson(s);
    EXPECT_EQ(j.at("outline").at("holes").size(), 1u);
    EXPECT_EQ(j.at("custom").at("origin"), "generic");
    auto back = profileSectionFromJson(j);
    ASSERT_TRUE(back) << back.error().message;
    EXPECT_EQ(back.value().id, s.id);
    EXPECT_EQ(back.value().outline, s.outline);
    EXPECT_EQ(back.value().pricePerMetre, 4.25);
    EXPECT_EQ(back.value().stockLength, 6000.0);
    EXPECT_EQ(back.value().custom, s.custom);
    EXPECT_EQ(toJson(back.value()), j);
}

TEST(ProfileCodec, SolidSectionHasNoHolesKeyAndArcsKeepTheirBulge) {
    const auto cornice = domain::builtinProfileSections()[5];
    const Json j = toJson(cornice);
    EXPECT_FALSE(j.at("outline").contains("holes"));
    EXPECT_TRUE(j.at("outline").at("outer").at(1).contains("bulge"));
    EXPECT_FALSE(j.at("outline").at("outer").at(0).contains("bulge"));
    auto back = profileSectionFromJson(j);
    ASSERT_TRUE(back);
    EXPECT_EQ(back.value().outline, cornice.outline);
}

TEST(ProfileCodec, UnknownSectionKeysArePreserved) {
    Json j = toJson(tube());
    j["futureKey"] = {1, 2};
    auto back = profileSectionFromJson(j);
    ASSERT_TRUE(back);
    EXPECT_EQ(back.value().custom.at("json:futureKey"), "[1,2]");
    EXPECT_EQ(toJson(back.value()).at("futureKey"), Json({1, 2}));
}

TEST(ProfileCodec, BadSectionsAreRefusedWithTheLocation) {
    Json clockwise = toJson(tube());
    std::reverse(clockwise["outline"]["outer"].begin(), clockwise["outline"]["outer"].end());
    auto r = profileSectionFromJson(clockwise, "/profileSections/0");
    ASSERT_FALSE(r);
    EXPECT_THAT(r.error().message, HasSubstr("/profileSections/0/outline"));
    EXPECT_THAT(r.error().message, HasSubstr("counter-clockwise"));

    Json negative = toJson(tube());
    negative["pricePerMetre"] = -1;
    EXPECT_FALSE(profileSectionFromJson(negative));
    Json noOutline = toJson(tube());
    noOutline.erase("outline");
    EXPECT_FALSE(profileSectionFromJson(noOutline));
    Json badHoleKey = toJson(tube());
    badHoleKey["outline"]["extra"] = 1;
    EXPECT_FALSE(profileSectionFromJson(badHoleKey));
}

TEST(ProfileCodec, PartRoundTripWithMitres) {
    const auto p = frameRail();
    const Json j = toJson(p);
    EXPECT_EQ(j.at("startCut").at("angle"), 45.0);
    EXPECT_FALSE(j.at("startCut").contains("plane")); // width is the default
    EXPECT_EQ(j.at("endCut").at("plane"), "height");
    auto back = profilePartFromJson(j);
    ASSERT_TRUE(back) << back.error().message;
    EXPECT_EQ(back.value().startCut, p.startCut);
    EXPECT_EQ(back.value().endCut, p.endCut);
    EXPECT_EQ(back.value().length, 600.0);
    EXPECT_EQ(back.value().outline, p.outline);
    EXPECT_EQ(toJson(back.value()), j);

    domain::ProfilePart square = p;
    square.startCut = {};
    square.endCut = {};
    const Json sj = toJson(square);
    EXPECT_FALSE(sj.contains("startCut"));
    EXPECT_FALSE(sj.contains("endCut"));
}

TEST(ProfileCodec, PartDecodingValidatesTheMitres) {
    Json j = toJson(frameRail());
    j["length"] = 15.0; // 45 degrees over 20 mm already removes 20 mm
    auto r = profilePartFromJson(j, "/assemblies/0/profiles/0");
    ASSERT_FALSE(r);
    EXPECT_THAT(r.error().message, HasSubstr("mitres meet"));
    Json bad = toJson(frameRail());
    bad["endCut"]["plane"] = "diagonal";
    EXPECT_FALSE(profilePartFromJson(bad));
    Json steep = toJson(frameRail());
    steep["startCut"]["angle"] = 85.0;
    EXPECT_FALSE(profilePartFromJson(steep));
}

TEST(ProfileCodec, ModelWritesProfileKeysOnlyWhenPresent) {
    domain::Model plain = domain::fixtures::basicCabinet();
    const Json before = toJson(plain);
    EXPECT_FALSE(before.contains("profileSections"));
    EXPECT_FALSE(before.at("assemblies").at(0).contains("profiles"));

    domain::Model m = plain;
    m.profileSections.push_back(tube());
    m.assemblies.at(0).profiles.push_back(frameRail());
    const Json j = toJson(m);
    ASSERT_TRUE(j.contains("profileSections"));
    ASSERT_TRUE(j.at("assemblies").at(0).contains("profiles"));
    auto back = modelFromJson(j);
    ASSERT_TRUE(back) << back.error().message;
    EXPECT_EQ(back.value().profileSections.size(), 1u);
    EXPECT_EQ(back.value().assemblies.at(0).profiles.size(), 1u);
    EXPECT_EQ(toJson(back.value()), j);

    // A profile may not reuse a part id of its assembly.
    domain::Model clash = m;
    clash.assemblies.at(0).profiles.at(0).id = clash.assemblies.at(0).parts.at(0).id;
    auto refused = modelFromJson(toJson(clash));
    ASSERT_FALSE(refused);
    EXPECT_THAT(refused.error().message, HasSubstr("already used by a part"));
    domain::Model twice = m;
    twice.profileSections.push_back(tube());
    EXPECT_FALSE(modelFromJson(toJson(twice)));
}

TEST(ProfileCodec, LibraryCarriesSectionsAndMergesThem) {
    Library lib = libraryOf(domain::fixtures::basicCabinet());
    EXPECT_FALSE(libraryToJson(lib).contains("profileSections"));
    lib.profileSections.push_back(tube());
    const Json j = libraryToJson(lib);
    ASSERT_TRUE(j.contains("profileSections"));
    auto back = libraryFromJson(j);
    ASSERT_TRUE(back) << back.error().message;
    ASSERT_EQ(back.value().profileSections.size(), 1u);
    EXPECT_TRUE(back.value().extra.empty());

    Library target;
    target.profileSections.push_back(tube());
    auto report = mergeLibrary(target, lib, ConflictPolicy::RenameWithNewId, [] { return std::string("prof.copy"); });
    ASSERT_TRUE(report);
    ASSERT_EQ(target.profileSections.size(), 2u);
    EXPECT_EQ(target.profileSections[1].id.str(), "prof.copy");
    EXPECT_EQ(report.value().entries.back().category, LibraryCategory::ProfileSection);
    EXPECT_STREQ(toString(LibraryCategory::ProfileSection), "profile section");
}

TEST(ProfileImport, LargestLoopIsTheOutlineInnerLoopsAreHoles) {
    // A 30 x 50 rectangle at (100, 200) with a 10 x 10 window: a hollow section.
    std::vector<geometry::Contour> loops;
    loops.push_back(geometry::translated(geometry::rectangleContour(10, 10), {110, 210}));
    loops.push_back(geometry::translated(geometry::rectangleContour(30, 50), {100, 200}));
    auto r = importProfileOutline(loops);
    ASSERT_TRUE(r) << r.error().message;
    const auto& o = r.value().outline;
    EXPECT_EQ(o.holes.size(), 1u);
    const auto b = domain::sectionBounds(o);
    EXPECT_NEAR(b.min.x, 0.0, 1e-9);
    EXPECT_NEAR(b.max.y, 50.0, 1e-9);
    EXPECT_NEAR(domain::sectionArea(o), 1500.0 - 100.0, 1e-9);
    EXPECT_FALSE(importProfileOutline({}));
}
