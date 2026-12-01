// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/project/codec.hpp"
#include "fos/project/group_commands.hpp"
#include "group_support.hpp"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

using namespace fos;
using namespace fos::project;
using ::testing::ElementsAre;
using ::testing::HasSubstr;

namespace {

TEST(Groups, GroupAndUngroupAreSingleUndoSteps) {
    Document doc(test::boxPanels());
    ASSERT_TRUE(doc.execute(commands::createGroup({"left", "right"}, "g1", "Sides")).ok());
    ASSERT_EQ(doc.project().groups.size(), 1u);
    EXPECT_THAT(doc.project().groups[0].members, ElementsAre("left", "right"));
    EXPECT_EQ(parentGroupOf(doc.project(), "left"), "g1");
    EXPECT_EQ(doc.undoCount(), 1u);
    ASSERT_TRUE(doc.undo().ok());
    EXPECT_TRUE(doc.project().groups.empty());
    ASSERT_TRUE(doc.redo().ok());
    ASSERT_EQ(doc.project().groups.size(), 1u);
    ASSERT_TRUE(doc.execute(commands::ungroup("g1")).ok());
    EXPECT_TRUE(doc.project().groups.empty());
    EXPECT_EQ(doc.project().items.size(), 5u); // ungrouping never removes items
    ASSERT_TRUE(doc.undo().ok());
    EXPECT_EQ(doc.project().groups.size(), 1u);
}

TEST(Groups, NestedGroupsAndMembershipRules) {
    Document doc(test::boxPanels());
    ASSERT_TRUE(doc.execute(commands::createGroup({"left", "right"}, "g1", "Sides")).ok());
    ASSERT_TRUE(doc.execute(commands::createGroup({"g1", "top"}, "g2", "Carcass")).ok());
    const Project& p = doc.project();
    EXPECT_EQ(parentGroupOf(p, "g1"), "g2");
    EXPECT_EQ(topLevelGroupOf(p, "left"), "g2");
    EXPECT_THAT(groupItems(p, "g2"), ElementsAre("left", "right", "top"));
    EXPECT_THAT(nestedGroups(p, "g2"), ElementsAre("g1"));
    EXPECT_THAT(topLevelGroups(p), ElementsAre("g2"));
    // Members of different groups cannot be grouped together.
    auto mixed = doc.execute(commands::createGroup({"left", "extra"}, "g3", "Mixed"));
    ASSERT_FALSE(mixed.ok());
    EXPECT_THAT(mixed.error().message, HasSubstr("different groups"));
    // An id already used by an item is refused.
    EXPECT_FALSE(doc.execute(commands::createGroup({"extra"}, "top", "Clash")).ok());
    // Grouping inside a group: the new group takes the member's place in the parent.
    ASSERT_TRUE(doc.execute(commands::createGroup({"top"}, "g4", "Lid")).ok());
    EXPECT_THAT(doc.project().findGroup("g2")->members, ElementsAre("g1", "g4"));
    // Ungrouping the outer group lifts its members to the top level.
    ASSERT_TRUE(doc.execute(commands::ungroup("g2")).ok());
    EXPECT_THAT(topLevelGroups(doc.project()), ElementsAre("g1", "g4"));
}

TEST(Groups, StructureChecksRefuseCyclesAndForeignMembers) {
    Project p = test::boxPanels();
    Group a;
    a.id = "a";
    a.name = "A";
    a.members = {"b"};
    Group b;
    b.id = "b";
    b.name = "B";
    b.members = {"a"};
    p.groups = {a, b};
    auto r = validateStructure(p);
    ASSERT_FALSE(r.ok());
    EXPECT_THAT(r.error().message, HasSubstr("contains itself"));
    p.groups = {a};
    p.groups[0].members = {"ghost"};
    r = validateStructure(p);
    ASSERT_FALSE(r.ok());
    EXPECT_THAT(r.error().message, HasSubstr("\"ghost\""));
    Group c = a;
    c.members = {"left"};
    Group d = b;
    d.members = {"left"};
    p.groups = {c, d};
    EXPECT_FALSE(validateStructure(p).ok()); // one item in two groups
}

TEST(Groups, RemovingMembersDetachesThemAndEmptyGroupsDisappear) {
    Document doc(test::boxPanels());
    test::groupBox(doc);
    ASSERT_TRUE(doc.execute(commands::removeItem("top")).ok());
    const Group* box = doc.project().findGroup("box");
    ASSERT_NE(box, nullptr);
    EXPECT_THAT(box->members, ElementsAre("left", "right", "bottom"));
    for (const auto& b : box->bindings) EXPECT_NE(b.target, "top"); // 12 - 4 bindings of top = 8
    EXPECT_EQ(box->bindings.size(), 8u);
    for (const char* id : {"left", "right", "bottom"}) ASSERT_TRUE(doc.execute(commands::removeItem(id)).ok());
    EXPECT_TRUE(doc.project().groups.empty());
    ASSERT_TRUE(doc.execute(commands::createGroup({"extra"}, "solo", "Solo")).ok());
    ASSERT_TRUE(doc.execute(commands::removeGroupWithMembers("solo")).ok());
    EXPECT_TRUE(doc.project().items.empty());
    EXPECT_TRUE(doc.project().groups.empty());
}

TEST(Groups, ParameterChangePropagatesToBoundPanelsInOneStep) {
    Document doc(test::boxPanels());
    test::groupBox(doc);
    // Initial application: top length = 600 - 2 * 18 = 564, right x = 600 - 18 = 582,
    // top z = 720 - 18 = 702, side length = 720.
    EXPECT_DOUBLE_EQ(test::panelParameter(doc.project(), "top", "length"), 564.0);
    EXPECT_DOUBLE_EQ(test::panelParameter(doc.project(), "right", "x"), 582.0);
    EXPECT_DOUBLE_EQ(test::panelParameter(doc.project(), "top", "z"), 702.0);
    EXPECT_DOUBLE_EQ(test::panelParameter(doc.project(), "left", "length"), 720.0);
    const std::size_t steps = doc.undoCount();
    ASSERT_TRUE(doc.execute(commands::setGroupParameterValue("box", "width", 800)).ok());
    EXPECT_EQ(doc.undoCount(), steps + 1);
    // 800 - 36 = 764; right x = 800 - 18 = 782.
    EXPECT_DOUBLE_EQ(test::panelParameter(doc.project(), "top", "length"), 764.0);
    EXPECT_DOUBLE_EQ(test::panelParameter(doc.project(), "bottom", "length"), 764.0);
    EXPECT_DOUBLE_EQ(test::panelParameter(doc.project(), "right", "x"), 782.0);
    const auto r = test::resolved(doc.project());
    ASSERT_NE(test::findPart(r, "top/panel"), nullptr);
    EXPECT_DOUBLE_EQ(test::findPart(r, "top/panel")->length, 764.0);
    // An expression parameter of the group drives the bindings as well: thickness = 19 changes
    // top length to 800 - 38 = 762.
    ASSERT_TRUE(doc.execute(commands::setGroupParameter("box", parametric::ParameterDef::formula("thickness", "width / 40 - 1")))
                    .ok()); // 800 / 40 - 1 = 19
    EXPECT_DOUBLE_EQ(test::panelParameter(doc.project(), "top", "length"), 762.0);
    ASSERT_TRUE(doc.undo().ok());
    ASSERT_TRUE(doc.undo().ok());
    EXPECT_DOUBLE_EQ(test::panelParameter(doc.project(), "top", "length"), 564.0);
    EXPECT_DOUBLE_EQ(test::panelParameter(doc.project(), "right", "x"), 582.0);
    EXPECT_TRUE(groupDiagnostics(doc.project()).empty());
}

TEST(Groups, NestedGroupParameterBindingsPropagate) {
    Document doc(test::boxPanels());
    test::groupBox(doc);
    ASSERT_TRUE(doc.execute(commands::createGroup({"box", "extra"}, "unit", "Unit",
                                                  {parametric::ParameterDef::constant("w", 600)}))
                    .ok());
    ASSERT_TRUE(doc.execute(commands::setGroupBinding("unit", {"box", "width", "w + 100"})).ok());
    // box.width = 700 -> top length = 700 - 36 = 664.
    EXPECT_DOUBLE_EQ(test::panelParameter(doc.project(), "top", "length"), 664.0);
    ASSERT_TRUE(doc.execute(commands::setGroupParameterValue("unit", "w", 900)).ok());
    EXPECT_DOUBLE_EQ(test::panelParameter(doc.project(), "top", "length"), 964.0); // 1000 - 36
    // Ungrouping "box" drops the outer binding that targeted it; values stay.
    ASSERT_TRUE(doc.execute(commands::ungroup("box")).ok());
    EXPECT_TRUE(doc.project().findGroup("unit")->bindings.empty());
    EXPECT_DOUBLE_EQ(test::panelParameter(doc.project(), "top", "length"), 964.0);
}

TEST(Groups, ExpressionErrorsAreRefusedAndChangeNothing) {
    Document doc(test::boxPanels());
    test::groupBox(doc);
    const std::string before = projectToJson(doc.project()).dump();
    auto unknown = doc.execute(commands::setGroupBinding("box", {"top", "width", "widht - 1"}));
    ASSERT_FALSE(unknown.ok());
    EXPECT_THAT(unknown.error().message, HasSubstr("widht"));
    auto syntax = doc.execute(commands::setGroupBinding("box", {"top", "width", "width -"}));
    ASSERT_FALSE(syntax.ok());
    EXPECT_THAT(syntax.error().message, HasSubstr("invalid"));
    auto noParam = doc.execute(commands::setGroupBinding("box", {"top", "colour", "width"}));
    ASSERT_FALSE(noParam.ok());
    EXPECT_THAT(noParam.error().message, HasSubstr("no parameter colour"));
    auto outsider = doc.execute(commands::setGroupBinding("box", {"extra", "length", "width"}));
    ASSERT_FALSE(outsider.ok());
    EXPECT_THAT(outsider.error().message, HasSubstr("not a member"));
    // width = 30 would make the top 30 - 36 = -6 mm long: the panel refuses, nothing changes.
    auto negative = doc.execute(commands::setGroupParameterValue("box", "width", 30));
    ASSERT_FALSE(negative.ok());
    EXPECT_THAT(negative.error().message, ::testing::AnyOf(HasSubstr("\"top\""), HasSubstr("\"bottom\"")));
    auto cycle = doc.execute(commands::setGroupParameter("box", parametric::ParameterDef::formula("width", "width + 1")));
    EXPECT_FALSE(cycle.ok());
    auto used = doc.execute(commands::removeGroupParameter("box", "thickness"));
    ASSERT_FALSE(used.ok());
    EXPECT_THAT(used.error().message, HasSubstr("x of right"));
    EXPECT_EQ(projectToJson(doc.project()).dump(), before);
}

TEST(Groups, CodecRoundTripAndOldFilesUnchanged) {
    const Project plain = test::boxPanels();
    EXPECT_FALSE(projectToJson(plain).contains("groups")); // no key without groups
    Document doc(plain);
    test::groupBox(doc);
    ASSERT_TRUE(doc.execute(commands::createGroup({"box"}, "outer", "Outer")).ok());
    const auto json = projectToJson(doc.project());
    ASSERT_TRUE(json.contains("groups"));
    auto back = projectFromJson(json);
    ASSERT_TRUE(back.ok()) << back.error().message;
    EXPECT_EQ(projectToJson(back.value()).dump(), json.dump());
    ASSERT_EQ(back.value().groups.size(), 2u);
    EXPECT_EQ(back.value().findGroup("box")->bindings.size(), 12u);
    EXPECT_DOUBLE_EQ(back.value().findGroup("box")->parameters.value("depth").value(), 500.0);
    // Strict decoding: a binding with an unknown key, a member that does not exist.
    auto bad = json;
    bad["groups"][0]["bindings"][0]["colour"] = "red";
    auto r1 = projectFromJson(bad, "/payload");
    ASSERT_FALSE(r1.ok());
    EXPECT_THAT(r1.error().message, HasSubstr("/payload/groups/0/bindings/0"));
    bad = json;
    bad["groups"][0]["members"].push_back("ghost");
    auto r2 = projectFromJson(bad, "/payload");
    ASSERT_FALSE(r2.ok());
    EXPECT_THAT(r2.error().message, HasSubstr("ghost"));
}

TEST(Groups, CopyGroupsRegroupsCompleteCopies) {
    Document doc(test::boxPanels());
    test::groupBox(doc);
    std::map<std::string, std::string> copies;
    for (const char* id : {"left", "right", "bottom", "top"}) {
        const std::string copy = std::string(id) + "2";
        ASSERT_TRUE(doc.execute(commands::duplicateItem(id, copy, copy, geometry::Transform::translation({1000, 0, 0}))).ok());
        copies[id] = copy;
    }
    ASSERT_TRUE(doc.execute(commands::copyGroups({copies})).ok());
    ASSERT_EQ(doc.project().groups.size(), 2u);
    const Group& g = doc.project().groups[1];
    EXPECT_EQ(g.name, "Box 2");
    EXPECT_THAT(g.members, ElementsAre("left2", "right2", "bottom2", "top2"));
    EXPECT_EQ(g.bindings.size(), 12u);
    EXPECT_EQ(g.bindings[4].target, "right2");
    ASSERT_TRUE(doc.execute(commands::setGroupParameterValue(g.id, "width", 700)).ok());
    EXPECT_DOUBLE_EQ(test::panelParameter(doc.project(), "top2", "length"), 664.0); // 700 - 36
    EXPECT_DOUBLE_EQ(test::panelParameter(doc.project(), "top", "length"), 564.0);  // original untouched
}

} // namespace
