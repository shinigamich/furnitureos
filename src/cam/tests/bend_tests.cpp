// SPDX-License-Identifier: AGPL-3.0-only
// Bent parts (ADR-0009): CAM machines the flat blank and warns that bending is manual.
#include "cam_test_fixtures.hpp"

#include "fos/cam/generate.hpp"

#include <gtest/gtest.h>

using namespace fos;
using namespace fos::cam;
using domain::Face;

namespace {
int count(const CamResult& r, const std::string& code) {
    int n = 0;
    for (const auto& d : r.diagnostics) n += d.code == code;
    return n;
}
} // namespace

TEST(CamBend, BentPartMachinesTheFlatBlankAndWarns) {
    auto flat = test::panel(); // 600 x 400 x 18
    flat.operations.push_back(test::op("thru", domain::Hole{Face::A, 100, 100, 8, 0, true}));
    auto bent = flat;
    domain::PartBend b;
    b.radius = 300;
    b.angle = 30; // neutral arc pi/6 x 309 = 161.79; lead-out 600 - 200 - 161.79 = 238.21
    b.straightBefore = 200;
    bent.bend = b;

    auto rf = generateProgram(flat, {Face::A, {10, 20, 0}}, test::testProfile(), test::testTools());
    auto rb = generateProgram(bent, {Face::A, {10, 20, 0}}, test::testProfile(), test::testTools());
    ASSERT_TRUE(rf && rb);
    EXPECT_EQ(count(rf.value(), "cam.part.bent_manual"), 0);
    EXPECT_EQ(count(rb.value(), "cam.part.bent_manual"), 1);
    // The program itself is the flat blank's: the same motions, motion by motion.
    const auto& mf = rf.value().program.motions;
    const auto& mb = rb.value().program.motions;
    ASSERT_EQ(mf.size(), mb.size());
    for (std::size_t i = 0; i < mf.size(); ++i) EXPECT_EQ(describe(mf[i]), describe(mb[i]));
    for (const auto& d : rb.value().diagnostics)
        if (d.code == "cam.part.bent_manual") {
            EXPECT_EQ(d.severity, core::Severity::Warning);
            EXPECT_NE(d.message.find("bending is a manual step"), std::string::npos);
            EXPECT_EQ(d.entityId, "test.panel");
        }
}
