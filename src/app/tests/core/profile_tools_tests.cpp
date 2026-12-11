// SPDX-License-Identifier: AGPL-3.0-only
// Profile parts in the application (ADR-0010): section choices, Add profile, Properties edits,
// the section form of the library editor, DXF import and the profile cutting rows.
#include "fos/app/edit_tools.hpp"
#include "fos/app/library_editor.hpp"
#include "fos/app/placement_fields.hpp"
#include "fos/app/profile_tools.hpp"
#include "fos/project/profile_item.hpp"
#include "test_support.hpp"

#include <cmath>
#include <fstream>
#include <numbers>

namespace fos::app::test {
namespace {

constexpr const char* kBar = "prof.generic.bar40x20";
constexpr const char* kRoundTube = "prof.generic.tube_round25x2";

AddProfileRequest bar(double length, geometry::Vec3 at = {}, ProfileRun run = ProfileRun::AlongX) {
    AddProfileRequest r;
    r.sectionId = kBar;
    r.length = length;
    r.position = at;
    r.run = run;
    return r;
}

void expectBox(const geometry::Aabb& box, geometry::Vec3 min, geometry::Vec3 max) {
    EXPECT_NEAR(box.min.x, min.x, 1e-9);
    EXPECT_NEAR(box.min.y, min.y, 1e-9);
    EXPECT_NEAR(box.min.z, min.z, 1e-9);
    EXPECT_NEAR(box.max.x, max.x, 1e-9);
    EXPECT_NEAR(box.max.y, max.y, 1e-9);
    EXPECT_NEAR(box.max.z, max.z, 1e-9);
}

TEST(ProfileTools, ChoicesListTheLibraryThenTheMissingBuiltins) {
    Session s;
    ASSERT_TRUE(s.project().libraries.profileSections.empty());
    auto choices = profileSectionChoices(s.project());
    ASSERT_EQ(choices.size(), 6u);
    EXPECT_EQ(choices.front().id, kBar);
    EXPECT_FALSE(choices.front().inLibrary);

    ASSERT_TRUE(applyAddProfile(s, bar(500)).ok());
    choices = profileSectionChoices(s.project());
    ASSERT_EQ(choices.size(), 6u); // the used built-in moved into the library, listed first
    EXPECT_EQ(choices.front().id, kBar);
    EXPECT_TRUE(choices.front().inLibrary);
    EXPECT_FALSE(choices[1].inLibrary);
    EXPECT_FALSE(profileSectionById(s.project(), "nope").has_value());
}

// Bar 40 (u) x 20 (v), 500 long along X at (100, 50, 720): box (100, 50, 720) - (600, 90, 740).
TEST(ProfileTools, AddAlongXCopiesTheBuiltinInOneUndoStep) {
    Session s;
    const auto plan = planAddProfile(s.project(), bar(500, {100, 50, 720}));
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    expectBox(plan.value().box, {100, 50, 720}, {600, 90, 740});
    ASSERT_TRUE(plan.value().addedSection.has_value());
    EXPECT_EQ(plan.value().item.id.str(), "profile1");
    EXPECT_EQ(plan.value().item.partId.str(), "profile1/profile");
    EXPECT_EQ(plan.value().item.name, "Profile");

    const auto id = applyAddProfile(s, bar(500, {100, 50, 720}));
    ASSERT_TRUE(id.ok()) << id.error().message;
    EXPECT_EQ(id.value(), "profile1");
    EXPECT_EQ(s.selection().itemId, "profile1");
    EXPECT_EQ(s.project().libraries.profileSections.size(), 1u);
    const auto box = itemBounds(*s.resolved(), "profile1");
    ASSERT_TRUE(box.has_value());
    expectBox(*box, {100, 50, 720}, {600, 90, 740});

    // Second one: the section is already there; the default name counts on.
    const auto second = planAddProfile(s.project(), bar(300));
    ASSERT_TRUE(second.ok());
    EXPECT_FALSE(second.value().addedSection.has_value());
    EXPECT_EQ(second.value().item.id.str(), "profile2");
    EXPECT_EQ(second.value().item.name, "Profile 2");

    ASSERT_TRUE(s.undo().ok()); // item and section together
    EXPECT_TRUE(s.project().items.empty());
    EXPECT_TRUE(s.project().libraries.profileSections.empty());
}

// Along Z: length up, u along +X, v along +Y -> 40 x 20 x 500. Along Y: u along -X -> 40 x 500 x 20.
TEST(ProfileTools, RunDirectionsTurnTheBox) {
    Session s;
    const auto up = planAddProfile(s.project(), bar(500, {10, 20, 30}, ProfileRun::AlongZ));
    ASSERT_TRUE(up.ok());
    expectBox(up.value().box, {10, 20, 30}, {50, 40, 530});
    const auto deep = planAddProfile(s.project(), bar(500, {0, 0, 0}, ProfileRun::AlongY));
    ASSERT_TRUE(deep.ok());
    expectBox(deep.value().box, {0, 0, 0}, {40, 500, 20});
    // The rotations are proper (right-handed) frames.
    for (const auto run : {ProfileRun::AlongX, ProfileRun::AlongY, ProfileRun::AlongZ}) {
        const auto t = profileRunRotation(run);
        const auto z = geometry::cross(t.xAxis, t.yAxis);
        EXPECT_NEAR(geometry::length(z - t.zAxis), 0, 1e-12);
    }
}

TEST(ProfileTools, AddRefusesUnknownSectionsAndBadCuts) {
    Session s;
    AddProfileRequest r = bar(500);
    r.sectionId = "missing";
    EXPECT_EQ(planAddProfile(s.project(), r).error().code, core::ErrorCode::NotFound);
    EXPECT_FALSE(planAddProfile(s.project(), bar(0)).ok());
    // 45/45 mitres across the 40 mm width set back 40 mm at each end: a 60 mm piece fails, 81 fits.
    r = bar(60);
    r.startCut = {45, domain::MitrePlane::Width};
    r.endCut = {45, domain::MitrePlane::Width}; // both long points on the u = 0 side
    const auto refused = planAddProfile(s.project(), r);
    ASSERT_FALSE(refused.ok());
    EXPECT_NE(refused.error().message.find("mitres meet"), std::string::npos) << refused.error().message;
    r.length = 81;
    EXPECT_TRUE(planAddProfile(s.project(), r).ok());
    EXPECT_TRUE(s.project().items.empty()); // planning changes nothing
}

TEST(ProfileTools, EditToABuiltinAddsItInTheSameStep) {
    Session s;
    ASSERT_TRUE(applyAddProfile(s, bar(500)).ok());
    project::ProfileItem edited = *s.project().findItem("profile1")->profile();
    edited.section = domain::ProfileSectionId(kRoundTube);
    edited.length = 750;
    const auto command = editProfileCommand(s.project(), "profile1", edited);
    ASSERT_TRUE(command.ok()) << command.error().message;
    ASSERT_TRUE(s.execute(command.value()).ok());
    EXPECT_EQ(s.project().libraries.profileSections.size(), 2u);
    EXPECT_EQ(s.project().findItem("profile1")->profile()->section.str(), kRoundTube);
    const auto box = itemBounds(*s.resolved(), "profile1");
    ASSERT_TRUE(box.has_value());
    EXPECT_NEAR(box->max.x - box->min.x, 750, 1e-9);
    EXPECT_NEAR(box->max.y - box->min.y, 25, 1e-9);

    ASSERT_TRUE(s.undo().ok());
    EXPECT_EQ(s.project().libraries.profileSections.size(), 1u);
    EXPECT_EQ(s.project().findItem("profile1")->profile()->section.str(), kBar);

    edited.section = domain::ProfileSectionId("nope");
    EXPECT_EQ(editProfileCommand(s.project(), "profile1", edited).error().code, core::ErrorCode::NotFound);
    EXPECT_EQ(editProfileCommand(s.project(), "zzz", edited).error().code, core::ErrorCode::NotFound);
}

TEST(ProfileTools, PlacementFieldsTurnAndLengthenProfiles) {
    Session s;
    ASSERT_TRUE(applyAddProfile(s, bar(500)).ok());
    const auto view = placementView(s.project(), *s.resolved(), "profile1");
    ASSERT_TRUE(view.has_value());
    EXPECT_TRUE(view->profile);
    EXPECT_FALSE(view->freePanel);
    EXPECT_DOUBLE_EQ(view->length, 500);
    ASSERT_TRUE(applyPlacementInput(s, "profile1", PlacementField::Length, QStringLiteral("650")).ok());
    EXPECT_DOUBLE_EQ(s.project().findItem("profile1")->profile()->length, 650);
    EXPECT_FALSE(applyPlacementInput(s, "profile1", PlacementField::Width, QStringLiteral("30")).ok());
    // Turned 90 degrees about X about the box centre: the 40 x 20 section stands 20 x 40.
    ASSERT_TRUE(applyPlacementInput(s, "profile1", PlacementField::RotateX, QStringLiteral("90")).ok());
    const auto box = itemBounds(*s.resolved(), "profile1");
    ASSERT_TRUE(box.has_value());
    EXPECT_NEAR(box->max.y - box->min.y, 20, 1e-9);
    EXPECT_NEAR(box->max.z - box->min.z, 40, 1e-9);
}

// Areas: tube 40 x 20 wall 2 = 800 - 36 x 16 = 224; angle 30 x 30 x 3 = 90 + 81 = 171; round tube
// d 25 wall 2 = pi (12.5^2 - 10.5^2) = 46 pi; cornice 60 x 60 back 15: 3600 - pi 45^2 / 4.
TEST(ProfileTools, ParametricShapesUseTheDomainBuilders) {
    const auto area = [](ProfileShapeInput in) { return domain::sectionArea(profileShapeOutline(in).value()); };
    EXPECT_NEAR(area({ProfileShapeKind::RectangleBar, 40, 20, 0}), 800, 1e-9);
    EXPECT_NEAR(area({ProfileShapeKind::RectangularTube, 40, 20, 2}), 224, 1e-9);
    EXPECT_NEAR(area({ProfileShapeKind::Angle, 30, 30, 3}), 171, 1e-9);
    EXPECT_NEAR(area({ProfileShapeKind::RoundTube, 25, 0, 2}), 46 * std::numbers::pi, 1e-6);
    EXPECT_NEAR(area({ProfileShapeKind::Cornice, 60, 60, 15}), 3600 - std::numbers::pi * 2025 / 4, 1e-6);
    EXPECT_NEAR(area({ProfileShapeKind::QuarterRound, 20, 0, 0}), std::numbers::pi * 100, 1e-6);
    EXPECT_FALSE(profileShapeOutline({ProfileShapeKind::RectangularTube, 40, 20, 10}).ok()); // 2 x wall = height
    EXPECT_EQ(profileShapeValues(ProfileShapeKind::RoundTube), (std::vector<char>{'a', 'c'}));
    EXPECT_EQ(ProfileText::shapeValueLabels(ProfileShapeKind::QuarterRound).size(), 3);
    EXPECT_EQ(ProfileText::sectionSummary(profileShapeOutline({ProfileShapeKind::RectangularTube, 40, 20, 2}).value()),
              QStringLiteral("40 × 20 mm, area 224.0 mm², 1 hole(s)"));
}

TEST(ProfileTools, SectionFormValidatesAndApplies) {
    Session s;
    domain::ProfileSection section = newProfileSection(s.project());
    EXPECT_EQ(section.id.str(), "section1");
    EXPECT_EQ(section.name, "New profile section");
    EXPECT_NEAR(domain::sectionArea(section.outline), 800, 1e-9);
    EXPECT_TRUE(validateProfileSectionForm(s.project(), section, true).isEmpty());

    domain::ProfileSection bad = section;
    bad.name = " ";
    bad.stockLength = -1;
    bad.pricePerMetre = std::nan("");
    EXPECT_EQ(validateProfileSectionForm(s.project(), bad, true).size(), 3);
    bad = section;
    bad.outline = {};
    EXPECT_EQ(validateProfileSectionForm(s.project(), bad, true).size(), 1); // the domain's message

    section.stockLength = 3000;
    section.pricePerMetre = 4.5;
    EXPECT_TRUE(applyProfileSection(s, section, true).isEmpty());
    ASSERT_EQ(s.project().libraries.profileSections.size(), 1u);
    EXPECT_DOUBLE_EQ(s.project().libraries.profileSections[0].pricePerMetre, 4.5);
    EXPECT_FALSE(validateProfileSectionForm(s.project(), section, true).isEmpty()); // id now taken
    EXPECT_TRUE(validateProfileSectionForm(s.project(), section, false).isEmpty());

    const auto builtin = profileSectionById(s.project(), kBar).value();
    const auto copy = duplicateProfileSection(s.project(), builtin);
    EXPECT_EQ(copy.id.str(), std::string(kBar) + "-copy");
    EXPECT_EQ(copy.custom.count("origin"), 0u);
    EXPECT_EQ(copy.outline, builtin.outline);
}

TEST(ProfileTools, LibraryRowsAndRemovalKnowTheUsers) {
    Session s;
    ASSERT_TRUE(applyAddProfile(s, bar(500)).ok());
    const auto rows = libraryRows(s.project(), LibraryCategory::ProfileSection);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].id, kBar);
    EXPECT_EQ(rows[0].usedBy, std::vector<std::string>{"profile1"});
    const auto refused = removeLibraryEntry(s, LibraryCategory::ProfileSection, kBar);
    ASSERT_EQ(refused.size(), 1);
    EXPECT_TRUE(refused.front().contains(QStringLiteral("profile1"))) << refused.front().toStdString();
    EXPECT_EQ(projectLibrary(s.project()).profileSections.size(), 1u);
    ASSERT_TRUE(s.deleteItem("profile1").ok());
    EXPECT_TRUE(removeLibraryEntry(s, LibraryCategory::ProfileSection, kBar).isEmpty());
    EXPECT_TRUE(s.project().libraries.profileSections.empty());
}

