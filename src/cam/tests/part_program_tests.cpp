// SPDX-License-Identifier: AGPL-3.0-only
// makePartProgram(): the chain shared by `fos cam` and the desktop dialog.
#include "cam_test_fixtures.hpp"

#include "fos/cam/demo.hpp"
#include "fos/cam/part_program.hpp"

#include <gtest/gtest.h>

using namespace fos;
using namespace fos::cam;
using domain::Face;

namespace {
PartProgram run(const domain::Part& p, const PartProgramRequest& r) {
    static const domain::Model model;
    return makePartProgram(p, model, demoMachineProfile(), demoToolLibrary(), r);
}
PartProgramRequest request(Face face) {
    PartProgramRequest r;
    r.faceUp = face;
    r.stockOrigin = demoStockOrigin();
    return r;
}
domain::Part shaped() { // 600 x 400, corner (600, 400) cut off
    auto p = test::panel();
    domain::PartShape sh;
    sh.outer = domain::finishedContour(p);
    sh.outer.vertices[2].point = {560, 400};
    sh.outer.vertices.insert(sh.outer.vertices.begin() + 2, geometry::ContourVertex{{600, 360}, 0});
    p.shape = sh;
    return p;
}
} // namespace

TEST(CamPartProgram, ReadyHasTextAndIsNeverVerified) {
    auto p = test::panel();
    p.operations.push_back(test::op("h", domain::Hole{Face::A, 50, 50, 8, 10, false}));
    const auto r = run(p, request(Face::A));
    ASSERT_EQ(r.status, PartProgramStatus::Ready) << r.message;
    ASSERT_TRUE(r.output);
    EXPECT_FALSE(r.output->verifiedForMachine);
    EXPECT_NE(r.output->text.find("G1 X70.000 Y70.000 Z8.000"), std::string::npos); // 20 + 50, 18 - 10
    EXPECT_FALSE(r.simulation->hasErrors());
}

TEST(CamPartProgram, NoTextWhenRefused) {
    auto p = test::panel();
    p.operations.push_back(test::op("h", domain::Hole{Face::A, 50, 50, 8, 10, false}));
    auto r = run(p, request(Face::B));
    EXPECT_EQ(r.status, PartProgramStatus::NothingToMachine);
    EXPECT_FALSE(r.output);

    p.operations.push_back(test::op("odd", domain::Hole{Face::A, 90, 50, 6.3, 10, false})); // no such drill
    r = run(p, request(Face::A));
    EXPECT_EQ(r.status, PartProgramStatus::Refused);
    EXPECT_NE(r.message.find("'odd'"), std::string::npos) << r.message;
    EXPECT_FALSE(r.output);

    auto rq = request(Face::A);
    rq.blankAllowance = 10; // a rectangular part
    r = run(p, rq);
    EXPECT_EQ(r.status, PartProgramStatus::Refused);
    EXPECT_FALSE(r.generated);
}

TEST(CamPartProgram, ShapedPartRoutesOnlyWhenAsked) {
    auto p = shaped();
    p.operations.push_back(test::op("h", domain::Hole{Face::A, 50, 50, 8, 10, false}));
    auto r = run(p, request(Face::A));
    ASSERT_EQ(r.status, PartProgramStatus::Ready) << r.message;
    EXPECT_EQ(r.setup.blankAllowance, 10); // default
    EXPECT_EQ(r.contours.size(), 1u);
    auto rq = request(Face::A);
    rq.routeContours = false;
    r = run(p, rq);
    ASSERT_EQ(r.status, PartProgramStatus::Ready) << r.message;
    EXPECT_TRUE(r.contours.empty());
    EXPECT_EQ(r.output->text.find("contour.outline"), std::string::npos);
    EXPECT_NE(r.output->text.find("G1 X80.000 Y80.000 Z8.000"), std::string::npos); // 20 + 10 + 50
    rq.faceUp = Face::B;
    EXPECT_EQ(run(p, rq).status, PartProgramStatus::NothingToMachine);
}
