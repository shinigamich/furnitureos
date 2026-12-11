// SPDX-License-Identifier: AGPL-3.0-only
// Shelves / partitions by rule in the interior editor, boards between two free panels, close
// with edge band from the context menu, and the joint pattern / replace helpers.
#include "fos/app/context_actions.hpp"
#include "fos/app/distribute_panels.hpp"
#include "fos/app/interior_rows.hpp"
#include "fos/app/joint_rows.hpp"
#include "fos/furniture/panel.hpp"
#include "test_support.hpp"


namespace fos::app::test {
namespace {

using furniture::PanelOrientation;
using furniture::SpacingMode;
using furniture::SplitDirection;

project::Item freePanel(const std::string& id, PanelOrientation o, double length, double width, geometry::Vec3 at) {
    auto panel = furniture::makePanel(domain::PartId(id + "/panel"), id,
                                      domain::MaterialId(project::defaults::kParticleboard18));
    panel.orientation = o;
    EXPECT_TRUE(panel.parameters.setValue("length", length).ok());
    EXPECT_TRUE(panel.parameters.setValue("width", width).ok());
    return project::Item{project::PanelItem{domain::AssemblyId(id), geometry::Transform::translation(at), std::move(panel)}};
}

/// Two sides 720 x 560: x 0..18 and x 782..800 (a 764 mm gap).
void twoSides(Session& s) {
    s.newProject();
    ASSERT_TRUE(s.execute(project::commands::addItem(freePanel("left", PanelOrientation::VerticalSide, 720, 560, {0, 0, 0}))).ok());
    ASSERT_TRUE(s.execute(project::commands::addItem(freePanel("right", PanelOrientation::VerticalSide, 720, 560, {782, 0, 0}))).ok());
}

double minZ(const Session& s, const std::string& itemId) { return itemBounds(*s.resolved(), itemId)->min.z; }

} // namespace

TEST(SpacingInput, ParsesEveryModeAndRefusesNonsense) {
    auto count = parseSpacingRule(SpacingMode::Count, QStringLiteral(" 3 "));
    ASSERT_TRUE(count.ok());
    EXPECT_EQ(count.value().count, 3);
    EXPECT_FALSE(parseSpacingRule(SpacingMode::Count, QStringLiteral("2.5")).ok());
    EXPECT_FALSE(parseSpacingRule(SpacingMode::Count, QStringLiteral("-1")).ok());
    auto step = parseSpacingRule(SpacingMode::Step, QStringLiteral("320,5"));
    ASSERT_TRUE(step.ok());
    EXPECT_DOUBLE_EQ(step.value().step, 320.5);
    EXPECT_FALSE(parseSpacingRule(SpacingMode::Step, QStringLiteral("0")).ok());
    EXPECT_FALSE(parseSpacingRule(SpacingMode::MinGap, QStringLiteral("wide")).ok());
    auto at = parseSpacingRule(SpacingMode::Positions, QStringLiteral("300; 650.5"));
    ASSERT_TRUE(at.ok());
    EXPECT_EQ(at.value().positions, (std::vector<double>{300, 650.5}));
    auto bad = parseSpacingRule(SpacingMode::Positions, QStringLiteral("300;; 650"));
    ASSERT_FALSE(bad.ok());
    EXPECT_NE(bad.error().message.find("Position 2"), std::string::npos);
    // Texts (English in the tests) and the round trip of the value field.
    EXPECT_EQ(spacingRuleText(step.value()), QStringLiteral("every 320.5 mm"));
    EXPECT_EQ(spacingRuleText(at.value()), QStringLiteral("at 300; 650.5 mm"));
    EXPECT_EQ(parseSpacingRule(SpacingMode::Positions, spacingValueText(at.value())).value(), at.value());
}

TEST(SpacingInput, InteriorEditorCommandsAndRows) {
    Session s;
    s.newProject();
    auto cab = s.addFromTemplate(TemplateKind::BaseCabinet);
    ASSERT_TRUE(cab.ok());
    const std::string id = cab.value();
    // Count stays a plain shelf count (no rule saved).
    ASSERT_TRUE(s.execute(shelfSpacingCommand(id, "", SpacingMode::Count, QStringLiteral("2")).value()).ok());
    EXPECT_EQ(s.project().findItem(id)->cabinet()->interior.shelfCount, 2);
    EXPECT_FALSE(s.project().findItem(id)->cabinet()->interior.shelfRule.has_value());
    // A step is saved.
    ASSERT_TRUE(s.execute(shelfSpacingCommand(id, "", SpacingMode::Step, QStringLiteral("250")).value()).ok());
    auto rows = sectionRows(s.project().findItem(id)->cabinet()->interior);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].shelfCount, 0);
    ASSERT_TRUE(rows[0].shelfRule.has_value());
    EXPECT_TRUE(contentText(rows[0]).startsWith(QStringLiteral("shelves: every 250 mm")));
    // Partitions by count: the shelves move into the compartment template.
    ASSERT_TRUE(s.execute(dividerSpacingCommand(id, "", SplitDirection::Vertical, SpacingMode::Count, QStringLiteral("1"))
                              .value())
                    .ok());
    rows = sectionRows(s.project().findItem(id)->cabinet()->interior);
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_TRUE(contentText(rows[0]).startsWith(QStringLiteral("partitions: 1 evenly")));
    EXPECT_TRUE(rows[1].compartmentTemplate);
    EXPECT_EQ(sectionCaption(rows[1]), QStringLiteral("Section 1 (every compartment)"));
    EXPECT_TRUE(rows[1].shelfRule.has_value());
    EXPECT_NE(s.findPart(id + "/partition.1"), nullptr);
    EXPECT_NE(s.findPart(id + "/shelf.2.1"), nullptr); // the template's shelves in compartment 2
    // Remove the rule: one section with the template's shelves again.
    ASSERT_TRUE(s.execute(removeDividerRuleCommand(*s.project().findItem(id)->cabinet(), id, "").value()).ok());
    rows = sectionRows(s.project().findItem(id)->cabinet()->interior);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_TRUE(rows[0].shelfRule.has_value());
    EXPECT_FALSE(removeDividerRuleCommand(*s.project().findItem(id)->cabinet(), id, "").ok());
    EXPECT_FALSE(dividerSpacingCommand(id, "", SplitDirection::Vertical, SpacingMode::Step, QStringLiteral("x")).ok());
}

