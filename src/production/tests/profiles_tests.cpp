// SPDX-License-Identifier: AGPL-3.0-only
// Profile bill and profile quote lines (ADR-0010). Expected values derived by hand.
#include "fos/production/job_pack.hpp"
#include "fos/production/profiles.hpp"
#include "fos/production/quote.hpp"
#include "profile_models.hpp"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

using namespace fos;
using namespace fos::production;
using fos::production::testing::profileModel;
using ::testing::HasSubstr;

namespace {
bool hasCode(const core::Diagnostics& ds, const std::string& code) {
    for (const auto& d : ds)
        if (d.code == code) return true;
    return false;
}
} // namespace

TEST(ProfileBill, GroupsIdenticalPiecesAndTotalsMetres) {
    const ProfileBill bill = profileBill(profileModel());
    ASSERT_EQ(bill.pieces.size(), 5u);
    // Tube first (library order), longest first: 720 post, 600 rails, 400 stiles.
    EXPECT_EQ(bill.pieces[0].length, 720.0);
    EXPECT_EQ(bill.pieces[0].quantity, 1);
    EXPECT_EQ(bill.pieces[1].length, 600.0);
    EXPECT_EQ(bill.pieces[1].quantity, 2);
    EXPECT_EQ(bill.pieces[1].names, (std::vector<std::string>{"Rail"}));
    EXPECT_EQ(bill.pieces[1].partIds, (std::vector<std::string>{"frame/top", "frame/bottom"}));
    // 45 degrees over the 20 mm tube at both ends: 600 - 2 * 20.
    EXPECT_NEAR(bill.pieces[1].shortLength, 560.0, 1e-9);
    EXPECT_NEAR(bill.pieces[1].totalLengthM, 1.2, 1e-12);
    EXPECT_EQ(bill.pieces[2].length, 400.0);
    // Cornice: 1200 x 2, then the 650 return (45 over the 60 mm projection: short 590).
    EXPECT_EQ(bill.pieces[3].length, 1200.0);
    EXPECT_EQ(bill.pieces[3].quantity, 2);
    EXPECT_NEAR(bill.pieces[4].shortLength, 590.0, 1e-9);

    ASSERT_EQ(bill.sections.size(), 2u);
    const ProfileSectionRow& tube = bill.sections[0];
    EXPECT_EQ(tube.pieces, 5);
    EXPECT_NEAR(tube.totalLengthM, 2.72, 1e-12); // 720 + 2*600 + 2*400
    EXPECT_EQ(tube.barsLowerBound, 1);           // ceil(2720 / 6000)
    EXPECT_TRUE(tube.costKnown);
    EXPECT_NEAR(tube.cost, 11.56, 1e-9);         // 2.72 m * 4.25
    const ProfileSectionRow& cornice = bill.sections[1];
    EXPECT_NEAR(cornice.totalLengthM, 3.05, 1e-12); // 2*1200 + 650
    EXPECT_EQ(cornice.barsLowerBound, 2);           // ceil(3050 / 2700)
    EXPECT_FALSE(cornice.costKnown);
    EXPECT_EQ(cornice.cost, 0.0);
    EXPECT_TRUE(hasCode(bill.diagnostics, "production.profile.unpriced"));
    EXPECT_EQ(bill.totalPieces, 8);
    EXPECT_NEAR(bill.totalLengthM, 5.77, 1e-12);
}

TEST(ProfileBill, ScopeAndMissingSections) {
    domain::Model m = profileModel();
    EXPECT_EQ(profileBill(m, {domain::AssemblyId("top")}).totalPieces, 3);
    EXPECT_TRUE(hasCode(profileBill(m, {domain::AssemblyId("nope")}).diagnostics, "production.scope.unknown_assembly"));

    m.assemblies[1].profiles[0].section = domain::ProfileSectionId("prof.gone");
    const ProfileBill bill = profileBill(m);
    EXPECT_TRUE(hasCode(bill.diagnostics, "production.profile.missing_section"));
    ASSERT_EQ(bill.sections.size(), 3u);
    EXPECT_TRUE(bill.sections[2].missing); // missing ids after the library sections
    EXPECT_EQ(bill.sections[2].name, "prof.gone");
    EXPECT_FALSE(bill.sections[2].costKnown);
}

