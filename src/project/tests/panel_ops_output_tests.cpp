// SPDX-License-Identifier: AGPL-3.0-only
// User machining of a free panel flows into the cut list, the machining summary, CAM and the
// part drawing like any other operation (no special handling anywhere downstream).
#include "fos/cam/generate.hpp"
#include "fos/drawings/part_view.hpp"
#include "fos/machining/validation.hpp"
#include "fos/production/cut_list.hpp"
#include "fos/production/reports.hpp"
#include "fos/project/panel_ops.hpp"
#include "test_support.hpp"

#include <set>

using namespace fos;
using namespace fos::project;
using domain::Face;

namespace {

cam::MachineProfile profile() {
    cam::MachineProfile p;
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
    return p;
}

cam::ToolLibrary tools() {
    cam::Tool drill;
    drill.id = "drill.5";
    drill.number = 1;
    drill.kind = cam::ToolKind::Drill;
    drill.diameter = 5;
    drill.fluteLength = 30;
    drill.feedRate = drill.plungeRate = 1500;
    drill.rpm = 6000;
    cam::Tool mill;
    mill.id = "em.6";
    mill.number = 2;
    mill.kind = cam::ToolKind::EndMill;
    mill.diameter = 6;
    mill.fluteLength = 22;
    mill.feedRate = 3000;
    mill.plungeRate = 1000;
    mill.rpm = 18000;
    mill.maxDepthOfCut = 3;
    cam::ToolLibrary lib;
    EXPECT_TRUE(lib.add(drill).ok());
    EXPECT_TRUE(lib.add(mill).ok());
    return lib;
}

/// 600 x 300 x 18 panel; face A: a 32 mm row of three 5 x 13 holes at v = 37 (u = 37, 69, 101) and a
/// full-length 6 x 3 groove at v = 150 (length 600 mm).
Project grooveAndRowProject() {
    PanelItem p;
    p.id = domain::AssemblyId("p1");
    p.placement = geometry::Transform::identity();
    p.panel = furniture::makePanel(domain::PartId("p1/panel"), "Back rail", domain::MaterialId(defaults::kParticleboard18));
    HoleRow row;
    row.face = Face::A;
    row.u = 37;
    row.v = 37;
    row.count = 3;
    PanelGroove groove;
    groove.face = Face::A;
    groove.offset = 150;
    groove.width = 6;
    groove.depth = 3;
    p.operations = {PanelOperation{"r1", row, ""}, PanelOperation{"g1", groove, ""}};
    Project project = newProject(test::meta());
    Item item;
    item.definition = std::move(p);
    project.items.push_back(std::move(item));
    return project;
}

} // namespace

TEST(PanelOpsOutputs, CutListMachiningCamAndDrawingUseUserOperations) {
    const Resolved r = test::resolved(grooveAndRowProject());
    const domain::Part* part = test::findPart(r, "p1/panel");
    ASSERT_NE(part, nullptr);
    EXPECT_TRUE(machining::validateOperations(*part).empty());

    // Cut list: 3 holes + 1 groove per part; the signature lists them (production cut_list.hpp).
    const auto list = production::cutList(r.model);
    ASSERT_EQ(list.rows.size(), 1u);
    EXPECT_EQ(list.rows[0].operationCount, 4);
    const std::string& sig = list.rows[0].operationSignature;
    std::size_t holes = 0;
    for (std::size_t at = sig.find("H|"); at != std::string::npos; at = sig.find("H|", at + 1)) ++holes;
    EXPECT_EQ(holes, 3u) << sig;
    EXPECT_NE(sig.find("G|A|0|150|600|150|6|3"), std::string::npos) << sig;

    const auto summary = production::machiningSummary(r.model);
    ASSERT_EQ(summary.rows.size(), 1u);
    EXPECT_EQ(summary.rows[0].holeCount, 3);
    EXPECT_EQ(summary.rows[0].grooveCount, 1);
    EXPECT_DOUBLE_EQ(summary.rows[0].grooveLength, 600);

    // CAM, face A up: one drilling plunge per hole and cutting moves of the groove.
    auto program = cam::generateProgram(*part, {Face::A, {10, 20, 0}}, profile(), tools());
    ASSERT_TRUE(program) << program.error().message;
    std::set<std::string> cutSources;
    for (const auto& m : program.value().program.motions)
        if (m.kind == cam::MotionKind::Linear && !m.source.empty()) cutSources.insert(m.source.str());
    const std::set<std::string> expected = {"p1/panel/op.user.g1", "p1/panel/op.user.r1.1", "p1/panel/op.user.r1.2",
                                            "p1/panel/op.user.r1.3"};
    EXPECT_EQ(cutSources, expected);
    EXPECT_EQ(program.value().toolsUsed.size(), 2u);

    // Part drawing (face A view): a circle per hole and the groove outline.
    const auto view = drawings::generatePartView(*part);
    std::set<std::string> circles;
    for (const auto& c : view.circles) circles.insert(c.sourceId);
    for (const char* id : {"p1/panel/op.user.r1.1", "p1/panel/op.user.r1.2", "p1/panel/op.user.r1.3"})
        EXPECT_EQ(circles.count(id), 1u) << id;
    int grooveSegments = 0;
    for (const auto& s : view.segments) grooveSegments += s.sourceId == "p1/panel/op.user.g1";
    EXPECT_GE(grooveSegments, 2);
}
