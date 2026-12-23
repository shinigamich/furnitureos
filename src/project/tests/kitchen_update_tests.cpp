// SPDX-License-Identifier: AGPL-3.0-only
// Stored worktop / plinth requests (kitchen_update.hpp) and L-shaped worktops (worktop.hpp).
#include "test_support.hpp"

#include "fos/furniture/edit.hpp"
#include "fos/furniture/parameters.hpp"
#include "fos/project/codec.hpp"
#include "fos/project/document.hpp"
#include "fos/project/group.hpp"
#include "fos/project/group_commands.hpp"
#include "fos/project/kitchen_update.hpp"

#include <algorithm>

namespace fos::project::test {
namespace {

Item cabinetAt(const std::string& id, const geometry::Transform& at) {
    Item item = baseCabinetItem(id);
    item.cabinet()->placement = at;
    return item;
}

/// `count` 600 mm base cabinets "cab1".. side by side from x = 0.
Project kitchen(int count) {
    Project p = newProject(meta());
    for (int i = 0; i < count; ++i)
        p.items.push_back(cabinetAt("cab" + std::to_string(i + 1), geometry::Transform::translation({600.0 * i, 0, 0})));
    return p;
}

/// Bounds of one base cabinet in its own frame: x 0 .. 600, y front .. back.
geometry::Aabb cabinetBounds() {
    Project p = kitchen(1);
    auto a = generateItem(p, "cab1");
    EXPECT_TRUE(a.ok());
    return a.value().bounds();
}

WorktopRequest straight(int count) {
    WorktopRequest r;
    for (int i = 0; i < count; ++i) r.itemIds.push_back("cab" + std::to_string(i + 1));
    r.cutouts.push_back({WorktopCutoutKind::Sink, 600, 780, 480, 0, std::nullopt});
    return r;
}

void widen(Project& p, const std::string& id, double width) {
    ASSERT_TRUE(commands::setParameter(id, furniture::param::kWidth, width).apply(p).ok());
}

double lengthOf(const Project& p, const std::string& id) {
    return p.findItem(id)->panel()->panel.parameters.value(furniture::panel_param::kLength).value();
}

geometry::Aabb worldBox(const Project& p, const std::string& id) {
    const Resolved r = resolved(p);
    const domain::Part* part = findPart(r, id + "/panel");
    EXPECT_NE(part, nullptr) << id;
    if (part == nullptr) return {};
    return part->bounds().transformed(p.findItem(id)->placement());
}

TEST(ProjectKitchenUpdate, FollowsAWiderCabinetInOneUndoStep) {
    Project start = kitchen(2);
    ASSERT_TRUE(addWorktop(start, straight(2)).ok());
    Document doc(start);
    ASSERT_EQ(planKitchenUpdate(doc.project()).size(), 1u);
    EXPECT_FALSE(planKitchenUpdate(doc.project())[0].changed);
    EXPECT_FALSE(doc.execute(commands::updateKitchen()).ok()) << "nothing to do is a refusal";

    ASSERT_TRUE(doc.execute(commands::setParameter("cab2", furniture::param::kWidth, 900)).ok());
    const auto status = planKitchenUpdate(doc.project());
    ASSERT_EQ(status.size(), 1u);
    EXPECT_EQ(status[0].problem, KitchenProblem::None) << status[0].message;
    EXPECT_TRUE(status[0].changed);
    EXPECT_TRUE(status[0].handEdits.empty());
    ASSERT_EQ(status[0].pieces.size(), 1u);
    EXPECT_NEAR(status[0].pieces[0].oldLength, 1200, 1e-9);
    EXPECT_NEAR(status[0].pieces[0].newLength, 1500, 1e-9);

    const std::size_t steps = doc.undoCount();
    ASSERT_TRUE(doc.execute(commands::updateKitchen()).ok());
    EXPECT_EQ(doc.undoCount(), steps + 1);
    EXPECT_NEAR(lengthOf(doc.project(), "worktop"), 1500, 1e-9);
    // The sink stays 600 from the run start: 600 - 390 = 210 .. 990.
    const Resolved r = resolved(doc.project());
    const domain::Part* part = findPart(r, "worktop/panel");
    ASSERT_NE(part, nullptr);
    ASSERT_TRUE(part->shape.has_value());
    const geometry::Rect2 c = geometry::bounds(part->shape->cutouts.at(0));
    EXPECT_NEAR(c.min.x, 210, 1e-6);
    EXPECT_NEAR(c.max.x, 990, 1e-6);
    EXPECT_FALSE(planKitchenUpdate(doc.project())[0].changed);
    ASSERT_TRUE(doc.undo().ok());
    EXPECT_NEAR(lengthOf(doc.project(), "worktop"), 1200, 1e-9);
}

TEST(ProjectKitchenUpdate, StoredRecordSurvivesTheFileAndUnknownToOthersIsAnItemKey) {
    Project p = kitchen(2);
    ASSERT_TRUE(addWorktop(p, straight(2)).ok());
    ASSERT_TRUE(p.findItem("worktop")->extra.contains(kKitchenBuildKey));
    auto loaded = projectFromJson(projectToJson(p));
    ASSERT_TRUE(loaded.ok()) << loaded.error().message;
    const auto stored = storedKitchenBuild(loaded.value(), "worktop");
    ASSERT_TRUE(stored.ok()) << stored.error().message;
    ASSERT_TRUE(stored.value().worktop.has_value());
    const WorktopRequest& r = *stored.value().worktop;
    EXPECT_EQ(r.itemIds, (std::vector<std::string>{"cab1", "cab2"}));
    EXPECT_EQ(r.materialId, kGenericWorktopMaterial); // the material actually used
    EXPECT_EQ(r.frontBandId, kGenericWorktopEdgeBand);
    ASSERT_EQ(r.cutouts.size(), 1u);
    EXPECT_NEAR(r.cutouts[0].centerX, 600, 1e-9);
    EXPECT_TRUE(stored.value().handEdits.empty());
}

TEST(ProjectKitchenUpdate, MissingTurnedAndOldTopsAreNamedAndLeftAlone) {
    Project p = kitchen(2);
    ASSERT_TRUE(addWorktop(p, straight(2)).ok());

    Project turned = p;
    turned.findItem("cab2")->cabinet()->placement =
        geometry::Transform{{0, 1, 0}, {-1, 0, 0}, {0, 0, 1}, {1200, 0, 0}};
    auto s = planKitchenUpdate(turned);
    ASSERT_EQ(s.size(), 1u);
    EXPECT_EQ(s[0].problem, KitchenProblem::CabinetTurned);
    ASSERT_EQ(s[0].cabinets.size(), 1u);
    EXPECT_NE(s[0].cabinets[0].find("cab2"), std::string::npos);
    EXPECT_FALSE(commands::updateKitchen().apply(turned).ok());

    Project deleted = p;
    ASSERT_TRUE(commands::removeItem("cab2").apply(deleted).ok());
    s = planKitchenUpdate(deleted);
    EXPECT_EQ(s[0].problem, KitchenProblem::CabinetMissing);
    EXPECT_NE(s[0].message.find("cab2"), std::string::npos);
    EXPECT_NEAR(lengthOf(deleted, "worktop"), 1200, 1e-9);

    Project old = p; // as made before the settings were stored
    old.findItem("worktop")->extra = formats::Json::object();
    s = planKitchenUpdate(old);
    ASSERT_EQ(s.size(), 1u);
    EXPECT_EQ(s[0].problem, KitchenProblem::NoStoredSettings);
    EXPECT_FALSE(storedKitchenBuild(old, "worktop").ok());
}

TEST(ProjectKitchenUpdate, HandEditsAreOnlyOverwrittenWhenNamed) {
    Project p = kitchen(2);
    ASSERT_TRUE(addWorktop(p, straight(2)).ok());
    ASSERT_TRUE(commands::setParameter("worktop", furniture::panel_param::kLength, 1180).apply(p).ok());
    ASSERT_TRUE(commands::renameItem("worktop", "Oak top").apply(p).ok());
    widen(p, "cab2", 900);
    const auto s = planKitchenUpdate(p);
    ASSERT_EQ(s[0].handEdits.size(), 1u);
    EXPECT_EQ(s[0].handEdits[0].itemId, "worktop");
    EXPECT_EQ(s[0].handEdits[0].name, "Oak top");
    EXPECT_TRUE(s[0].handEdits[0].size);
    EXPECT_FALSE(s[0].handEdits[0].shape);
    EXPECT_FALSE(commands::updateKitchen().apply(p).ok());
    EXPECT_NEAR(lengthOf(p, "worktop"), 1180, 1e-9);
    ASSERT_TRUE(commands::updateKitchen({"worktop"}).apply(p).ok());
    EXPECT_NEAR(lengthOf(p, "worktop"), 1500, 1e-9);
    EXPECT_EQ(p.findItem("worktop")->name(), "Oak top"); // a new name is kept
}

TEST(ProjectKitchenUpdate, MovingTheWholeRunIsNotAHandEdit) {
    Project p = kitchen(2);
    ASSERT_TRUE(addWorktop(p, straight(2)).ok());
    for (const char* id : {"cab1", "cab2", "worktop"}) {
        geometry::Transform at = p.findItem(id)->placement();
        at.origin.x += 250;
        ASSERT_TRUE(commands::setPlacement(id, at).apply(p).ok());
    }
    const auto s = planKitchenUpdate(p);
    EXPECT_TRUE(s[0].handEdits.empty());
    EXPECT_FALSE(s[0].changed);
}

TEST(ProjectKitchenUpdate, MorePiecesKeepTheGroup) {
    Project p = kitchen(6); // 3600 mm: one piece (usable stock 4080)
    WorktopRequest r = straight(6);
    ASSERT_TRUE(addWorktop(p, r).ok());
    ASSERT_TRUE(commands::createGroup({"worktop", "cab1"}, "g1", "Kitchen").apply(p).ok());
    widen(p, "cab6", 1200); // 4200 mm: two pieces, joint at 2100
    ASSERT_TRUE(commands::updateKitchen().apply(p).ok());
    EXPECT_EQ(p.findItem("worktop"), nullptr);
    ASSERT_NE(p.findItem("worktop.1"), nullptr);
    ASSERT_NE(p.findItem("worktop.2"), nullptr);
    EXPECT_NEAR(lengthOf(p, "worktop.1") + lengthOf(p, "worktop.2"), 4200, 1e-9);
    EXPECT_EQ(parentGroupOf(p, "worktop.1"), "g1");
    EXPECT_EQ(parentGroupOf(p, "worktop.2"), "g1");
}

TEST(ProjectKitchenUpdate, EditMovesTheSinkInOneStep) {
    Project start = kitchen(3);
    ASSERT_TRUE(addWorktop(start, straight(3)).ok());
    Document doc(start);
    auto stored = storedKitchenBuild(doc.project(), "worktop");
    ASSERT_TRUE(stored.ok());
    WorktopRequest r = *stored.value().worktop;
    r.cutouts[0].centerX = 900;
    r.cutouts.push_back({WorktopCutoutKind::Hob, 1500, 200, 490, 0, std::nullopt}); // 100 mm after the sink: 1290 .. 1400
    r.cutouts[1].centerX = 1500;                                                    // x 1400 .. 1600
    ASSERT_TRUE(doc.execute(commands::replaceWorktop("worktop", r)).ok());
    EXPECT_EQ(doc.undoCount(), 1u);
    const Resolved resolvedDoc = resolved(doc.project());
    const domain::Part* part = findPart(resolvedDoc, "worktop/panel");
    ASSERT_NE(part, nullptr);
    ASSERT_EQ(part->shape->cutouts.size(), 2u);
    EXPECT_NEAR(geometry::bounds(part->shape->cutouts[0]).min.x, 510, 1e-6);
    r.cutouts[0].centerX = 100; // too close to the end: refused, unchanged
    EXPECT_FALSE(doc.execute(commands::replaceWorktop("worktop", r)).ok());
    EXPECT_EQ(doc.undoCount(), 1u);
}

TEST(ProjectKitchenUpdate, PlinthFollowsItsCabinets) {
    Project p = newProject(meta());
    for (int i = 0; i < 2; ++i) {
        Item item = cabinetAt("cab" + std::to_string(i + 1), geometry::Transform::translation({600.0 * i, 0, 0}));
        furniture::ConstructionOptions o = item.cabinet()->construction;
        o.plinth = furniture::PlinthKind::Feet;
        ASSERT_TRUE(furniture::setConstruction(*item.cabinet(), p.libraries, o).ok());
        p.items.push_back(item);
    }
    PlinthRequest r;
    r.itemIds = {"cab1", "cab2"};
    ASSERT_TRUE(addPlinth(p, r).ok());
    widen(p, "cab2", 800);
    const auto s = planKitchenUpdate(p);
    ASSERT_EQ(s.size(), 1u);
    EXPECT_EQ(s[0].kind, KitchenKind::Plinth);
    EXPECT_NEAR(s[0].pieces.at(0).newLength, 1400, 1e-9);
    ASSERT_TRUE(commands::updateKitchen().apply(p).ok());
    EXPECT_NEAR(lengthOf(p, "plinth"), 1400, 1e-9);
}

// ------------------------------------------------------------------ L-shaped

/// Depth of a base cabinet with its doors; overhang 600 - that gives 600 mm deep tops.
struct Corner {
    Project project = newProject(meta());
    WorktopRequest request;
    double front = 0, back = 0; ///< Cabinet y extent in its own frame.
};

/// Right corner (mirrored: left). Run 1: three cabinets along the back wall (y = back), from the
/// free end to 1800; the side wall is 2400 from the free end. Run 2: two cabinets against the side
/// wall, from 1800 to 600 mm in front of the back wall, i.e. the second wall run is 1800.
Corner corner(bool right) {
    Corner c;
    const geometry::Aabb b = cabinetBounds();
    c.front = b.min.y;
    c.back = b.max.y;
    const double line = c.back - 600; // front edge of a 600 deep top of run 1
    for (int i = 0; i < 3; ++i)
        c.project.items.push_back(cabinetAt("a" + std::to_string(i + 1),
                                            geometry::Transform::translation({(right ? 0.0 : 600.0) + 600.0 * i, 0, 0})));
    for (int i = 0; i < 2; ++i) {
        // Turned so the front faces into the room; local x runs away from (right) / towards (left) the corner.
        const geometry::Transform at =
            right ? geometry::Transform{{0, -1, 0}, {1, 0, 0}, {0, 0, 1}, {2400 - c.back, line - 600.0 * i, 0}}
                  : geometry::Transform{{0, 1, 0}, {-1, 0, 0}, {0, 0, 1}, {c.back, line - 1200.0 + 600.0 * i, 0}};
        c.project.items.push_back(cabinetAt("b" + std::to_string(i + 1), at));
    }
    c.request.itemIds = {"a1", "a2", "a3"};
    c.request.frontOverhang = 600 - (c.back - c.front);
    WorktopCorner second;
    second.itemIds = {"b1", "b2"};
    second.frontOverhang = c.request.frontOverhang;
    c.request.corner = second;
    return c;
}

void expectBox(const Project& p, const std::string& id, double x0, double x1, double y0, double y1) {
    const geometry::Aabb b = worldBox(p, id);
    EXPECT_NEAR(b.min.x, x0, 1e-6) << id;
    EXPECT_NEAR(b.max.x, x1, 1e-6) << id;
    EXPECT_NEAR(b.min.y, y0, 1e-6) << id;
    EXPECT_NEAR(b.max.y, y1, 1e-6) << id;
}

TEST(ProjectWorktopCorner, RightCornerFirstRunThrough) {
    Corner c = corner(true);
    auto plan = addWorktop(c.project, c.request);
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    EXPECT_TRUE(plan.value().cornerOnRight);
    ASSERT_EQ(plan.value().legs.size(), 2u);
    EXPECT_NEAR(plan.value().legs[0].length, 2400, 1e-9);
    EXPECT_NEAR(plan.value().legs[1].length, 1200, 1e-9); // 1800 - 600
    EXPECT_NEAR(plan.value().legs[0].depth, 600, 1e-9);
    EXPECT_NEAR(plan.value().legs[1].depth, 600, 1e-9);
    ASSERT_EQ(plan.value().items.size(), 2u);
    expectBox(c.project, "worktop.1", 0, 2400, c.back - 600, c.back);
    expectBox(c.project, "worktop.2", 1800, 2400, c.back - 1800, c.back - 600);
    const auto& notes = plan.value().notes;
    EXPECT_TRUE(std::any_of(notes.begin(), notes.end(),
                            [](const core::Diagnostic& d) { return d.code == "project.worktop.corner_joint"; }));
}

TEST(ProjectWorktopCorner, RightCornerSecondRunThrough) {
    Corner c = corner(true);
    c.request.corner->secondRunsThrough = true;
    auto plan = addWorktop(c.project, c.request);
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    EXPECT_NEAR(plan.value().legs[0].length, 1800, 1e-9); // 2400 - 600
    EXPECT_NEAR(plan.value().legs[1].length, 1800, 1e-9);
    expectBox(c.project, "worktop.1", 0, 1800, c.back - 600, c.back);
    expectBox(c.project, "worktop.2", 1800, 2400, c.back - 1800, c.back);
}

TEST(ProjectWorktopCorner, LeftCornerBothChoices) {
    for (const bool secondThrough : {false, true}) {
        Corner c = corner(false);
        c.request.corner->secondRunsThrough = secondThrough;
        auto plan = addWorktop(c.project, c.request);
        ASSERT_TRUE(plan.ok()) << plan.error().message;
        EXPECT_FALSE(plan.value().cornerOnRight);
        const double line = c.back - 600;
        if (secondThrough) {
            expectBox(c.project, "worktop.1", 600, 2400, line, c.back);
            expectBox(c.project, "worktop.2", 0, 600, c.back - 1800, c.back);
        } else {
            expectBox(c.project, "worktop.1", 0, 2400, line, c.back);
            expectBox(c.project, "worktop.2", 0, 600, c.back - 1800, line);
        }
    }
}

TEST(ProjectWorktopCorner, CutOutsKeepAwayFromTheCornerJoint) {
    Corner c = corner(true);
    // Run 1 (through): the other top covers x 1800 .. 2400. Sink 780 long at 900: 510 .. 1290, 510 mm away.
    c.request.cutouts = {{WorktopCutoutKind::Sink, 900, 780, 480, 0, std::nullopt}};
    // Run 2 starts at the joint. Hob 560 at 500: 220 .. 780 from the joint.
    c.request.corner->cutouts = {{WorktopCutoutKind::Hob, 500, 560, 490, 0, std::nullopt}};
    ASSERT_TRUE(planWorktop(c.project, c.request).ok()) << planWorktop(c.project, c.request).error().message;

    WorktopRequest near1 = c.request;
    near1.cutouts[0].centerX = 1300; // 910 .. 1690: 110 mm before the corner joint
    auto r = planWorktop(c.project, near1);
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.error().message.find("110 mm from the corner joint"), std::string::npos) << r.error().message;

