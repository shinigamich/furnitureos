// SPDX-License-Identifier: AGPL-3.0-only
// Profile cutting plans through fos::linear (ADR-0010). Expected values derived by hand.
#include "fos/linear/linear.hpp"
#include "fos/production/profile_cutting.hpp"
#include "profile_models.hpp"

#include <gtest/gtest.h>

using namespace fos;
using namespace fos::production;
using fos::production::testing::profileModel;

namespace {
bool hasCode(const core::Diagnostics& ds, const std::string& code) {
    for (const auto& d : ds)
        if (d.code == code) return true;
    return false;
}
} // namespace

TEST(ProfileCutting, OneBarOfTubeAndTwoOfCornice) {
    auto r = profileCuttingPlans(profileModel());
    ASSERT_TRUE(r) << r.error().message;
    const auto& plans = r.value().plans;
    ASSERT_EQ(plans.size(), 2u);

    const ProfileCuttingPlan& tube = plans[0];
    ASSERT_TRUE(tube.planned);
    EXPECT_EQ(tube.job.pieces.size(), 5u);
    EXPECT_EQ(tube.job.kerf, 3.0);
    EXPECT_EQ(tube.job.pieces[0].id, "frame/post");
    // 720 + 600 + 600 + 400 + 400 = 2720 on one 6000 bar: 4 kerfs between pieces + 1 separating
    // cut = 15 mm, offcut 6000 - 2720 - 15 = 3265.
    ASSERT_EQ(tube.result.bars.size(), 1u);
    EXPECT_EQ(tube.result.bars[0].kerfCount, 5);
    EXPECT_NEAR(tube.result.bars[0].offcutLength, 3265.0, 1e-9);
    EXPECT_NEAR(tube.result.totalCost, 25.5, 1e-9); // one bar: 6 m * 4.25
    EXPECT_TRUE(linear::validateLinearPlan(tube.job, tube.result).empty());

    // Cornice: 1200 + 3 + 1200 = 2403 fits a 2700 bar, the 650 does not (2403 + 3 + 650 > 2700).
    const ProfileCuttingPlan& cornice = plans[1];
    ASSERT_TRUE(cornice.planned);
    EXPECT_EQ(cornice.result.bars.size(), 2u);
    EXPECT_TRUE(cornice.result.isBarCountProvenMinimal); // lower bound ceil(3059 / 2703) = 2
    EXPECT_EQ(r.value().totalBars, 3);
    EXPECT_FALSE(hasCode(r.value().diagnostics, "production.profile.unplaced"));
}

TEST(ProfileCutting, PerSectionSawSettingsAndTrims) {
    ProfileCuttingSettings s;
    s.defaults.kerf = 4;
    ProfileSawSettings exact;
    exact.kerf = 0;
    exact.trimStart = 10;
    exact.trimEnd = 10;
    s.sections["prof.generic.cornice60"] = exact;
    auto r = profileCuttingPlans(profileModel(), s);
    ASSERT_TRUE(r);
    EXPECT_EQ(r.value().plans[0].job.kerf, 4.0);
    const auto& cornice = r.value().plans[1];
    EXPECT_EQ(cornice.job.kerf, 0.0);
    EXPECT_EQ(cornice.job.trimStart, 10.0);
    ASSERT_TRUE(cornice.planned);
    // Usable 2680: 1200 + 1200 = 2400 leaves 280, too short for the 650: still two bars.
    EXPECT_EQ(cornice.result.bars.size(), 2u);
    EXPECT_TRUE(linear::validateLinearPlan(cornice.job, cornice.result).empty());

    s.defaults.kerf = -1;
    EXPECT_FALSE(profileCuttingPlans(profileModel(), s));
    EXPECT_FALSE(checkProfileCuttingSettings(s));
}

TEST(ProfileCutting, TooLongPiecesAndUnknownStock) {
    domain::Model m = profileModel();
    m.assemblies[1].profiles[0].length = 3000; // longer than a 2700 bar
    m.profileSections[0].stockLength = 0;      // tube: stock unknown
    auto r = profileCuttingPlans(m);
    ASSERT_TRUE(r);
    EXPECT_FALSE(r.value().plans[0].planned);
    EXPECT_TRUE(hasCode(r.value().plans[0].diagnostics, "production.profile.no_stock_length"));
    const auto& cornice = r.value().plans[1];
    ASSERT_TRUE(cornice.planned);
    ASSERT_EQ(cornice.result.unplaced.size(), 1u);
    EXPECT_EQ(cornice.result.unplaced[0].pieceId, "top/front");
    EXPECT_TRUE(hasCode(cornice.diagnostics, "production.profile.unplaced"));
    EXPECT_TRUE(linear::validateLinearPlan(cornice.job, cornice.result).empty());
}

TEST(ProfileCutting, RepeatedPartIdsStayDistinctPieces) {
    domain::Model m = profileModel();
    m.assemblies[1].profiles[1].id = m.assemblies[1].profiles[0].id; // a model file may repeat ids
    auto r = profileCuttingPlans(m);
    ASSERT_TRUE(r);
    const auto& pieces = r.value().plans[1].job.pieces;
    ASSERT_EQ(pieces.size(), 3u);
    EXPECT_EQ(pieces[0].id, "top/front");
    EXPECT_EQ(pieces[1].id, "top/front#2");
}