TEST(ProfileBill, InvalidPartsAreLeftOut) {
    domain::Model m = profileModel();
    m.assemblies[0].profiles[1].length = 30; // two 45-degree mitres over 20 mm need > 40 mm
    const ProfileBill bill = profileBill(m);
    EXPECT_TRUE(hasCode(bill.diagnostics, "production.profile.invalid"));
    EXPECT_EQ(bill.totalPieces, 7);
}

TEST(ProfileBill, Tables) {
    const ProfileBill bill = profileBill(profileModel());
    const Table pieces = profilePiecesTable(bill);
    ASSERT_EQ(pieces.rows.size(), 5u);
    EXPECT_EQ(pieces.header.size(), 11u);
    EXPECT_EQ(pieces.rows[1][3], "600");
    EXPECT_EQ(pieces.rows[1][4], "560");
    EXPECT_EQ(pieces.rows[1][5], "mitre 45 deg (width)");
    EXPECT_EQ(pieces.rows[0][5], "square");
    EXPECT_EQ(pieces.rows[1][10], "frame/top; frame/bottom");
    const Table sections = profileSectionsTable(bill);
    ASSERT_EQ(sections.rows.size(), 2u);
    EXPECT_EQ(sections.rows[0][4], "2.72");
    EXPECT_EQ(sections.rows[0][8], "11.56");
    EXPECT_EQ(sections.rows[1][9], "price unknown");
    ProfileBillHeaders uk;
    uk.square = "прямий";
    EXPECT_EQ(endCutText({}, uk), "прямий");
    EXPECT_EQ(endCutText({-30, domain::MitrePlane::Height}), "mitre -30 deg (height)");
}

TEST(ProfileQuote, PricedPerMetreAndUnpricedFlagged) {
    auto q = quote(profileModel(), {});
    ASSERT_TRUE(q) << q.error().message;
    int profileLines = 0;
    for (const auto& l : q.value().lines) {
        if (l.category != QuoteCategory::Profile) continue;
        ++profileLines;
        EXPECT_EQ(l.unit, "m");
        if (l.id == "prof.generic.tube_sq20x2") {
            EXPECT_NEAR(l.quantity, 2.72, 1e-12);
            ASSERT_TRUE(l.priced());
            EXPECT_NEAR(l.amount, 11.56, 1e-9);
        } else {
            EXPECT_FALSE(l.priced());
            EXPECT_EQ(l.amount, 0.0);
            EXPECT_THAT(l.note, HasSubstr("no price per metre"));
        }
    }
    EXPECT_EQ(profileLines, 2);
    EXPECT_NEAR(q.value().profilesSubtotal, 11.56, 1e-9);
    EXPECT_NEAR(q.value().subtotal, 11.56, 1e-9);
    EXPECT_FALSE(q.value().complete);
    EXPECT_EQ(q.value().unpricedCount, 1);
    EXPECT_STREQ(toString(QuoteCategory::Profile), "Profile");
}

TEST(ProfileQuote, ModelsWithoutProfilesHaveNoProfileLines) {
    domain::Model m = profileModel();
    m.assemblies.clear();
    auto q = quote(m, {});
    ASSERT_TRUE(q);
    EXPECT_TRUE(q.value().lines.empty());
    EXPECT_TRUE(q.value().complete);
}

TEST(ProfileJobPack, ProfilesSectionOnlyWithProfiles) {
    auto withProfiles = jobPackHtml(profileModel());
    ASSERT_TRUE(withProfiles) << withProfiles.error().message;
    const std::string& h = withProfiles.value();
    EXPECT_THAT(h, HasSubstr("<section id=\"profiles\">"));
    EXPECT_THAT(h, HasSubstr("<a href=\"#profiles\">Profiles</a>"));
    EXPECT_THAT(h, HasSubstr("<td>Profile pieces</td><td><strong>8 (5.77 m)</strong></td>"));
    EXPECT_THAT(h, HasSubstr("mitre 45 deg (width)"));
    // Hardware comes before profiles, packing after.
    EXPECT_LT(h.find("<section id=\"hardware\">"), h.find("<section id=\"profiles\">"));
    EXPECT_LT(h.find("<section id=\"profiles\">"), h.find("<section id=\"packing\">"));

    domain::Model plain = profileModel();
    for (auto& a : plain.assemblies) a.profiles.clear();
    auto without = jobPackHtml(plain);
    ASSERT_TRUE(without) << without.error().message;
    EXPECT_EQ(without.value().find("profiles"), std::string::npos);
    EXPECT_EQ(without.value().find("Profile pieces"), std::string::npos);
}
