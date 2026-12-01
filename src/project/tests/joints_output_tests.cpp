// SPDX-License-Identifier: AGPL-3.0-only
// A confirmat butt joint flows into the hardware report and the CAM program like any other
// operation (no special handling downstream).
#include "fos/cam/generate.hpp"
#include "fos/production/reports.hpp"
#include "joints_support.hpp"

#include <set>

using namespace fos;
using namespace fos::project;

TEST(JointOutputs, ConfirmatHolesReachHardwareReportAndCam) {
    Document doc(test::sideAndTop());
    ASSERT_TRUE(doc.execute(commands::autoConnect({}, ConnectorSettings{})).ok());
    const Resolved r = test::resolved(doc.project());

    const auto report = production::hardwareReport(r.model);
    const auto row = std::find_if(report.rows.begin(), report.rows.end(),
                                  [](const auto& x) { return x.definitionId.str() == "hw.confirmat_7x50"; });
    ASSERT_NE(row, report.rows.end());
    EXPECT_EQ(row->quantity, 3); // 560 mm joint -> 3 by the rule of thumb

    cam::MachineProfile p; // FICTIONAL test machine
    p.name = "Test router (fictional)";
    p.controllerLabel = "none";
    p.envelopeX = {0, 2500};
    p.envelopeY = {0, 1300};
    p.envelopeZ = {-5, 150};
    p.safeZ = 50;
    p.clearance = 5;
    p.maxFeed = 10000;
    p.maxRpm = 24000;
    p.rapidFeed = 20000;
    p.toolChangeSeconds = 10;
    p.maxSpoilboardPenetration = 1.0;
    cam::Tool drill;
    drill.id = "drill.7";
    drill.number = 1;
    drill.kind = cam::ToolKind::Drill;
    drill.diameter = 7;
    drill.fluteLength = 30;
    drill.feedRate = drill.plungeRate = 1500;
    drill.rpm = 6000;
    cam::ToolLibrary tools;
    ASSERT_TRUE(tools.add(drill).ok());

    // The top is drilled from face A (through holes).
    const domain::Part* top = test::findPart(r, "top/panel");
    auto program = cam::generateProgram(*top, {domain::Face::A, {10, 20, 0}}, p, tools);
    ASSERT_TRUE(program) << program.error().message;
    std::set<std::string> sources;
    for (const auto& m : program.value().program.motions)
        if (m.kind == cam::MotionKind::Linear && !m.source.empty()) sources.insert(m.source.str());
    EXPECT_EQ(sources, (std::set<std::string>{"joint.1/op.1", "joint.1/op.3", "joint.1/op.5"}));
}
