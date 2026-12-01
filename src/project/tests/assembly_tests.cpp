// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/project/assembly_component.hpp"
#include "fos/project/assembly_model.hpp"
#include "fos/project/codec.hpp"
#include "group_support.hpp"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

using namespace fos;
using namespace fos::project;
using ::testing::HasSubstr;

namespace {

/// Box at x = 1000 (all four panels moved there) so the group frame is not the project frame.
Document movedBox() {
    Document doc(test::boxPanels());
    test::groupBox(doc);
    for (const char* id : {"left", "right", "bottom", "top"})
        EXPECT_TRUE(doc.execute(commands::setPlacement(id, geometry::Transform::translation({1000, 200, 0}))).ok());
    return doc;
}

geometry::Aabb worldBox(const domain::Assembly& a, const std::string& partId) {
    return a.findPart(domain::PartId(partId))->bounds().transformed(a.placement);
}

TEST(AssemblyModel, TopLevelGroupBecomesOneAssemblyWithPartsInPlace) {
    Document doc = movedBox();
    const Resolved r = test::resolved(doc.project());
    ASSERT_EQ(r.model.assemblies.size(), 5u); // resolve(): one assembly per item, unchanged
    const domain::Model m = assemblyModel(doc.project(), r.model);
    ASSERT_EQ(m.assemblies.size(), 2u); // the box + the ungrouped "extra"
    const domain::Assembly& box = m.assemblies[0];
    EXPECT_EQ(box.id.str(), "box");
    EXPECT_EQ(box.name, "Box");
    EXPECT_EQ(box.parts.size(), 4u);
    EXPECT_EQ(m.assemblies[1].id.str(), "extra");
    // Group frame origin = min corner of the group box: the sides start at x = 1000, y = 200,
    // z = 0 in the project frame.
    EXPECT_DOUBLE_EQ(box.placement.origin.x, 1000.0);
    EXPECT_DOUBLE_EQ(box.placement.origin.y, 200.0);
    EXPECT_DOUBLE_EQ(box.bounds().min.x, 0.0);
    // Every part keeps its project-frame position: top spans x 1018 .. 1582, z 702 .. 720.
    for (const char* id : {"left", "right", "bottom", "top"}) {
        const domain::Assembly* item = r.model.findAssembly(domain::AssemblyId(id));
        const auto a = worldBox(*item, std::string(id) + "/panel");
        const auto b = worldBox(box, std::string(id) + "/panel");
        EXPECT_TRUE(geometry::approxEqual(a.min, b.min) && geometry::approxEqual(a.max, b.max)) << id;
    }
    const auto top = worldBox(box, "top/panel");
    EXPECT_NEAR(top.min.x, 1018.0, 1e-9);
    EXPECT_NEAR(top.max.x, 1582.0, 1e-9);
    EXPECT_NEAR(top.min.z, 702.0, 1e-9);
}

TEST(AssemblyModel, ProductionReportsAndDrawingPerGroup) {
    Document doc = movedBox();
    const Resolved r = test::resolved(doc.project());
    auto reports = groupProductionReports(doc.project(), r, "box", productionOptions(doc.project()));
    ASSERT_TRUE(reports.ok()) << reports.error().message;
    ASSERT_EQ(reports.value().parts.rows.size(), 4u); // the extra panel is not in the group
    for (const auto& row : reports.value().parts.rows) EXPECT_EQ(row.assemblyId.str(), "box");
    EXPECT_EQ(reports.value().summary.assemblyCount, 1);
    // Sides 720 x 500, bottom/top 564 x 500 (finished sizes).
    double area = 0;
    for (const auto& row : reports.value().parts.rows) area += row.length * row.width;
    EXPECT_DOUBLE_EQ(area, 2 * 720.0 * 500.0 + 2 * 564.0 * 500.0);
    auto drawing = groupAssemblyDrawing(doc.project(), r, "box");
    EXPECT_TRUE(drawing.ok()) << drawing.error().message;
    EXPECT_FALSE(groupProductionReports(doc.project(), r, "nope", {}).ok());
}

TEST(AssemblyComponent, GroupComponentRoundTripKeepsParametersEditable) {
    Document doc = movedBox();
    formats::ComponentMeta meta;
    meta.category = "My carcasses";
    auto comp = makeGroupComponent(doc.project(), "box", meta);
    ASSERT_TRUE(comp.ok()) << comp.error().message;
    EXPECT_EQ(comp.value().meta.name, "Box");
    EXPECT_EQ(comp.value().meta.id, "comp.box");
    // Preview = group box: 600 wide, 720 high, 500 deep.
    EXPECT_DOUBLE_EQ(comp.value().meta.previewSize.width, 600.0);
    EXPECT_DOUBLE_EQ(comp.value().meta.previewSize.height, 720.0);
    EXPECT_DOUBLE_EQ(comp.value().meta.previewSize.depth, 500.0);
    test::TempDir dir;
    const auto path = dir.path / "box.foscomp";
    ASSERT_TRUE(saveComponents(path, {comp.value()}).ok());
    auto loaded = loadComponents(path);
    ASSERT_TRUE(loaded.ok()) << loaded.error().message;
    ASSERT_EQ(loaded.value().size(), 1u);
    const Component& c = loaded.value()[0];
    ASSERT_TRUE(isGroupComponent(c));
    auto content = groupComponentContent(c);
    ASSERT_TRUE(content.ok()) << content.error().message;
    EXPECT_EQ(content.value().items.size(), 4u);

    Document target(newProject(test::meta()));
    ASSERT_TRUE(target.execute(insertGroupComponent(c, "k", geometry::Transform::translation({0, 0, 0}),
                                                    formats::ConflictPolicy::RenameWithNewId))
                    .ok());
    EXPECT_EQ(target.undoCount(), 1u);
    const Project& p = target.project();
    ASSERT_EQ(p.items.size(), 4u);
    ASSERT_NE(p.findGroup("k"), nullptr);
    EXPECT_EQ(p.findGroup("k")->members, (std::vector<std::string>{"k.1", "k.2", "k.3", "k.4"}));
    EXPECT_EQ(p.findGroup("k")->bindings.size(), 12u);
    // Stored relative to the group origin: the left side is at the insertion point.
    EXPECT_DOUBLE_EQ(p.findItem("k.1")->placement().origin.x, 0.0);
    EXPECT_DOUBLE_EQ(p.findItem("k.1")->placement().origin.y, 0.0);
    // Parameters stay editable: width 900 -> top (k.4) length 900 - 36 = 864.
    ASSERT_TRUE(target.execute(commands::setGroupParameterValue("k", "width", 900)).ok());
    EXPECT_DOUBLE_EQ(test::panelParameter(target.project(), "k.4", "length"), 864.0);
    // A second insertion with the same id is refused.
    auto again = target.execute(
        insertGroupComponent(c, "k", geometry::Transform::identity(), formats::ConflictPolicy::Skip));
    ASSERT_FALSE(again.ok());
    EXPECT_THAT(again.error().message, HasSubstr("already used"));
}

TEST(AssemblyComponent, CorruptGroupContentIsRefusedWithPath) {
    Document doc = movedBox();
    auto comp = makeGroupComponent(doc.project(), "box", {});
    ASSERT_TRUE(comp.ok());
    Component c = comp.value();
    c.extra[kGroupComponentKey]["groups"][0]["members"].push_back("ghost");
    auto r = groupComponentContent(c, "/payload/components/0");
    ASSERT_FALSE(r.ok());
    EXPECT_THAT(r.error().message, HasSubstr("/payload/components/0/assembly/groups"));
    EXPECT_THAT(r.error().message, HasSubstr("ghost"));
    c = comp.value();
    c.library.materials.clear();
    r = groupComponentContent(c, "/payload/components/0");
    ASSERT_FALSE(r.ok());
    EXPECT_THAT(r.error().message, HasSubstr("not embedded"));
}

} // namespace
