// SPDX-License-Identifier: AGPL-3.0-only
// Inspector placement fields (placement_fields.hpp) and the value box fields (ValueFields).
#include "fos/app/edit_tools.hpp"
#include "fos/app/placement_fields.hpp"
#include "fos/app/templates.hpp"
#include "fos/app/tools3d_entry.hpp"
#include "test_support.hpp"

#include "fos/furniture/panel.hpp"

namespace fos::app::test {
namespace {

using geometry::Transform;
using geometry::Vec3;

/// Horizontal 600 x 300 x 18 panel (pb18) at the origin: box [0,600] x [0,300] x [0,18].
struct OnePanel {
    Session s;
    OnePanel() {
        s.newProject();
        auto panel = furniture::makePanel(domain::PartId("p1/panel"), "Shelf",
                                          domain::MaterialId(project::defaults::kParticleboard18));
        project::Item item{project::PanelItem{domain::AssemblyId("p1"), Transform::identity(), std::move(panel)}};
        EXPECT_TRUE(s.execute(project::commands::addItem(std::move(item))).ok());
    }
    geometry::Aabb box() const { return itemBounds(*s.resolved(), "p1").value(); }
};

TEST(PlacementFields, EulerAnglesRoundTripAndExactQuarterTurns) {
    const auto e = eulerAngles(rotationFromEuler({30, -20, 135}));
    EXPECT_NEAR(e.x, 30, 1e-9);
    EXPECT_NEAR(e.y, -20, 1e-9);
    EXPECT_NEAR(e.z, 135, 1e-9);
    // Rz(90): the child X axis is project +Y exactly (no cos/sin round-off).
    const auto r = rotationFromEuler({0, 0, 90});
    EXPECT_EQ(r.xAxis.x, 0.0);
    EXPECT_EQ(r.xAxis.y, 1.0);
    EXPECT_EQ(eulerAngles(r).z, 90.0);
    // -180 normalises to 180; identity gives zeros.
    EXPECT_EQ(eulerAngles(rotationFromEuler({0, 0, -180})).z, 180.0);
    const auto zero = eulerAngles(Transform::identity());
    EXPECT_EQ(zero.x, 0.0);
    EXPECT_EQ(zero.y, 0.0);
    EXPECT_EQ(zero.z, 0.0);
}

TEST(PlacementFields, ViewOfFreePanel) {
    OnePanel t;
    const auto v = placementView(t.s.project(), *t.s.resolved(), "p1");
    ASSERT_TRUE(v.has_value());
    EXPECT_TRUE(v->freePanel);
    EXPECT_DOUBLE_EQ(v->length, 600);
    EXPECT_DOUBLE_EQ(v->width, 300);
    EXPECT_DOUBLE_EQ(v->thickness, 18);
    EXPECT_DOUBLE_EQ(v->size.z, 18);
    EXPECT_FALSE(placementView(t.s.project(), *t.s.resolved(), "nope").has_value());
}

TEST(PlacementFields, ExpressionMovesInOneUndoStep) {
    OnePanel t;
    const auto before = t.s.document().undoCount();
    ASSERT_TRUE(applyPlacementInput(t.s, "p1", PlacementField::X, QStringLiteral("600-18")).ok());
    EXPECT_EQ(t.s.document().undoCount(), before + 1);
    EXPECT_NEAR(t.box().min.x, 582, 1e-9); // 600 - 18
    EXPECT_NEAR(t.box().max.x, 1182, 1e-9); // 582 + 600
    // An expression over the panel's own parameters: width / 2 = 150.
    ASSERT_TRUE(applyPlacementInput(t.s, "p1", PlacementField::Z, QStringLiteral("width / 2")).ok());
    EXPECT_NEAR(t.box().min.z, 150, 1e-9);
    // Same value again: nothing executed.
    const auto count = t.s.document().undoCount();
    ASSERT_TRUE(applyPlacementInput(t.s, "p1", PlacementField::Z, QStringLiteral("150 mm")).ok());
    EXPECT_EQ(t.s.document().undoCount(), count);
    ASSERT_TRUE(t.s.undo().ok());
    ASSERT_TRUE(t.s.undo().ok());
    EXPECT_NEAR(t.box().min.x, 0, 1e-9);
    EXPECT_NEAR(t.box().min.z, 0, 1e-9);
}

TEST(PlacementFields, RotationTurnsAboutBoxCentre) {
    OnePanel t;
    ASSERT_TRUE(applyPlacementInput(t.s, "p1", PlacementField::RotateZ, QStringLiteral("90")).ok());
    // Centre (300, 150, 9) stays; 600 along X becomes 600 along Y: x [150, 450], y [-150, 450].
    const auto b = t.box();
    EXPECT_NEAR(b.min.x, 150, 1e-9);
    EXPECT_NEAR(b.max.x, 450, 1e-9);
    EXPECT_NEAR(b.min.y, -150, 1e-9);
    EXPECT_NEAR(b.max.y, 450, 1e-9);
    EXPECT_NEAR(b.min.z, 0, 1e-9);
    EXPECT_EQ(placementView(t.s.project(), *t.s.resolved(), "p1")->rotation.z, 90.0);
    // Stand the panel up about X: 300 along Y becomes 300 along Z about centre z = 9:
    // z [9 - 150, 9 + 150] = [-141, 159]; y keeps... the X axis of the turn leaves x unchanged.
    ASSERT_TRUE(applyPlacementInput(t.s, "p1", PlacementField::RotateZ, QStringLiteral("0")).ok());
    ASSERT_TRUE(applyPlacementInput(t.s, "p1", PlacementField::RotateX, QStringLiteral("90")).ok());
    const auto u = t.box();
    EXPECT_NEAR(u.min.x, 0, 1e-9);
    EXPECT_NEAR(u.max.x, 600, 1e-9);
    EXPECT_NEAR(u.min.z, -141, 1e-9);
    EXPECT_NEAR(u.max.z, 159, 1e-9);
    EXPECT_NEAR(u.max.y - u.min.y, 18, 1e-9);
}

TEST(PlacementFields, PanelSizeAndRefusals) {
    OnePanel t;
    ASSERT_TRUE(applyPlacementInput(t.s, "p1", PlacementField::Length, QStringLiteral("width + 100")).ok());
    EXPECT_DOUBLE_EQ(placementView(t.s.project(), *t.s.resolved(), "p1")->length, 400); // 300 + 100
    const auto count = t.s.document().undoCount();
    EXPECT_FALSE(applyPlacementInput(t.s, "p1", PlacementField::Width, QStringLiteral("")).ok());
    EXPECT_FALSE(applyPlacementInput(t.s, "p1", PlacementField::Width, QStringLiteral("3 +")).ok());
    EXPECT_FALSE(applyPlacementInput(t.s, "p1", PlacementField::Width, QStringLiteral("nosuch * 2")).ok());
    EXPECT_FALSE(applyPlacementInput(t.s, "p1", PlacementField::Width, QStringLiteral("-5")).ok()); // generator refuses
    EXPECT_EQ(t.s.document().undoCount(), count);

    Session c;
    ASSERT_TRUE(c.newFromTemplate(TemplateKind::BaseCabinet, TemplateSize{800, 820, 560}).ok());
    const std::string id = c.project().items.front().id();
    const auto rx = placementCommand(c.project(), *c.resolved(), id, PlacementField::RotateX, 90);
    ASSERT_FALSE(rx.ok());
    EXPECT_EQ(rx.error().code, core::ErrorCode::InvalidArgument);
    EXPECT_FALSE(placementCommand(c.project(), *c.resolved(), id, PlacementField::Length, 500).ok());
    EXPECT_FALSE(placementView(c.project(), *c.resolved(), id)->freePanel);
    ASSERT_TRUE(applyPlacementInput(c, id, PlacementField::Y, QStringLiteral("100")).ok());
    EXPECT_NEAR(itemBounds(*c.resolved(), id)->min.y, 100, 1e-9);
}

// --- value box fields ---------------------------------------------------------------------

void type(ValueFields& f, const QString& text, bool sep = true) {
    for (QChar c : text) f.feed(c, sep);
}

TEST(ValueFields, SeparatorTabBackspaceAndLiveValues) {
    ValueFields f;
    f.define({{QStringLiteral("X"), ValueKind::Length, 12, {}}, {QStringLiteral("Y"), ValueKind::Length, 34, {}}});
    EXPECT_FALSE(f.anyTyped());
    EXPECT_EQ(f.values().value(), (std::vector<double>{12, 34})); // live values
    type(f, QStringLiteral("600x400"));
    EXPECT_EQ(f.field(0).typed, QStringLiteral("600"));
    EXPECT_EQ(f.field(1).typed, QStringLiteral("400"));
    EXPECT_EQ(f.active(), 1u);
    EXPECT_FALSE(f.feed(QLatin1Char('x'), true)); // no field after the last
    // Backspace empties field 1 and then continues into field 0.
    for (int i = 0; i < 4; ++i) EXPECT_TRUE(f.backspace());
    EXPECT_EQ(f.active(), 0u);
    EXPECT_EQ(f.field(0).typed, QStringLiteral("60"));
    EXPECT_TRUE(f.field(1).typed.isEmpty());
    // Tab to field 1, type a negative number; field 0 keeps 60.
    EXPECT_TRUE(f.next());
    type(f, QStringLiteral("-2,5"));
    EXPECT_EQ(f.values().value(), (std::vector<double>{60, -2.5}));
    EXPECT_TRUE(f.next()); // wraps to 0
    EXPECT_EQ(f.active(), 0u);
    EXPECT_TRUE(f.previous());
    EXPECT_EQ(f.active(), 1u);
    f.setLive(0, 99);
    f.clearTyped();
    EXPECT_EQ(f.values().value(), (std::vector<double>{99, 34}));
    EXPECT_FALSE(f.backspace());
}

TEST(ValueFields, InvalidTextAndSingleField) {
    ValueFields f;
    f.define({{QString(), ValueKind::Angle, 90, {}}});
    EXPECT_FALSE(f.next()); // one field: Tab is not consumed
    type(f, QStringLiteral("-"));
    EXPECT_FALSE(f.values().ok()); // "-" alone is not an angle
    EXPECT_FALSE(f.feed(QLatin1Char('x'), true));
    EXPECT_FALSE(f.feed(QLatin1Char('a'), true));
    type(f, QStringLiteral("45"));
    const auto typed = f.typedValues();
    ASSERT_TRUE(typed.ok());
    EXPECT_EQ(*typed.value()[0], -45.0);
}

} // namespace
} // namespace fos::app::test