TEST(ProfileTools, ImportsADxfOutlineWithAHole) {
    TempDir dir;
    const auto path = dir.path / "section.dxf";
    {
        std::ofstream out(path);
        out << "0\nSECTION\n2\nHEADER\n9\n$INSUNITS\n70\n4\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n"
            << "0\nLWPOLYLINE\n8\n0\n90\n4\n70\n1\n10\n100\n20\n200\n10\n130\n20\n200\n10\n130\n20\n210\n10\n100\n20\n210\n"
            << "0\nCIRCLE\n8\n0\n10\n115\n20\n205\n40\n3\n"
            << "0\nENDSEC\n0\nEOF\n";
    }
    const auto r = importProfileSectionDxf(path);
    ASSERT_TRUE(r.ok()) << r.error().message;
    // 30 x 10 moved to the origin, minus a d 6 hole: 300 - 9 pi.
    const auto& outline = r.value().outline;
    EXPECT_EQ(outline.holes.size(), 1u);
    EXPECT_NEAR(domain::sectionArea(outline), 300 - 9 * std::numbers::pi, 1e-6);
    const auto box = domain::sectionBounds(outline);
    EXPECT_NEAR(box.min.x, 0, 1e-9);
    EXPECT_NEAR(box.max.x, 30, 1e-9);
    EXPECT_NEAR(box.max.y, 10, 1e-9);
    EXPECT_FALSE(importProfileSectionDxf(dir.path / "missing.dxf").ok());
}

