// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/hardware/cam_joint.hpp"
#include "test_util.hpp"

using namespace fos;
using namespace fos::hardware;
using namespace fos::hardware::testing;
using domain::Face;
using domain::Hole;

namespace {
CamJointConfig camConfig(std::vector<double> positions) {
    CamJointConfig c;
    c.instanceId = domain::HardwareInstanceId("j1");
    c.positions = std::move(positions);
    return c;
}
} // namespace

TEST(ConnectCam, BottomToLeftSide) {
    Cabinet c;
    // Bottom (x 18..782) butts with its W1 edge (local x = 0, u = local y = asm y, v = local z)
    // against the left side's inner face B (x = 18; side local x = asm z, local y = asm y).
    const auto r = connectCam(c.left, c.bottom, def(ids::kCam15), camConfig({100, 460}));
    ASSERT_TRUE(r.ok()) << r.error().message;
    const Placement& p = r.value();
    ASSERT_EQ(p.instances.size(), 1u);
    EXPECT_EQ(p.instances[0].definition.str(), "hw.cam_15");
    EXPECT_EQ(p.instances[0].quantity, 2);
    EXPECT_EQ(p.instances[0].parts, (std::vector<domain::PartId>{c.left.id, c.bottom.id}));
    expectVec(p.instances[0].position, {18, 100, 9}); // bolt axis on the contact plane, mid thickness

    ASSERT_EQ(p.operations.size(), 2u);
    ASSERT_EQ(p.operations[0].part, c.left.id);
    const auto& side = p.operations[0].operations;
    const auto& bottom = p.operations[1].operations;
    ASSERT_EQ(side.size(), 2u);
    ASSERT_EQ(bottom.size(), 4u);
    // Anchor at asm (18, 100, 9) -> side face B (u, v) = (asm z, asm y) = (9, 100); 5 x 11.5.
    expectHole(side[0], Hole{Face::B, 9, 100, 5, 11.5, false});
    expectHole(side[1], Hole{Face::B, 9, 460, 5, 11.5, false});
    // Bolt hole in edge W1 at (u, v) = (100, 18 / 2); 8 x 34.
    expectHole(bottom[0], Hole{Face::W1, 100, 9, 8, 34, false});
    // Housing 34 mm behind the edge: local (34, 100) on face B; 15 x 12.5.
    expectHole(bottom[1], Hole{Face::B, 34, 100, 15, 12.5, false});
    expectHole(bottom[3], Hole{Face::B, 34, 460, 15, 12.5, false});
    EXPECT_TRUE(coaxial(c.left, hole(side[0]), c.bottom, hole(bottom[0])));
    EXPECT_EQ(side[0].id.str(), "j1/op.1");
    EXPECT_EQ(side[0].source, "j1");
}

TEST(ConnectCam, Refusals) {
    Cabinet c;
    const auto cam = def(ids::kCam15);
    // Outside the 560 mm contact.
    auto r = connectCam(c.left, c.bottom, cam, camConfig({600}));
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.error().message.find("outside the contact (0 to 560 mm)"), std::string::npos) << r.error().message;
    // Housing (radius 7.5) centred 5 mm from the panel end does not fit.
    r = connectCam(c.left, c.bottom, cam, camConfig({5}));
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.error().message.find("cam housing"), std::string::npos) << r.error().message;
    // No positions; wrong face; wrong kind.
    EXPECT_EQ(connectCam(c.left, c.bottom, cam, camConfig({})).error().code, core::ErrorCode::InvalidArgument);
    auto cfg = camConfig({100});
    cfg.camFace = Face::L1;
    EXPECT_EQ(connectCam(c.left, c.bottom, cam, cfg).error().code, core::ErrorCode::InvalidArgument);
    EXPECT_EQ(connectCam(c.left, c.bottom, def(ids::kConfirmat7x50), camConfig({100})).error().code,
              core::ErrorCode::Unsupported);
    // 12 mm edge panel: the 12.5 mm housing would go through it.
    domain::Part thin = c.bottom;
    thin.thickness = 12;
    r = connectCam(c.left, thin, cam, camConfig({100}));
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.error().message.find("12 mm thick"), std::string::npos) << r.error().message;
    // Not touching: the sides are parallel.
    EXPECT_FALSE(connectCam(c.left, c.right, cam, camConfig({100})).ok());
}