TEST(DistributePanels, ShelvesBetweenTwoSidesByCountAndByStep) {
    Session s;
    twoSides(s);
    DistributePanelsRequest r;
    r.materialId = project::defaults::kParticleboard18;
    r.referenceIds = {"left", "right"};
    r.rule.count = 2;
    EXPECT_EQ(suggestedBoardOrientation(s.project(), *s.resolved(), r.referenceIds), PanelOrientation::Horizontal);
    // 720 high, two 18 mm shelves: (720 - 36) / 3 = 228 mm clear -> z = 228 and 474.
    auto plan = planDistributePanels(s.project(), s.resolved(), r);
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    EXPECT_DOUBLE_EQ(plan.value().span, 720);
    ASSERT_EQ(plan.value().panels.size(), 2u);
    EXPECT_DOUBLE_EQ(plan.value().panels[0].length, 764);
    EXPECT_DOUBLE_EQ(plan.value().panels[0].width, 560);
    EXPECT_DOUBLE_EQ(plan.value().panels[0].minCorner.z, 228);
    EXPECT_DOUBLE_EQ(plan.value().panels[1].minCorner.z, 474);
    EXPECT_DOUBLE_EQ(plan.value().panels[1].minCorner.x, 18);

    // Step 300: top faces at 300 and 600 -> shelves at z 282 and 582; one undo step.
    r.rule = furniture::SpacingRule{SpacingMode::Step, 0, 300, 0, {}};
    const std::size_t before = s.project().items.size();
    auto ids = applyDistributePanels(s, r);
    ASSERT_TRUE(ids.ok()) << ids.error().message;
    ASSERT_EQ(ids.value().size(), 2u);
    EXPECT_EQ(s.project().items.size(), before + 2);
    EXPECT_DOUBLE_EQ(minZ(s, ids.value()[0]), 282);
    EXPECT_DOUBLE_EQ(minZ(s, ids.value()[1]), 582);
    EXPECT_EQ(s.selection().allItems(), ids.value());
    ASSERT_TRUE(s.undo().ok());
    EXPECT_EQ(s.project().items.size(), before);

    // A rule that does not fit names the numbers.
    r.rule = furniture::SpacingRule{SpacingMode::Positions, 0, 0, 0, {800}};
    auto bad = planDistributePanels(s.project(), s.resolved(), r);
    ASSERT_FALSE(bad.ok());
    EXPECT_NE(bad.error().message.find("720"), std::string::npos) << bad.error().message;
}