// 500 + 600 + 700 = 1800 mm on one 6000 mm bar (generic kerf 3): utilisation 30 %, lower bound 1.
TEST(ProfileTools, CuttingRowsSummariseThePlans) {
    Session s;
    for (double length : {500.0, 600.0, 700.0}) ASSERT_TRUE(applyAddProfile(s, bar(length)).ok());
    const auto report = projectProfileCutting(s.project(), *s.resolved());
    ASSERT_TRUE(report.ok()) << report.error().message;
    const auto rows = profileCuttingRows(report.value());
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].section, "Rectangle bar 40 x 20 (generic)");
    EXPECT_EQ(rows[0].pieces, 3);
    EXPECT_DOUBLE_EQ(rows[0].stockLength, 6000);
    EXPECT_TRUE(rows[0].planned);
    EXPECT_EQ(rows[0].bars, 1);
    EXPECT_EQ(rows[0].lowerBound, 1);
    EXPECT_TRUE(rows[0].provenMinimal);
    EXPECT_NEAR(rows[0].utilisationPct, 30, 1e-9);
    EXPECT_EQ(rows[0].unplaced, 0);
    EXPECT_EQ(rows[0].problems, 0);
    EXPECT_DOUBLE_EQ(rows[0].cost, 0); // generic sections carry no price
}

} // namespace
} // namespace fos::app::test
