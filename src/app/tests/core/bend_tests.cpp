// SPDX-License-Identifier: AGPL-3.0-only
// Bend section view-model (ADR-0009): rows <-> setPanelBend, refusals, undo.
#include "fos/app/bend_rows.hpp"
#include "fos/furniture/panel.hpp"
#include "test_support.hpp"

#include <numbers>

namespace fos::app::test {
namespace {

constexpr double kPi = std::numbers::pi;

void addPanel(Session& s) {
    project::Item item{project::PanelItem{
        domain::AssemblyId("p1"), geometry::Transform{},
        furniture::makePanel(domain::PartId("p1/panel"), "Door", domain::MaterialId(project::defaults::kParticleboard18))}};
    ASSERT_TRUE(s.execute(project::commands::addItem(item)).ok());
}

BendInput quarter() {
    BendInput in;
    in.bent = true;
    in.radius = QStringLiteral("300 mm");
    in.angle = QStringLiteral("90°");
    in.straightBefore = QStringLiteral("100");
    in.straightAfter = QStringLiteral("50");
    return in;
}

TEST(BendRows, ParsesNumbersAndLeavesGeometryToTheDomain) {
    EXPECT_EQ(bendRequest(BendInput{}).value(), BendRequest{}); // not bent: remove

    BendInput in = quarter();
    in.direction = domain::BendDirection::TowardB;
    in.radiusOn = domain::BendSurface::Outer;
    in.developedOn = domain::BendSurface::Inner;
    in.straightBefore = QStringLiteral("12,5");
    const auto r = bendRequest(in);
    ASSERT_TRUE(r.ok());
    ASSERT_TRUE(r.value().bend.has_value());
    const domain::PartBend& b = *r.value().bend;
    EXPECT_DOUBLE_EQ(b.radius, 300);
    EXPECT_DOUBLE_EQ(b.angle, 90);
    EXPECT_DOUBLE_EQ(b.straightBefore, 12.5);
    EXPECT_EQ(b.direction, domain::BendDirection::TowardB);
    EXPECT_EQ(b.radiusOn, domain::BendSurface::Outer);
    EXPECT_EQ(b.developedOn, domain::BendSurface::Inner);
    EXPECT_EQ(r.value().straightAfter, std::optional<double>(50));

    in.straightAfter.clear(); // keep the length
    EXPECT_FALSE(bendRequest(in).value().straightAfter.has_value());

    // A radius of 5000 or an angle of 400 is not judged here (domain::checkBend does that).
    in.angle = QStringLiteral("400");
    EXPECT_TRUE(bendRequest(in).ok());
}

TEST(BendRows, RefusesTextThatIsNotANumber) {
    BendInput in = quarter();
    in.radius.clear();
    auto r = bendRequest(in);
    ASSERT_FALSE(r.ok());
    EXPECT_EQ(r.error().message, "Enter the bend radius.");
    in = quarter();
    in.angle = QStringLiteral("right");
    r = bendRequest(in);
    ASSERT_FALSE(r.ok());
    EXPECT_EQ(r.error().message, "The bend angle “right” is not a number.");
    in = quarter();
    in.straightAfter = QStringLiteral("a bit");
    r = bendRequest(in);
    ASSERT_FALSE(r.ok());
    EXPECT_EQ(r.error().message, "The straight after the bend “a bit” is not a number.");
}

// R 300 inner, 18 mm board: neutral radius 309, arc pi/2 x 309 = 485.38; flat blank
// 100 + 485.38 + 50 = 635.38.
TEST(BendRows, ApplyBendsThePanelAndUndoRestoresIt) {
    Session s;
    s.newProject();
    addPanel(s);
    EXPECT_EQ(bendInput(project::panelBend(s.project(), "p1").value()), BendInput{});
    EXPECT_TRUE(bendSummary(std::nullopt).isEmpty());

    ASSERT_TRUE(applyBend(s, "p1", quarter()).ok());
    const domain::Part* p = part(s, "p1/panel");
    ASSERT_NE(p, nullptr);
    ASSERT_TRUE(p->bend.has_value());
    EXPECT_NEAR(p->length, 150 + kPi / 2 * 309, 1e-9);
    const auto info = project::panelBend(s.project(), "p1").value();
    ASSERT_TRUE(info.has_value());
    const BendInput back = bendInput(info);
    EXPECT_TRUE(back.bent);
    EXPECT_EQ(back.radius, QStringLiteral("300"));
    EXPECT_EQ(back.angle, QStringLiteral("90"));
    EXPECT_EQ(back.straightBefore, QStringLiteral("100"));
    EXPECT_EQ(back.straightAfter, QStringLiteral("50"));
    EXPECT_EQ(bendSummary(info),
              QStringLiteral("Flat blank 635.4 mm; arc 485.4 mm on the neutral layer (middle); lead-out 50 mm"));

    // A radius the board cannot have is refused by the domain and changes nothing.
    BendInput bad = quarter();
    bad.radius = QStringLiteral("10");
    bad.radiusOn = domain::BendSurface::Outer; // inner radius 10 - 18 < 0
    const auto revision = s.revision();
    const auto refused = applyBend(s, "p1", bad);
    ASSERT_FALSE(refused.ok());
    EXPECT_NE(refused.error().message.find("no inner radius"), std::string::npos);
    EXPECT_EQ(s.revision(), revision);

    // Unticking removes the bend and keeps the flat blank length.
    ASSERT_TRUE(applyBend(s, "p1", BendInput{}).ok());
    EXPECT_FALSE(part(s, "p1/panel")->bend.has_value());
    EXPECT_NEAR(part(s, "p1/panel")->length, 150 + kPi / 2 * 309, 1e-9);

    ASSERT_TRUE(s.undo().ok()); // bent again
    EXPECT_TRUE(part(s, "p1/panel")->bend.has_value());
    ASSERT_TRUE(s.undo().ok()); // flat 600 again
    EXPECT_FALSE(part(s, "p1/panel")->bend.has_value());
    EXPECT_NEAR(part(s, "p1/panel")->length, 600, 1e-9);
}

} // namespace
} // namespace fos::app::test
