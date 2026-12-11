// SPDX-License-Identifier: AGPL-3.0-only
// Bent free panels (ADR-0009) in the .fosp payload and through the undoable bend command.
#include "test_support.hpp"

#include "fos/furniture/panel.hpp"
#include "fos/project/bend.hpp"
#include "fos/project/codec.hpp"

#include <cmath>

namespace fos::project::test {
namespace {

const char* kSavedAt = "2026-12-10T12:00:00Z";
constexpr double kHalfPi = 3.14159265358979323846 / 2;

domain::PartBend quarter() {
    domain::PartBend b;
    b.radius = 300;
    b.angle = 90;
    b.straightBefore = 100;
    return b;
}

/// A flat 1000 x 700 panel of 18 mm particleboard, standing as a front.
PanelItem flatPanel() {
    PanelItem panel;
    panel.id = domain::AssemblyId("door");
    panel.panel = furniture::makePanel(domain::PartId("door/panel"), "Radius door",
                                       domain::MaterialId(defaults::kParticleboard18));
    panel.panel.orientation = furniture::PanelOrientation::VerticalFront;
    EXPECT_TRUE(panel.panel.parameters.setValue("length", 1000).ok());
    EXPECT_TRUE(panel.panel.parameters.setValue("width", 700).ok());
    return panel;
}

Document docWithPanel() {
    Project p = newProject(meta());
    p.items.push_back(Item{flatPanel(), formats::Json::object()});
    return Document(p);
}

std::string state(const Document& d) { return projectToJson(d.project()).dump(); }

} // namespace

TEST(ProjectBend, SaveReloadRoundTripIsLossless) {
    Project p = newProject(meta());
    PanelItem panel = flatPanel();
    domain::PartBend b = quarter();
    b.direction = domain::BendDirection::TowardB;
    b.developedOn = domain::BendSurface::Outer;
    panel.panel.bend = b;
    p.items.push_back(Item{panel, formats::Json::object()});
    auto text = serializeProject(p, kSavedAt);
    ASSERT_TRUE(text.ok()) << text.error().message;
    EXPECT_NE(text.value().find("\"bend\""), std::string::npos);
    auto loaded = parseProject(text.value());
    ASSERT_TRUE(loaded.ok()) << loaded.error().message;
    EXPECT_FALSE(core::hasErrors(loaded.value().diagnostics));
    ASSERT_TRUE(loaded.value().project.items[0].panel()->panel.bend.has_value());
    EXPECT_EQ(*loaded.value().project.items[0].panel()->panel.bend, b);
    EXPECT_EQ(serializeProject(loaded.value().project, kSavedAt).value(), text.value());
    // The resolved part is bent.
    const domain::Part* part = findPart(loaded.value().resolved, "door/panel");
    ASSERT_NE(part, nullptr);
    EXPECT_TRUE(domain::isBent(*part));
}

TEST(ProjectBend, FlatPanelsHaveNoBendKey) {
    Project p = newProject(meta());
    p.items.push_back(Item{flatPanel(), formats::Json::object()});
    auto text = serializeProject(p, kSavedAt);
    ASSERT_TRUE(text.ok());
    EXPECT_EQ(text.value().find("\"bend\""), std::string::npos);
}

TEST(ProjectBend, BadBendInFileIsRefused) {
    Project p = newProject(meta());
    p.items.push_back(Item{flatPanel(), formats::Json::object()});
    formats::Json j = projectToJson(p);
    j["items"][0]["bend"] = formats::Json{{"radius", 300}, {"angle", 90}, {"direction", "up"}};
    auto back = projectFromJson(j);
    ASSERT_FALSE(back.ok());
    EXPECT_NE(back.error().message.find("/bend/direction"), std::string::npos) << back.error().message;
}

TEST(ProjectBend, CommandKeepsTheStraightAfterAndUndoes) {
    Document doc = docWithPanel();
    const std::string before = state(doc);
    // Lead-in 100, quarter bend R 300 inner (neutral R 309), lead-out 50: length = 150 + pi/2 * 309.
    ASSERT_TRUE(doc.execute(commands::setPanelBend("door", quarter(), 50.0)).ok());
    EXPECT_EQ(doc.undoCount(), 1u);
    auto info = panelBend(doc.project(), "door");
    ASSERT_TRUE(info.ok());
    ASSERT_TRUE(info.value().has_value());
    EXPECT_NEAR(info.value()->length, 150 + kHalfPi * 309, 1e-9);
    EXPECT_NEAR(info.value()->straightAfter, 50, 1e-9);
    EXPECT_NEAR(info.value()->arcLength, kHalfPi * 309, 1e-9);
    EXPECT_DOUBLE_EQ(info.value()->thickness, 18);
    EXPECT_FALSE(info.value()->lengthIsExpression);
    const domain::Part* part = findPart(resolved(doc.project()), "door/panel");
    ASSERT_NE(part, nullptr);
    EXPECT_TRUE(domain::isBent(*part));
    // VerticalFront, box minimum corner stays at (0, 0, 0): bent body 418 wide in X, 368 deep in Y.
    const geometry::Aabb box = part->bounds();
    EXPECT_NEAR(box.min.x, 0, 1e-9);
    EXPECT_NEAR(box.min.y, 0, 1e-9);
    EXPECT_NEAR(box.max.x, 418, 1e-9);
    EXPECT_NEAR(box.max.y, 368, 1e-9);
    ASSERT_TRUE(doc.undo().ok());
    EXPECT_EQ(state(doc), before);
}

TEST(ProjectBend, CommandWithoutStraightAfterKeepsTheLength) {
    Document doc = docWithPanel();
    ASSERT_TRUE(doc.execute(commands::setPanelBend("door", quarter())).ok());
    auto info = panelBend(doc.project(), "door");
    ASSERT_TRUE(info.ok() && info.value().has_value());
    EXPECT_DOUBLE_EQ(info.value()->length, 1000);
    EXPECT_NEAR(info.value()->straightAfter, 1000 - 100 - kHalfPi * 309, 1e-9);
    // Removing the bend keeps the flat blank.
    ASSERT_TRUE(doc.execute(commands::setPanelBend("door", std::nullopt)).ok());
    auto flat = panelBend(doc.project(), "door");
    ASSERT_TRUE(flat.ok());
    EXPECT_FALSE(flat.value().has_value());
    EXPECT_DOUBLE_EQ(doc.project().items[0].panel()->panel.parameters.value("length").value(), 1000);
}

TEST(ProjectBend, InvalidBendsChangeNothing) {
    Document doc = docWithPanel();
    const std::string before = state(doc);
    domain::PartBend b = quarter();
    b.straightBefore = 900; // 900 + 485 > 1000
    auto r = doc.execute(commands::setPanelBend("door", b));
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.error().message.find("shorter than"), std::string::npos) << r.error().message;
    EXPECT_FALSE(doc.execute(commands::setPanelBend("door", quarter(), -1.0)).ok());
    EXPECT_FALSE(doc.execute(commands::setPanelBend("nope", quarter())).ok());
    EXPECT_EQ(state(doc), before);
    EXPECT_EQ(doc.undoCount(), 0u);
    // An expression length cannot be recomputed from the straights.
    ASSERT_TRUE(doc.execute(commands::setParameterExpression("door", "length", "500 * 2")).ok());
    auto expr = doc.execute(commands::setPanelBend("door", quarter(), 50.0));
    ASSERT_FALSE(expr.ok());
    EXPECT_NE(expr.error().message.find("expression"), std::string::npos);
    ASSERT_TRUE(doc.execute(commands::setPanelBend("door", quarter())).ok());
    EXPECT_TRUE(panelBend(doc.project(), "door").value()->lengthIsExpression);
}

TEST(ProjectBend, CabinetIsNotBendable) {
    Project p = newProject(meta());
    p.items.push_back(baseCabinetItem());
    Document doc(p);
    EXPECT_FALSE(doc.execute(commands::setPanelBend("cab1", quarter())).ok());
    EXPECT_FALSE(panelBend(doc.project(), "cab1").ok());
}

} // namespace fos::project::test