    WorktopRequest near2 = c.request;
    near2.corner->cutouts[0].centerX = 400; // 120 .. 680
    r = planWorktop(c.project, near2);
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.error().message.find("120 mm from the corner joint"), std::string::npos) << r.error().message;
    EXPECT_NE(r.error().message.find("hob"), std::string::npos);
}

TEST(ProjectWorktopCorner, FrontOverhangsOfBothRunsMeetAtOnePoint) {
    Corner c = corner(true);
    c.request.frontOverhang += 30;         // run 1: 630 deep
    c.request.corner->frontOverhang += 10; // run 2: 610 deep
    ASSERT_TRUE(addWorktop(c.project, c.request).ok());
    expectBox(c.project, "worktop.1", 0, 2400, c.back - 630, c.back);
    // Run 2 ends at run 1's front edge (y = back - 630); its front edge is 610 from the side wall.
    expectBox(c.project, "worktop.2", 1790, 2400, c.back - 1800, c.back - 630);
}

TEST(ProjectWorktopCorner, RefusesParallelAndDistantRuns) {
    Corner c = corner(true);
    WorktopRequest parallel = c.request;
    parallel.itemIds = {"a1"};
    parallel.corner->itemIds = {"a2"};
    EXPECT_FALSE(planWorktop(c.project, parallel).ok());
    Corner away = corner(true);
    for (const char* id : {"b1", "b2"}) away.project.findItem(id)->cabinet()->placement.origin.x -= 1500; // inside run 1
    EXPECT_FALSE(planWorktop(away.project, away.request).ok());
}

TEST(ProjectWorktopCorner, UpdatesAfterACabinetEdit) {
    Corner c = corner(true);
    c.request.corner->endOverhang = 20;
    ASSERT_TRUE(addWorktop(c.project, c.request).ok());
    EXPECT_NEAR(lengthOf(c.project, "worktop.2"), 1220, 1e-9);
    widen(c.project, "b2", 800);
    const auto s = planKitchenUpdate(c.project);
    ASSERT_EQ(s.size(), 1u);
    EXPECT_EQ(s[0].problem, KitchenProblem::None) << s[0].message;
    ASSERT_TRUE(commands::updateKitchen().apply(c.project).ok());
    EXPECT_NEAR(lengthOf(c.project, "worktop.1"), 2400, 1e-9);
    EXPECT_NEAR(lengthOf(c.project, "worktop.2"), 1420, 1e-9);
}

} // namespace
} // namespace fos::project::test
