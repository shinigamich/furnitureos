// SPDX-License-Identifier: AGPL-3.0-only
// Projection box selection (window / crossing) and stretch. Expectations are hand-computed.
#include "fos/app/panel_tools.hpp"
#include "fos/app/parameter_rows.hpp"
#include "fos/app/projection_select.hpp"
#include "fos/app/templates.hpp"
#include "test_support.hpp"

#include "fos/furniture/panel.hpp"

#include <algorithm>
#include <cmath>

namespace fos::app::test {
namespace {

using furniture::PanelOrientation;
using geometry::Rect2;
using geometry::Vec2;
using geometry::Vec3;
using PV = ProjectionView;

std::string addPanel(Session& s, double length, double width, geometry::Transform placement) {
    AddPanelRequest r;
    r.length = length;
    r.width = width;
    r.orientation = PanelOrientation::Horizontal;
    r.materialId = project::defaults::kParticleboard18;
    const auto id = applyAddPanel(s, r);
    EXPECT_TRUE(id.ok()) << (id.ok() ? "" : id.error().message);
    EXPECT_TRUE(s.execute(project::commands::setPlacement(id.value(), placement)).ok());
    return id.value();
}

geometry::Aabb box(const Session& s, const std::string& id) {
    const auto b = itemBounds(*s.resolved(), id);
    EXPECT_TRUE(b.has_value()) << id;
    return b.value_or(geometry::Aabb{});
}

double param(const Session& s, const std::string& id, const std::string& name) {
    const project::Item* item = s.project().findItem(id);
    const auto groups = item->cabinet() ? parameterGroups(*item->cabinet()) : parameterGroups(item->panel()->panel);
    for (const auto& g : groups)
        for (const auto& r : g.rows)
            if (r.name == name) return r.value;
    ADD_FAILURE() << "no parameter " << name;
    return 0;
}

/// Two horizontal panels: A 800 x 400 (x [100,900]) and B 400 x 400 (x [1000,1400]), z [300,318].
struct TwoPanels {
    Session s;
    std::string a, b;
    TwoPanels() {
        s.newProject();
        a = addPanel(s, 800, 400, geometry::Transform::translation({100, 50, 300}));
        b = addPanel(s, 400, 400, geometry::Transform::translation({1000, 50, 300}));
    }
    core::Result<StretchPlan> stretch(Rect2 r, Vec2 d) {
        return stretchInViewCommand(s.project(), *s.resolved(), PV::Front, r, d);
    }
};

bool has(const std::vector<std::string>& v, const std::string& id) { return std::find(v.begin(), v.end(), id) != v.end(); }

TEST(ProjectionSelect, WindowNeedsFullyInsideCrossingTouches) {
    TwoPanels f;
    const auto proj = projectParts(f.s, PV::Front);
    // Box u [0, 950], v [200, 400] holds A completely and cuts nothing of B.
    auto w = selectInWindow(proj, {{0, 200}, {950, 400}}, false);
    EXPECT_EQ(w.itemIds, std::vector<std::string>{f.a});
    EXPECT_EQ(w.partIds.size(), 1u);
    // Box u [850, 1100]: neither panel is completely inside; crossing takes both (A far to near order).
    EXPECT_TRUE(selectInWindow(proj, {{850, 200}, {1100, 400}}, false).itemIds.empty());
    auto c = selectInWindow(proj, {{850, 200}, {1100, 400}}, true);
    EXPECT_EQ(c.itemIds.size(), 2u);
    EXPECT_TRUE(has(c.itemIds, f.a) && has(c.itemIds, f.b));
    // Corner order does not matter; a box touching A's edge exactly counts for crossing only.
    EXPECT_EQ(selectInWindow(proj, {{950, 400}, {900, 200}}, true).itemIds, std::vector<std::string>{f.a});
    EXPECT_TRUE(selectInWindow(proj, {{950, 400}, {905, 200}}, true).itemIds.empty());
    // Deterministic and free of duplicates.
    EXPECT_EQ(selectInWindow(proj, {{-1e4, -1e4}, {1e4, 1e4}}, true).itemIds,
              selectInWindow(proj, {{-1e4, -1e4}, {1e4, 1e4}}, true).itemIds);
}

TEST(ProjectionSelect, CabinetOutlineSelectsItsItem) {
    Session s;
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet, TemplateSize{800, 820, 560}).ok());
    const std::string id = s.project().items.front().id();
    const auto proj = projectParts(s, PV::Front);
    const auto all = selectInWindow(proj, {{-10, -10}, {810, 830}}, false);
    EXPECT_EQ(all.itemIds, std::vector<std::string>{id});
    EXPECT_FALSE(all.partIds.empty());
    // A window inside the cabinet that holds no complete part selects nothing; crossing finds the
    // cabinet through its outline (no part id needed).
    EXPECT_TRUE(selectInWindow(proj, {{300, 300}, {310, 310}}, false).itemIds.empty());
    const auto c = selectInWindow(proj, {{300, 300}, {310, 310}}, true);
    EXPECT_TRUE(has(c.itemIds, id));
}

TEST(ProjectionSelect, StretchLengthensPanelFromItsRightEnd) {
    TwoPanels f;
    const auto plan = f.stretch({{850, 250}, {950, 400}}, {100, 0});
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    EXPECT_TRUE(plan.value().movedItemIds.empty());
    EXPECT_EQ(plan.value().stretchedItemIds, std::vector<std::string>{f.a});
    ASSERT_TRUE(f.s.execute(plan.value().command).ok());
    EXPECT_DOUBLE_EQ(param(f.s, f.a, "length"), 900);
    const auto b = box(f.s, f.a);
    EXPECT_NEAR(b.min.x, 100, 1e-6);
    EXPECT_NEAR(b.max.x, 1000, 1e-6);
}

