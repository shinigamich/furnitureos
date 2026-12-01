// SPDX-License-Identifier: AGPL-3.0-only
// View-model of the "Connect panels" dialog and the inspector joint list (fos/app/joint_rows.hpp).
#include "fos/app/joint_rows.hpp"
#include "fos/app/session.hpp"
#include "test_support.hpp"

#include "fos/furniture/panel.hpp"

namespace fos::app::test {
namespace {

using furniture::PanelOrientation;
using project::ConnectorType;

project::Item panel(const std::string& id, PanelOrientation o, double length, double width, double x, double z) {
    project::PanelItem p;
    p.id = domain::AssemblyId(id);
    p.panel = furniture::makePanel(domain::PartId(id + "/panel"), id, domain::MaterialId(project::defaults::kParticleboard18));
    p.panel.orientation = o;
    for (auto [k, v] : {std::pair{"length", length}, std::pair{"width", width}, std::pair{"x", x}, std::pair{"z", z}})
        EXPECT_TRUE(p.panel.parameters.setValue(k, v).ok());
    project::Item item;
    item.definition = std::move(p);
    return item;
}

} // namespace

TEST(JointRows, DetectPreviewApplyAndInspectorList) {
    Session session;
    session.newProject();
    // Side x 0..18 (720 high, 560 deep) under a top x 0..800 at z 720.
    ASSERT_TRUE(session.execute(project::commands::addItem(panel("side", PanelOrientation::VerticalSide, 720, 560, 0, 0))).ok());
    ASSERT_TRUE(session.execute(project::commands::addItem(panel("top", PanelOrientation::Horizontal, 800, 560, 0, 720))).ok());
    ASSERT_NE(session.resolved(), nullptr);

    auto rows = jointRows(session.project(), *session.resolved(), {}, project::kDefaultContactTolerance);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].settings.type, ConnectorType::Confirmat); // suggestion for a butt joint
    EXPECT_FALSE(rows[0].jointId.has_value());
    EXPECT_TRUE(rows[0].description.contains(QStringLiteral("560 × 18 mm"))) << rows[0].description.toStdString();
    EXPECT_EQ(connectorChoices(project::ContactKind::EdgeToFace).size(), 6u);
    EXPECT_EQ(connectorChoices(project::ContactKind::FaceToFace).size(), 2u); // None, Screw

    // 560 mm -> 3 confirmats, 2 holes each; cam locks: 3 anchors + 3 bolt holes + 3 housings.
    auto p = previewJoint(*session.resolved(), rowJoint(rows[0], ConnectorType::Confirmat, 0.5));
    EXPECT_EQ(p.connectors, 3);
    EXPECT_EQ(p.holes, 6);
    p = previewJoint(*session.resolved(), rowJoint(rows[0], ConnectorType::CamLock, 0.5));
    EXPECT_EQ(p.holes, 9);
    EXPECT_TRUE(p.problem.isEmpty());

    // None on a new row: nothing to save.
    EXPECT_FALSE(applyJointRows(rows, {ConnectorType::None}, 0.5).has_value());
    auto command = applyJointRows(rows, {ConnectorType::Dowel}, 0.5);
    ASSERT_TRUE(command.has_value());
    ASSERT_TRUE(session.execute(*command).ok());
    ASSERT_EQ(session.project().joints.size(), 1u);

    rows = jointRows(session.project(), *session.resolved(), {"side", "top"}, 0.5);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].jointId.value_or(""), "joint.1");
    EXPECT_EQ(rows[0].settings.type, ConnectorType::Dowel);

    auto list = itemJointRows(session.project(), session.resolved(), "top");
    ASSERT_EQ(list.size(), 1u);
    EXPECT_EQ(list[0].otherItem, "side");
    EXPECT_TRUE(list[0].status.isEmpty()) << list[0].status.toStdString();
    // Moving the top away: the joint stays and the list shows why nothing is generated.
    ASSERT_TRUE(session.execute(project::commands::setPlacement("top", geometry::Transform::translation({0, 0, 50}))).ok());
    list = itemJointRows(session.project(), session.resolved(), "side");
    ASSERT_EQ(list.size(), 1u);
    EXPECT_TRUE(list[0].status.contains(QStringLiteral("no contact"))) << list[0].status.toStdString();
}

} // namespace fos::app::test
