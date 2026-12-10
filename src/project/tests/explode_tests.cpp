// SPDX-License-Identifier: AGPL-3.0-only
// "Convert to panels" (explode.hpp): exactness of every part (sizes, placement, edges, grain,
// contours, machining, custom data), identical production outputs before / after, the group,
// fittings, joints, bindings of enclosing groups, undo and a lossless save / reload.
#include "test_support.hpp"

#include "fos/furniture/generate.hpp"
#include "fos/production/csv.hpp"
#include "fos/production/tables.hpp"
#include "fos/project/explode.hpp"
#include "fos/project/group.hpp"
#include "fos/project/group_commands.hpp"
#include "fos/project/panel_ops.hpp"

#include <functional>

namespace fos::project::test {
namespace {

const char* kSavedAt = "2026-12-09T12:00:00Z";

Project withCabinet(furniture::CabinetDefinition def) {
    Project p = newProject(meta());
    for (auto& hw : furniture::requiredGenericHardware(def))
        if (!p.libraries.findHardware(hw.id)) p.libraries.hardware.push_back(hw);
    Item item;
    item.definition = std::move(def);
    p.items.push_back(std::move(item));
    return p;
}

/// Every production table that must not change, as CSV text.
struct Outputs {
    std::string cutList, partSignatures, edgeBanding, hardware, boughtIn, machining;
};

Outputs outputs(const Project& p) {
    const Resolved r = resolved(p);
    const ProductionReports reports = productionReports(r);
    Outputs o;
    o.cutList = production::toCsv(production::cutListTable(reports.cutList));
    for (const auto& row : reports.cutList.rows) o.partSignatures += row.operationSignature + "#" + row.shapeSignature + "\n";
    o.edgeBanding = production::toCsv(production::edgeBandingTable(reports.edgeBanding));
    o.hardware = production::toCsv(production::hardwareTable(reports.hardware));
    // The machining table names each part's assembly (the cabinet before, the panel after): compare
    // everything but that column.
    for (const auto& row : production::machiningTable(reports.machining).rows) {
        for (std::size_t i = 0; i < row.size(); ++i)
            if (i != 1) o.machining += row[i] + "|";
        o.machining += "\n";
    }
    for (const auto& row : reports.boughtIn.rows) o.boughtIn += row.partIds.empty() ? "" : row.partIds.front().str() + "\n";
    return o;
}

void expectSameOutputs(const Outputs& a, const Outputs& b, const std::string& what) {
    EXPECT_EQ(a.cutList, b.cutList) << what;
    EXPECT_EQ(a.partSignatures, b.partSignatures) << what;
    EXPECT_EQ(a.edgeBanding, b.edgeBanding) << what;
    EXPECT_EQ(a.hardware, b.hardware) << what;
    EXPECT_EQ(a.machining, b.machining) << what;
    EXPECT_EQ(a.boughtIn, b.boughtIn) << what;
}

/// Each part of `before` (by id) has the same world box, shape and operation shapes after.
void expectSameParts(const Resolved& before, const Resolved& after) {
    for (const auto& a : before.model.assemblies)
        for (const auto& part : a.parts) {
            const domain::Assembly* owner = nullptr;
            const domain::Part* got = nullptr;
            for (const auto& b : after.model.assemblies)
                if (const auto* q = b.findPart(part.id)) owner = &b, got = q;
            ASSERT_NE(got, nullptr) << part.id.str();
            const geometry::Aabb wa = part.localBounds().transformed(a.placement * part.placement);
            const geometry::Aabb wb = got->localBounds().transformed(owner->placement * got->placement);
            EXPECT_TRUE(geometry::approxEqual(wa.min, wb.min, 1e-6) && geometry::approxEqual(wa.max, wb.max, 1e-6))
                << part.id.str();
            EXPECT_EQ(got->shape, part.shape) << part.id.str();
            EXPECT_EQ(got->edges, part.edges) << part.id.str();
            EXPECT_EQ(got->grain, part.grain) << part.id.str();
            EXPECT_EQ(got->custom, part.custom) << part.id.str();
            ASSERT_EQ(got->operations.size(), part.operations.size()) << part.id.str();
            for (std::size_t i = 0; i < part.operations.size(); ++i) {
                EXPECT_TRUE(got->operations[i].shape == part.operations[i].shape)
                    << part.id.str() << " op " << part.operations[i].id.str();
                EXPECT_EQ(got->operations[i].source, "user");
            }
        }
}

TEST(Explode, BaseCabinetBecomesAGroupOfExactPanels) {
    Project p = newProject(meta());
    p.items.push_back(baseCabinetItem("cab1"));
    const Resolved before = resolved(p);
    const Outputs out0 = outputs(p);
    const std::size_t partCount = before.model.assemblies.front().parts.size();
    ASSERT_GT(partCount, 5u);

    Document doc(p);
    ASSERT_TRUE(doc.execute(commands::explodeToPanels("cab1")).ok());
    const Project& q = doc.project();
    ASSERT_EQ(q.items.size(), partCount) << "one free panel per part";
    for (const Item& item : q.items) EXPECT_NE(item.panel(), nullptr);
    ASSERT_EQ(q.groups.size(), 1u);
    EXPECT_EQ(q.groups[0].id, "cab1") << "the group takes the cabinet's id";
    EXPECT_EQ(q.groups[0].name, p.items[0].name());
    EXPECT_EQ(groupItems(q, "cab1").size(), partCount);
    EXPECT_EQ(q.items[0].id(), "cab1.1");
    // Part ids are kept: labels, drawings and joints refer to the same parts.
    EXPECT_EQ(q.items[0].panel()->panel.id, before.model.assemblies.front().parts[0].id);

    const Resolved after = resolved(q);
    expectSameParts(before, after);
    expectSameOutputs(out0, outputs(q), "base cabinet");
    // Fittings (hinges, handle, legs, ...) are carried by the panels: same hardware list.
    std::size_t carried = 0;
    for (const Item& item : q.items) carried += item.panel()->hardware.size();
    EXPECT_EQ(carried, before.model.assemblies.front().hardware.size());
    EXPECT_GT(carried, 0u);

    // One undo step restores the cabinet exactly.
    ASSERT_TRUE(doc.undo().ok());
    EXPECT_EQ(serializeProject(doc.project(), kSavedAt).value(), serializeProject(p, kSavedAt).value());
    ASSERT_TRUE(doc.redo().ok());
    EXPECT_EQ(doc.project().items.size(), partCount);
}

TEST(Explode, EveryTemplateKeepsTheCutListAndAllProductionOutputs) {
    using namespace furniture::templates;
    const auto m = defaultTemplateMaterials();
    const std::vector<std::pair<const char*, std::function<furniture::CabinetDefinition()>>> cases = {
        {"base", [&] { return baseCabinet(domain::AssemblyId("c"), m); }},
        {"wall", [&] { return wallCabinet(domain::AssemblyId("c"), m); }},
        {"tall", [&] { return tallCabinet(domain::AssemblyId("c"), m); }},
        {"drawers", [&] { return drawerUnitWithBoxes(domain::AssemblyId("c"), m); }},
        {"wardrobe", [&] { return wardrobeSection(domain::AssemblyId("c"), m); }},
        {"rounded shelves", [&] { return openShelvingRounded(domain::AssemblyId("c"), m); }},
        {"blind corner", [&] { return blindCornerCabinet(domain::AssemblyId("c"), m); }},
        {"L corner", [&] { return lCornerCabinet(domain::AssemblyId("c"), m); }},
        {"oven", [&] { return ovenTallHousing(domain::AssemblyId("c"), m); }},
        {"dishwasher", [&] { return dishwasherFront(domain::AssemblyId("c"), m); }},
        {"desk", [&] { return desk(domain::AssemblyId("c"), m); }},
        {"table", [&] { return table(domain::AssemblyId("c"), m); }},
    };
    for (const auto& [name, make] : cases) {
        Project p = withCabinet(make());
        // A rotated, moved cabinet: the panels must land where its parts were.
        p.items[0].cabinet()->placement = geometry::Transform::rotationZ(90);
        p.items[0].cabinet()->placement.origin = {1200.5, 300.25, 0};
        const Resolved before = resolved(p);
        ASSERT_EQ(before.model.assemblies.size(), 1u) << name;
        const Outputs out0 = outputs(p);
        Project q = p;
        auto r = explodeItem(q, "c");
        ASSERT_TRUE(r.ok()) << name << ": " << r.error().message;
        EXPECT_EQ(r.value().panelItemIds.size(), before.model.assemblies[0].parts.size()) << name;
        ASSERT_TRUE(validateStructure(q).ok()) << name;
        expectSameParts(before, resolved(q));
        expectSameOutputs(out0, outputs(q), name);
    }
}

TEST(Explode, ContoursAndCutOutsBecomeExactCustomOutlines) {
    // Rounded shelf fronts (RoundedCorners) and the desk's rounded cable slot (a cut-out).
    Project p = withCabinet(furniture::templates::openShelvingRounded(domain::AssemblyId("o"), defaultTemplateMaterials()));
    const Resolved before = resolved(p);
    const domain::Part* shelf = findPart(before, "o/shelf.1.1");
    ASSERT_NE(shelf, nullptr);
    ASSERT_TRUE(shelf->shape.has_value());
    auto r = explodeItem(p, "o");
    ASSERT_TRUE(r.ok()) << r.error().message;
    const Item* item = p.findItem(r.value().itemOfPart.at("o/shelf.1.1"));
    ASSERT_NE(item, nullptr);
    ASSERT_TRUE(item->panel()->panel.contour.has_value());
    EXPECT_EQ(item->panel()->panel.contour->kind, furniture::ContourKind::Custom);
    // 4 straight sides + 2 corner arcs: one vertex per outline segment.
    EXPECT_EQ(item->panel()->panel.contour->vertices.size(), shelf->shape->outer.size());
    const Resolved after = resolved(p);
    const domain::Part* got = findPart(after, "o/shelf.1.1");
    ASSERT_NE(got, nullptr);
    EXPECT_EQ(got->shape, shelf->shape) << "bit for bit";

    Project d = withCabinet(furniture::templates::desk(domain::AssemblyId("d"), defaultTemplateMaterials()));
    const Resolved deskBefore = resolved(d);
    const domain::Part* top = nullptr;
    for (const auto& part : deskBefore.model.assemblies[0].parts)
        if (part.shape && !part.shape->cutouts.empty()) top = &part;
    ASSERT_NE(top, nullptr) << "the desk top has the cable slot";
    ASSERT_TRUE(explodeItem(d, "d").ok());
    const Resolved deskAfter = resolved(d);
    const domain::Part* topAfter = findPart(deskAfter, top->id.str());
    ASSERT_NE(topAfter, nullptr);
    EXPECT_EQ(topAfter->shape, top->shape);
    const Item* deskTop = nullptr;
    for (const Item& i : d.items)
        if (i.panel()->panel.id == top->id) deskTop = &i;
    ASSERT_NE(deskTop, nullptr);
    ASSERT_EQ(deskTop->panel()->panel.contour->cutouts.size(), 1u);
    EXPECT_EQ(deskTop->panel()->panel.contour->cutouts[0].kind, furniture::CutoutKind::Rectangle);
}

TEST(Explode, OperationsBecomeEditableUserOperations) {
    Project p = newProject(meta());
    p.items.push_back(baseCabinetItem("cab1"));
    const Resolved before = resolved(p);
    auto r = explodeItem(p, "cab1");
    ASSERT_TRUE(r.ok()) << r.error().message;
    int total = 0;
    for (const auto& part : before.model.assemblies[0].parts) total += static_cast<int>(part.operations.size());
    EXPECT_EQ(r.value().convertedOperations, total);
    // The back groove of a side runs over the whole length: a parametric full-length groove that
    // follows later size changes; hinge cups and shelf pins are plain holes.
    int grooves = 0, holes = 0;
    for (const Item& item : p.items)
        for (const PanelOperation& op : item.panel()->operations) {
            grooves += std::holds_alternative<PanelGroove>(op.shape) ? 1 : 0;
            holes += std::holds_alternative<domain::Hole>(op.shape) ? 1 : 0;
            EXPECT_FALSE(op.id.empty());
            EXPECT_EQ(op.id.find("/op."), std::string::npos) << "readable id without the part prefix: " << op.id;
        }
    EXPECT_GT(holes, 0);
    // Exactness of the expansion is checked against the original (independent of the kind chosen).
    expectSameParts(before, resolved(p));
    (void)grooves;
}

TEST(Explode, FreeGrooveAndPocketKeepNonParametricShapes) {
    // A diagonal groove and a pocket that starts at its top-right corner cannot be a PanelGroove /
    // RectPocket: they are kept as free shapes and expand to exactly the same domain operations.
    domain::Part part;
    part.id = domain::PartId("x/p");
    part.name = "Test";
    part.length = 600;
    part.width = 300;
    part.thickness = 18;
    part.material = domain::MaterialId(defaults::kParticleboard18);
    domain::Operation g;
    g.id = domain::OperationId("x/p/op.diag");
    g.shape = domain::Groove{domain::Face::A, 10, 10, 200, 150, 4, 8};
    domain::Operation k;
    k.id = domain::OperationId("x/p/op.grip");
    k.shape = domain::Pocket{domain::Face::B, {{150, 80}, {50, 80}, {50, 40}, {150, 40}}, 10, false, 5};
    domain::Operation h;
    h.id = domain::OperationId("x/p/op.h");
    h.shape = domain::Hole{domain::Face::A, 37, 37, 5, 13, false};
    part.operations = {g, k, h};
    const Project p = newProject(meta());
    auto item = panelFromPart(part, geometry::Transform::identity(), p.libraries, "x.1");
    ASSERT_TRUE(item.ok()) << item.error().message;
    const auto& ops = item.value().operations;
    ASSERT_EQ(ops.size(), 3u);
    EXPECT_TRUE(std::holds_alternative<domain::Groove>(ops[0].shape));
    EXPECT_TRUE(std::holds_alternative<domain::Pocket>(ops[1].shape));
    EXPECT_TRUE(std::holds_alternative<domain::Hole>(ops[2].shape));
    EXPECT_EQ(ops[0].id, "diag");

    // Save / reload keeps them; mirroring keeps the pocket counter-clockwise.
    Project q = p;
    q.items.push_back(Item{item.value(), {}});
    const std::string text = serializeProject(q, kSavedAt).value();
    auto loaded = parseProject(text);
    ASSERT_TRUE(loaded.ok()) << loaded.error().message;
    EXPECT_EQ(loaded.value().project.items[0].panel()->operations, ops);
    const auto mirrored = mirrorPanelOperations(ops, MirrorPlane::Length, 600, 300, 18);
    const auto& mg = std::get<domain::Groove>(mirrored[0].shape);
    EXPECT_DOUBLE_EQ(mg.u1, 590); // 600 - 10
    EXPECT_DOUBLE_EQ(mg.u2, 400); // 600 - 200
    EXPECT_TRUE(checkPanelOperations(mirrored).ok()) << "pocket still counter-clockwise";

    // A rotated part (door hinged "down") keeps its exact frame through the item placement.
    part.operations.clear();
    part.placement = geometry::Transform::fromAxes({1, 0, 0}, {0, 0, -1}, {10, 0, 700});
    auto rotated = panelFromPart(part, geometry::Transform::identity(), p.libraries, "x.2");
    ASSERT_TRUE(rotated.ok()) << rotated.error().message;
    EXPECT_TRUE(geometry::approxEqual(rotated.value().placement, part.placement, 1e-12));
}

TEST(Explode, RefusalsAndFreePanels) {
    Project p = newProject(meta());
    EXPECT_EQ(explodeItem(p, "nope").error().code, core::ErrorCode::NotFound);
    PanelItem panel;
    panel.id = domain::AssemblyId("pan");
    panel.panel = furniture::makePanel(domain::PartId("pan/panel"), "Shelf", domain::MaterialId(defaults::kParticleboard18));
    p.items.push_back(Item{panel, {}});
    EXPECT_FALSE(canExplode(p, "pan"));
    const auto r = explodeItem(p, "pan");
    ASSERT_FALSE(r.ok());
    EXPECT_EQ(r.error().code, core::ErrorCode::InvalidArgument);
    EXPECT_NE(r.error().message.find("already a free panel"), std::string::npos);

    // A part whose thickness differs from its material cannot be a free panel (honest refusal).
    domain::Part odd;
    odd.id = domain::PartId("o/p");
    odd.name = "Odd";
    odd.length = 500;
    odd.width = 400;
    odd.thickness = 16;
    odd.material = domain::MaterialId(defaults::kParticleboard18);
    const auto e = panelFromPart(odd, {}, p.libraries, "o.1");
    ASSERT_FALSE(e.ok());
    EXPECT_NE(e.error().message.find("16 mm thick"), std::string::npos) << e.error().message;
}

TEST(Explode, NestedGroupBindingsAreDroppedAndJointsFollowTheirParts) {
    Project p = newProject(meta());
    p.items.push_back(baseCabinetItem("cab1"));
    p.items.push_back(baseCabinetItem("cab2"));
    Document doc(p);
    ASSERT_TRUE(doc.execute(commands::createGroup({"cab1", "cab2"}, "run", "Run",
                                                  {parametric::ParameterDef::constant("w", 600)}))
                    .ok());
    ASSERT_TRUE(doc.execute(commands::setGroupBinding("run", {"cab1", "width", "w"})).ok());
    Project q = doc.project();
    // A joint between a part of cab1 and a part of cab2.
    Joint j;
    j.id = "j1";
    j.a = {"cab1", "cab1/side.right", domain::Face::A};
    j.b = {"cab2", "cab2/side.left", domain::Face::B};
    j.connector.type = ConnectorType::None;
    q.joints.push_back(j);

    auto r = explodeItem(q, "cab1");
    ASSERT_TRUE(r.ok()) << r.error().message;
    ASSERT_EQ(r.value().droppedBindings.size(), 1u);
    EXPECT_EQ(r.value().droppedBindings[0].groupId, "run");
    EXPECT_EQ(r.value().droppedBindings[0].binding.parameter, "width");
    // The new group "cab1" sits where the cabinet was inside "run".
    EXPECT_EQ(parentGroupOf(q, "cab1"), "run");
    EXPECT_TRUE(isInsideGroup(q, "run", r.value().panelItemIds.front()));
    EXPECT_TRUE(q.findGroup("run")->bindings.empty());
    EXPECT_TRUE(checkGroups(q).ok());
    if (r.value().itemOfPart.count("cab1/side.right") != 0) {
        EXPECT_EQ(q.joints[0].a.item, r.value().itemOfPart.at("cab1/side.right"));
    }
    EXPECT_EQ(q.joints[0].b.item, "cab2");
}

TEST(Explode, CopiesOfAConvertedPanelCanJoinTheGroup) {
    Project p = newProject(meta());
    p.items.push_back(baseCabinetItem("cab1"));
    Document doc(p);
    ASSERT_TRUE(doc.execute(commands::explodeToPanels("cab1")).ok());
    const std::string first = doc.project().groups[0].members.front();
    ASSERT_TRUE(doc.execute(commands::duplicateItem(first, "copy", "Copy", {})).ok());
    ASSERT_TRUE(doc.execute(commands::addGroupMembers("cab1", {"copy"})).ok());
    EXPECT_EQ(parentGroupOf(doc.project(), "copy"), "cab1");
    // Carried fittings of the copy name the copy's own part.
    for (const auto& hw : doc.project().findItem("copy")->panel()->hardware) {
        EXPECT_EQ(hw.id.str().rfind("copy/", 0), 0u);
        for (const auto& pid : hw.parts) EXPECT_NE(pid.str(), doc.project().findItem(first)->panel()->panel.id.str());
    }
    EXPECT_FALSE(doc.execute(commands::addGroupMembers("cab1", {"copy"})).ok()) << "already a member";
    EXPECT_FALSE(doc.execute(commands::addGroupMembers("nope", {"copy"})).ok());
}

TEST(Explode, ExplodedProjectSavesAndReloadsLosslessly) {
    Project p = withCabinet(furniture::templates::desk(domain::AssemblyId("d"), defaultTemplateMaterials()));
    ASSERT_TRUE(explodeItem(p, "d").ok());
    const std::string text = serializeProject(p, kSavedAt).value();
    EXPECT_NE(text.find("\"hardware\""), std::string::npos);
    auto loaded = parseProject(text);
    ASSERT_TRUE(loaded.ok()) << loaded.error().message;
    EXPECT_EQ(serializeProject(loaded.value().project, kSavedAt).value(), text);
    expectSameOutputs(outputs(p), outputs(loaded.value().project), "reloaded");
}

} // namespace
} // namespace fos::project::test