TEST(ProjectionSelect, StretchMovesFullyEnclosedPanel) {
    TwoPanels f;
    const auto plan = f.stretch({{0, 250}, {950, 400}}, {0, 50});
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    EXPECT_EQ(plan.value().movedItemIds, std::vector<std::string>{f.a});
    EXPECT_TRUE(plan.value().stretchedItemIds.empty());
    ASSERT_TRUE(f.s.execute(plan.value().command).ok());
    EXPECT_NEAR(box(f.s, f.a).min.z, 350, 1e-6);
    EXPECT_NEAR(box(f.s, f.a).max.z, 368, 1e-6);
    EXPECT_NEAR(box(f.s, f.b).min.z, 300, 1e-6);
}

TEST(ProjectionSelect, StretchOfCabinetOutlineEdgeChangesWidth) {
    Session s;
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet, TemplateSize{800, 820, 560}).ok());
    const std::string id = s.project().items.front().id();
    // Box over the right side only: the outline's right edge (u = 800) is inside, the top edge
    // (v = 820) also, but delta.v is 0.
    const auto plan = stretchInViewCommand(s.project(), *s.resolved(), PV::Front, {{790, -10}, {850, 830}}, {50, 0});
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    EXPECT_EQ(plan.value().stretchedItemIds, std::vector<std::string>{id});
    ASSERT_TRUE(s.execute(plan.value().command).ok());
    EXPECT_DOUBLE_EQ(param(s, id, "width"), 850);
    EXPECT_DOUBLE_EQ(param(s, id, "height"), 820);
}

TEST(ProjectionSelect, StretchOfTwoPanelsIsOneUndoStep) {
    TwoPanels f;
    // A's right end (900) and B's left end (1000) are in the box: A gets 100 longer, B 100 shorter.
    const auto plan = f.stretch({{850, 250}, {1100, 400}}, {100, 0});
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    EXPECT_EQ(plan.value().stretchedItemIds.size(), 2u);
    ASSERT_TRUE(f.s.execute(plan.value().command).ok());
    EXPECT_DOUBLE_EQ(param(f.s, f.a, "length"), 900);
    EXPECT_DOUBLE_EQ(param(f.s, f.b, "length"), 300);
    EXPECT_NEAR(box(f.s, f.b).min.x, 1100, 1e-6);
    ASSERT_TRUE(f.s.undo().ok());
    EXPECT_DOUBLE_EQ(param(f.s, f.a, "length"), 800);
    EXPECT_DOUBLE_EQ(param(f.s, f.b, "length"), 400);
    EXPECT_NEAR(box(f.s, f.b).min.x, 1000, 1e-6);
}

TEST(ProjectionSelect, BothEdgesInTheBoxTranslateAlongThatAxis) {
    TwoPanels f;
    // v range of the box cuts through A, but both its vertical edges (u 100 and 900) are inside.
    const auto plan = f.stretch({{50, 305}, {950, 310}}, {25, 0});
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    ASSERT_TRUE(f.s.execute(plan.value().command).ok());
    EXPECT_DOUBLE_EQ(param(f.s, f.a, "length"), 800);
    EXPECT_NEAR(box(f.s, f.a).min.x, 125, 1e-6);
}

TEST(ProjectionSelect, StretchRefusedWhenCrossedEdgeIsReadOnly) {
    TwoPanels f;
    auto tilted = geometry::Transform::rotationZ(30);
    tilted.origin = {0, 2000, 0};
    const std::string c = addPanel(f.s, 500, 300, tilted);
    const auto proj = projectParts(f.s, PV::Front);
    const ProjectedPart* part = nullptr;
    for (const auto& p : proj.parts)
        if (p.itemId == c) part = &p;
    ASSERT_NE(part, nullptr);
    ASSERT_FALSE(part->edge(ViewSide::Right).mapping.editable());
    const double right = part->rect.max.x;
    const auto before = param(f.s, f.a, "length");
    // The box also crosses A's right end, which alone would stretch fine: nothing may change.
    const auto plan = f.stretch({{right - 5, -100}, {right + 5, 1e4}}, {10, 0});
    ASSERT_FALSE(plan.ok());
    EXPECT_FALSE(plan.error().message.empty());
    EXPECT_DOUBLE_EQ(param(f.s, f.a, "length"), before);
    const auto both = f.stretch({{850, -100}, {right + 5, 1e4}}, {10, 0});
    EXPECT_FALSE(both.ok());
}

TEST(ProjectionSelect, ZeroDeltaEmptyBoxAndTooSmallResultAreRefused) {
    TwoPanels f;
    EXPECT_FALSE(f.stretch({{850, 250}, {950, 400}}, {0, 0}).ok());
    EXPECT_FALSE(f.stretch({{850, 250}, {950, 400}}, {std::nan(""), 0}).ok());
    EXPECT_FALSE(f.stretch({{5000, 5000}, {5100, 5100}}, {10, 0}).ok());  // nothing in the box
    EXPECT_FALSE(f.stretch({{850, 250}, {950, 400}}, {-800, 0}).ok());    // length would be 0
    EXPECT_DOUBLE_EQ(param(f.s, f.a, "length"), 800);
}

} // namespace
} // namespace fos::app::test