TEST(DistributePanels, PartitionsBetweenBottomAndTop) {
    Session s;
    s.newProject();
    ASSERT_TRUE(s.execute(project::commands::addItem(freePanel("bottom", PanelOrientation::Horizontal, 900, 400, {0, 0, 0}))).ok());
    ASSERT_TRUE(s.execute(project::commands::addItem(freePanel("top", PanelOrientation::Horizontal, 900, 400, {0, 0, 400}))).ok());
    DistributePanelsRequest r;
    r.orientation = *suggestedBoardOrientation(s.project(), *s.resolved(), {"bottom", "top"});
    EXPECT_EQ(r.orientation, PanelOrientation::VerticalSide);
    r.materialId = project::defaults::kParticleboard18;
    r.referenceIds = {"bottom", "top"};
    // As many as fit with >= 250 mm clear across 900 mm: n = floor((900 - 250) / 268) = 2,
    // clear (900 - 36) / 3 = 288 -> x = 288 and 594; 382 mm high (the gap), 400 deep.
    r.rule = furniture::SpacingRule{SpacingMode::MinGap, 0, 0, 250, {}};
    auto plan = planDistributePanels(s.project(), s.resolved(), r);
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    ASSERT_EQ(plan.value().panels.size(), 2u);
    EXPECT_DOUBLE_EQ(plan.value().panels[0].minCorner.x, 288);
    EXPECT_DOUBLE_EQ(plan.value().panels[1].minCorner.x, 594);
    EXPECT_DOUBLE_EQ(plan.value().panels[0].length, 382);
    EXPECT_DOUBLE_EQ(plan.value().panels[0].minCorner.z, 18);
}

TEST(ContextActionsRules, PanelsBetweenAndCloseEdgesAreOffered) {
    Session s;
    twoSides(s);
    s.selectItems({"left", "right"});
    auto plan = planContextMenu(s, {});
    EXPECT_TRUE(plan.has(ContextAction::PanelsBetween));
    EXPECT_TRUE(plan.has(ContextAction::CloseEdges));
    s.selectItem("left");
    EXPECT_FALSE(planContextMenu(s, {}).has(ContextAction::PanelsBetween));

    // Close with edge band: the lone side's front, back and top edges are visible; its lower
    // end W1 stands on the floor and stays raw.
    ASSERT_EQ(edgeTargets(s).size(), 1u);
    ASSERT_TRUE(s.execute(closeEdgesCommand(s, project::defaults::kAbs04, project::EdgeFilter::Visible).value()).ok());
    const auto& edges = s.project().findItem("left")->panel()->panel.edges;
    const domain::EdgeBandId abs04(project::defaults::kAbs04);
    EXPECT_EQ(edges[static_cast<std::size_t>(domain::EdgeSide::L1)], abs04);
    EXPECT_EQ(edges[static_cast<std::size_t>(domain::EdgeSide::L2)], abs04);
    EXPECT_EQ(edges[static_cast<std::size_t>(domain::EdgeSide::W2)], abs04);
    EXPECT_FALSE(edges[static_cast<std::size_t>(domain::EdgeSide::W1)].has_value());
    EXPECT_FALSE(s.project().findItem("right")->panel()->panel.edges[0].has_value()); // not selected
    s.setSelection({});
    EXPECT_FALSE(closeEdgesCommand(s, project::defaults::kAbs04, project::EdgeFilter::All).ok());
}

TEST(JointPatternInputs, EditPatternAndUsage) {
    Session s;
    s.newProject();
    ASSERT_TRUE(s.execute(project::commands::addItem(freePanel("side", PanelOrientation::VerticalSide, 720, 560, {0, 0, 0}))).ok());
    ASSERT_TRUE(s.execute(project::commands::addItem(freePanel("top", PanelOrientation::Horizontal, 800, 560, {0, 0, 720}))).ok());
    ASSERT_TRUE(s.execute(project::commands::autoConnect({}, project::ConnectorSettings{})).ok());
    ASSERT_EQ(s.project().joints.size(), 1u);
    JointPatternInput in = jointPatternInput(s.project().joints[0]);
    EXPECT_EQ(in.type, project::ConnectorType::Confirmat);
    EXPECT_TRUE(in.positions.isEmpty());
    in.positions = QStringLiteral("60; x");
    EXPECT_FALSE(jointPatternCommand(s.project(), "joint.1", in).ok());
    in.positions = QStringLiteral("60; 280; 500");
    in.type = project::ConnectorType::CamLock;
    in.addDowels = true;
    ASSERT_TRUE(s.execute(jointPatternCommand(s.project(), "joint.1", in).value()).ok());
    const project::Joint& j = s.project().joints[0];
    EXPECT_EQ(j.connector.positions, (std::vector<double>{60, 280, 500}));
    EXPECT_TRUE(j.connector.addDowels);
    EXPECT_TRUE(j.connector.hardwareId.empty());
    EXPECT_EQ(connectorUsageText(s.project(), project::ConnectorType::CamLock, {}), QStringLiteral("1 joint(s), 0 cabinet(s)"));
    EXPECT_FALSE(jointPatternCommand(s.project(), "joint.9", in).ok());
    // Dowels with a confirmat are dropped silently by the editor (the box is disabled there).
    in.type = project::ConnectorType::Confirmat;
    EXPECT_FALSE(editedJoint(j, in).value().connector.addDowels);
}

} // namespace fos::app::test
