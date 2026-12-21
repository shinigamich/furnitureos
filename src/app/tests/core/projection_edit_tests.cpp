// SPDX-License-Identifier: AGPL-3.0-only
// 2D projection editor: view mapping, projected parts and edge mappings, edge moves, item
// operations, drawn panels, snapping and dimensions. Expectations are hand-computed in comments.
#include "fos/app/panel_tools.hpp"
#include "fos/app/parameter_rows.hpp"
#include "fos/app/projection_edit.hpp"
#include "fos/project/explode.hpp"
#include "test_support.hpp"

#include "fos/furniture/panel.hpp"

#include <cmath>
#include <limits>

namespace fos::app::test {
namespace {

using furniture::PanelOrientation;
using geometry::Rect2;
using geometry::Vec2;
using geometry::Vec3;
using PV = ProjectionView;

/// Adds a free panel of material pb18 (18 mm) and places it with `placement`.
std::string addPanel(Session& s, double length, double width, PanelOrientation o, geometry::Transform placement) {
    AddPanelRequest r;
    r.length = length;
    r.width = width;
    r.orientation = o;
    r.materialId = project::defaults::kParticleboard18;
    const auto id = applyAddPanel(s, r);
    EXPECT_TRUE(id.ok()) << (id.ok() ? "" : id.error().message);
    EXPECT_TRUE(s.execute(project::commands::setPlacement(id.value(), placement)).ok());
    return id.value();
}

geometry::Transform at(Vec3 origin) { return geometry::Transform::translation(origin); }

geometry::Aabb box(const Session& s, const std::string& id) {
    const auto b = itemBounds(*s.resolved(), id);
    EXPECT_TRUE(b.has_value()) << id;
    return b.value_or(geometry::Aabb{});
}

void expectBox(const geometry::Aabb& b, Vec3 min, Vec3 max) {
    EXPECT_NEAR(b.min.x, min.x, 1e-6);
    EXPECT_NEAR(b.min.y, min.y, 1e-6);
    EXPECT_NEAR(b.min.z, min.z, 1e-6);
    EXPECT_NEAR(b.max.x, max.x, 1e-6);
    EXPECT_NEAR(b.max.y, max.y, 1e-6);
    EXPECT_NEAR(b.max.z, max.z, 1e-6);
}

void expectRect(const Rect2& r, Vec2 min, Vec2 max) {
    EXPECT_NEAR(r.min.x, min.x, 1e-6);
    EXPECT_NEAR(r.min.y, min.y, 1e-6);
    EXPECT_NEAR(r.max.x, max.x, 1e-6);
    EXPECT_NEAR(r.max.y, max.y, 1e-6);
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

const ProjectedPart& partOf(const Projection& p, const std::string& itemId) {
    for (const auto& part : p.parts)
        if (part.itemId == itemId) return part;
    ADD_FAILURE() << "no part of " << itemId;
    static const ProjectedPart none;
    return none;
}

ProjectionEdge edgeOf(const Session& s, PV view, const std::string& itemId, ViewSide side) {
    return partOf(projectParts(s, view), itemId).edge(side);
}

core::Result<void> run(Session& s, const core::Result<project::Command>& c) {
    if (!c) return c.error();
    return s.execute(c.value());
}

/// Horizontal panel 800 x 400 x 18 with its box [100,900] x [50,450] x [300,318].
struct OnePanel {
    Session s;
    std::string id;
    OnePanel() {
        s.newProject();
        id = addPanel(s, 800, 400, PanelOrientation::Horizontal, at({100, 50, 300}));
    }
};

// --- mapping -------------------------------------------------------------------------------------

TEST(ProjectionEdit, ViewMappingMatchesDrawingsConvention) {
    const Vec3 p{1, 2, 3};
    // u = dot(p, right), v = dot(p, up), depth = dot(p, toViewer) with the drawings bases.
    struct Case {
        PV view;
        Vec2 uv;
        double depth;
    };
    const Case cases[] = {{PV::Front, {1, 3}, -2}, {PV::Back, {-1, 3}, 2}, {PV::Left, {-2, 3}, -1},
                          {PV::Right, {2, 3}, 1},  {PV::Top, {1, 2}, 3},   {PV::Bottom, {1, -2}, -3}};
    for (const auto& c : cases) {
        SCOPED_TRACE(toString(c.view));
        const Vec2 uv = toView(c.view, p);
        EXPECT_DOUBLE_EQ(uv.x, c.uv.x);
        EXPECT_DOUBLE_EQ(uv.y, c.uv.y);
        EXPECT_DOUBLE_EQ(viewDepth(c.view, p), c.depth);
        const Vec3 back = fromView(c.view, uv, c.depth);
        EXPECT_DOUBLE_EQ(back.x, 1);
        EXPECT_DOUBLE_EQ(back.y, 2);
        EXPECT_DOUBLE_EQ(back.z, 3);
        EXPECT_EQ(toViewKind(c.view), drawings::ViewKind(static_cast<int>(c.view)));
    }
    const ViewAxes left = viewAxes(PV::Left);
    EXPECT_EQ(left.uAxis, Axis::Y);
    EXPECT_EQ(left.uSign, -1);
    EXPECT_EQ(left.vAxis, Axis::Z);
    EXPECT_EQ(left.depthAxis, Axis::X);
    EXPECT_EQ(left.depthSign, -1);
    const ViewAxes bottom = viewAxes(PV::Bottom);
    EXPECT_EQ(bottom.vAxis, Axis::Y);
    EXPECT_EQ(bottom.vSign, -1);
    // Left view: (du, dv) = (100, 50) -> dy = -100, dz = 50.
    const Vec3 d = viewDeltaToModel(PV::Left, {100, 50});
    EXPECT_DOUBLE_EQ(d.x, 0);
    EXPECT_DOUBLE_EQ(d.y, -100);
    EXPECT_DOUBLE_EQ(d.z, 50);
    EXPECT_EQ(std::string(toString(PV::Right)), "right");
}

TEST(ProjectionEdit, FreePanelRectsAndEdgeMappingsInEveryView) {
    OnePanel f;
    // Box [100,900] x [50,450] x [300,318].
    {
        const Projection proj1 = projectParts(f.s, PV::Front);
        const auto& p = partOf(proj1, f.id);
        expectRect(p.rect, {100, 300}, {900, 318}); // (x, z)
        EXPECT_DOUBLE_EQ(p.depthNear, -50);          // depth = -y
        EXPECT_DOUBLE_EQ(p.depthFar, -450);
        EXPECT_EQ(p.aspect, drawings::PanelAspect::EdgeOnHorizontal);
        EXPECT_FALSE(p.cabinetPart);
        EXPECT_EQ(p.edge(ViewSide::Left).mapping.kind, EdgeEditKind::PanelSize);
        EXPECT_EQ(p.edge(ViewSide::Left).mapping.parameter, "length");
        EXPECT_TRUE(p.edge(ViewSide::Left).mapping.assemblyNegative);
        EXPECT_FALSE(p.edge(ViewSide::Right).mapping.assemblyNegative);
        EXPECT_DOUBLE_EQ(p.edge(ViewSide::Right).mapping.value, 800);
        EXPECT_EQ(p.edge(ViewSide::Top).mapping.kind, EdgeEditKind::PanelThickness);
        EXPECT_DOUBLE_EQ(p.edge(ViewSide::Top).mapping.value, 18);
        EXPECT_TRUE(p.edge(ViewSide::Bottom).mapping.assemblyNegative);
        EXPECT_DOUBLE_EQ(p.edge(ViewSide::Right).position, 900);
        EXPECT_DOUBLE_EQ(p.edge(ViewSide::Right).opposite, 100);
        EXPECT_DOUBLE_EQ(p.edge(ViewSide::Right).extentMin, 300);
        EXPECT_DOUBLE_EQ(p.edge(ViewSide::Right).extentMax, 318);
    }
    {
        const Projection proj2 = projectParts(f.s, PV::Top);
        const auto& p = partOf(proj2, f.id);
        expectRect(p.rect, {100, 50}, {900, 450});
        EXPECT_EQ(p.aspect, drawings::PanelAspect::FaceOn);
        EXPECT_DOUBLE_EQ(p.depthNear, 318);
        EXPECT_EQ(p.edge(ViewSide::Bottom).mapping.parameter, "width");
        EXPECT_TRUE(p.edge(ViewSide::Bottom).mapping.assemblyNegative); // v min = y min
        EXPECT_FALSE(p.edge(ViewSide::Top).mapping.assemblyNegative);
    }
    {
        // Left: u = -y in [-450, -50]; the u-min edge faces +Y (the back), the u-max edge -Y.
        const Projection proj3 = projectParts(f.s, PV::Left);
        const auto& p = partOf(proj3, f.id);
        expectRect(p.rect, {-450, 300}, {-50, 318});
        EXPECT_DOUBLE_EQ(p.depthNear, -100); // depth = -x
        EXPECT_EQ(p.edge(ViewSide::Left).mapping.parameter, "width");
        EXPECT_FALSE(p.edge(ViewSide::Left).mapping.assemblyNegative);
        EXPECT_TRUE(p.edge(ViewSide::Right).mapping.assemblyNegative);
    }
    {
        // Back: u = -x in [-900, -100]; the u-min edge faces +X.
        const Projection proj4 = projectParts(f.s, PV::Back);
        const auto& p = partOf(proj4, f.id);
        expectRect(p.rect, {-900, 300}, {-100, 318});
        EXPECT_EQ(p.edge(ViewSide::Left).mapping.parameter, "length");
        EXPECT_FALSE(p.edge(ViewSide::Left).mapping.assemblyNegative);
    }
    {
        const Projection proj5 = projectParts(f.s, PV::Right);
        const auto& p = partOf(proj5, f.id);
        expectRect(p.rect, {50, 300}, {450, 318});
        EXPECT_TRUE(p.edge(ViewSide::Left).mapping.assemblyNegative);
    }
    {
        // Bottom: v = -y in [-450, -50]; the v-min edge faces +Y.
        const Projection proj6 = projectParts(f.s, PV::Bottom);
        const auto& p = partOf(proj6, f.id);
        expectRect(p.rect, {100, -450}, {900, -50});
        EXPECT_DOUBLE_EQ(p.depthNear, -300); // depth = -z
        EXPECT_FALSE(p.edge(ViewSide::Bottom).mapping.assemblyNegative);
    }
    // The session without a resolved model, and the empty project.
    Session empty;
    empty.newProject();
    const auto none = projectParts(empty, PV::Front);
    EXPECT_TRUE(none.parts.empty());
    EXPECT_TRUE(none.bounds.empty());
}

TEST(ProjectionEdit, PartsAreSortedFarToNear) {
    OnePanel f;
    const std::string upper = addPanel(f.s, 200, 200, PanelOrientation::Horizontal, at({0, 0, 500}));
    // Top view: depth = z; the lower panel (near face 318) comes before the upper one (518).
    const auto top = projectParts(f.s, PV::Top);
    ASSERT_EQ(top.parts.size(), 2u);
    EXPECT_EQ(top.parts[0].itemId, f.id);
    EXPECT_EQ(top.parts[1].itemId, upper);
    // Bottom view: depth = -z, the order flips.
    const auto bottom = projectParts(f.s, PV::Bottom);
    EXPECT_EQ(bottom.parts[0].itemId, upper);
    // bounds = union: x [0, 900], y [0, 450].
    expectRect(top.bounds, {0, 0}, {900, 450});
}

// --- edge moves of free panels ----------------------------------------------------------------------

TEST(ProjectionEdit, MovingLengthEdgesKeepsTheOppositeEdgeAndUndoes) {
    OnePanel f;
    const auto undo0 = f.s.document().undoCount();
    // Top view, right edge 900 -> 1000: length 800 + 100 = 900, left edge stays at 100.
    ASSERT_TRUE(run(f.s, moveEdgeCommand(f.s.project(), edgeOf(f.s, PV::Top, f.id, ViewSide::Right), 1000)).ok());
    EXPECT_DOUBLE_EQ(param(f.s, f.id, "length"), 900);
    expectBox(box(f.s, f.id), {100, 50, 300}, {1000, 450, 318});
    EXPECT_EQ(f.s.document().undoCount(), undo0 + 1);
    ASSERT_TRUE(f.s.undo().ok());
    expectBox(box(f.s, f.id), {100, 50, 300}, {900, 450, 318});
    // Left edge 100 -> 50 (relative -50): length 850, right edge stays at 900.
    ASSERT_TRUE(run(f.s, moveEdgeByCommand(f.s.project(), edgeOf(f.s, PV::Front, f.id, ViewSide::Left), -50)).ok());
    EXPECT_DOUBLE_EQ(param(f.s, f.id, "length"), 850);
    expectBox(box(f.s, f.id), {50, 50, 300}, {900, 450, 318});
    EXPECT_EQ(f.s.document().undoCount(), undo0 + 1);
    // Typed size 500 on the left edge (opposite = right edge at 900): the left edge moves to 900 - 500 = 400.
    ASSERT_TRUE(run(f.s, setEdgeSizeCommand(f.s.project(), edgeOf(f.s, PV::Top, f.id, ViewSide::Left), 500)).ok());
    expectBox(box(f.s, f.id), {400, 50, 300}, {900, 450, 318});
}

TEST(ProjectionEdit, LeftViewEdgesMapToWidthWithTheRightSign) {
    OnePanel f;
    // Left view: the u-max edge is the front face y = 50 at u = -50. Moving it to u = -20 grows
    // outward by +30: width 430 and the front face goes to y = 20 (the back at 450 stays).
    const auto e = edgeOf(f.s, PV::Left, f.id, ViewSide::Right);
    EXPECT_DOUBLE_EQ(e.position, -50);
    EXPECT_DOUBLE_EQ(edgeSizeAfterMove(e, -20), 430);
    ASSERT_TRUE(run(f.s, moveEdgeCommand(f.s.project(), e, -20)).ok());
    EXPECT_DOUBLE_EQ(param(f.s, f.id, "width"), 430);
    expectBox(box(f.s, f.id), {100, 20, 300}, {900, 450, 318});
    // Right view: u = y; the u-max edge is the back face (450). 450 -> 500: width 480.
    ASSERT_TRUE(run(f.s, moveEdgeCommand(f.s.project(), edgeOf(f.s, PV::Right, f.id, ViewSide::Right), 500)).ok());
    expectBox(box(f.s, f.id), {100, 20, 300}, {900, 500, 318});
}

TEST(ProjectionEdit, RotatedPanelEdgeShiftsPlacementAlongItsOwnAxis) {
    Session s;
    s.newProject();
    auto rotated = geometry::Transform::rotationZ(90);
    rotated.origin = {1000, 0, 0};
    // Assembly X -> project +Y, assembly Y -> project -X: box x [600, 1000], y [0, 800].
    const std::string id = addPanel(s, 800, 400, PanelOrientation::Horizontal, rotated);
    expectBox(box(s, id), {600, 0, 0}, {1000, 800, 18});
    // Top view right edge (x = 1000) faces +X = assembly -Y -> width, assembly minimum side.
    const auto e = edgeOf(s, PV::Top, id, ViewSide::Right);
    EXPECT_EQ(e.mapping.parameter, "width");
    EXPECT_TRUE(e.mapping.assemblyNegative);
    // 1000 -> 1100: width 500, origin moves by -100 along assembly Y = (+100, 0, 0) -> x [600, 1100].
    ASSERT_TRUE(run(s, moveEdgeCommand(s.project(), e, 1100)).ok());
    EXPECT_DOUBLE_EQ(param(s, id, "width"), 500);
    expectBox(box(s, id), {600, 0, 0}, {1100, 800, 18});
    EXPECT_NEAR(s.project().findItem(id)->placement().origin.x, 1100, 1e-9);
}

TEST(ProjectionEdit, ThicknessEdgeSwitchesMaterialOrAddsOne) {
    OnePanel f;
    // Front view top edge 318 -> 303: thickness 3 mm = the library's HDF 3 -> material switched,
    // bottom face stays at 300.
    const auto top = edgeOf(f.s, PV::Front, f.id, ViewSide::Top);
    ASSERT_TRUE(run(f.s, moveEdgeCommand(f.s.project(), top, 303)).ok());
    EXPECT_EQ(f.s.project().findItem(f.id)->panel()->panel.material.str(), project::defaults::kHdf3);
    expectBox(box(f.s, f.id), {100, 50, 300}, {900, 450, 303});
    ASSERT_TRUE(f.s.undo().ok());
    // Bottom edge 300 -> 315: thickness 3, the top face stays at 318 -> z [315, 318].
    ASSERT_TRUE(run(f.s, moveEdgeCommand(f.s.project(), edgeOf(f.s, PV::Front, f.id, ViewSide::Bottom), 315)).ok());
    expectBox(box(f.s, f.id), {100, 50, 315}, {900, 450, 318});
    ASSERT_TRUE(f.s.undo().ok());
    // Bottom edge 300 -> 290: 28 mm, no such board in the library -> a 28 mm copy of the panel's
    // material is added (price unknown), in ONE undo step.
    const std::string before = f.s.project().findItem(f.id)->panel()->panel.material.str();
    const auto* basePtr = f.s.project().libraries.findMaterial(domain::MaterialId(before));
    ASSERT_NE(basePtr, nullptr);
    const domain::Material base = *basePtr; // a copy: the library changes below
    const std::size_t count = f.s.project().libraries.materials.size();
    ASSERT_TRUE(run(f.s, moveEdgeCommand(f.s.project(), edgeOf(f.s, PV::Front, f.id, ViewSide::Bottom), 290)).ok());
    expectBox(box(f.s, f.id), {100, 50, 290}, {900, 450, 318});
    const std::string id = f.s.project().findItem(f.id)->panel()->panel.material.str();
    EXPECT_EQ(id, before + "-28mm");
    const auto* added = f.s.project().libraries.findMaterial(domain::MaterialId(id));
    ASSERT_NE(added, nullptr);
    EXPECT_DOUBLE_EQ(added->thickness, 28);
    EXPECT_EQ(base.name, "Particleboard 18 mm (generic)");
    EXPECT_EQ(added->name, "Particleboard 28 mm (generic)"); // the thickness in the name follows
    EXPECT_EQ(added->color, base.color);
    EXPECT_DOUBLE_EQ(added->costPerSheet, 0);
    EXPECT_EQ(f.s.project().libraries.materials.size(), count + 1);
    // Back to 18, then 28 again: the added material is reused, not duplicated.
    ASSERT_TRUE(run(f.s, moveEdgeCommand(f.s.project(), edgeOf(f.s, PV::Front, f.id, ViewSide::Bottom), 300)).ok());
    ASSERT_TRUE(run(f.s, moveEdgeCommand(f.s.project(), edgeOf(f.s, PV::Front, f.id, ViewSide::Bottom), 290)).ok());
    EXPECT_EQ(f.s.project().libraries.materials.size(), count + 1);
    // One undo step each: three undos restore the original board and library.
    ASSERT_TRUE(f.s.undo().ok());
    ASSERT_TRUE(f.s.undo().ok());
    ASSERT_TRUE(f.s.undo().ok());
    EXPECT_EQ(f.s.project().findItem(f.id)->panel()->panel.material.str(), before);
    EXPECT_EQ(f.s.project().libraries.materials.size(), count);
}

TEST(ProjectionEdit, EdgeMoveRefusals) {
    OnePanel f;
    const auto right = edgeOf(f.s, PV::Top, f.id, ViewSide::Right);
    // 900 -> 100.5: length 0.5 mm < 1 mm.
    auto r = moveEdgeCommand(f.s.project(), right, 100.5);
    ASSERT_FALSE(r.ok());
    EXPECT_EQ(r.error().code, core::ErrorCode::InvalidArgument);
    EXPECT_NE(r.error().message.find("at least 1 mm"), std::string::npos);
    // Exactly 1 mm is allowed: 900 -> 101.
    EXPECT_TRUE(moveEdgeCommand(f.s.project(), right, 101).ok());
    EXPECT_FALSE(moveEdgeCommand(f.s.project(), right, std::numeric_limits<double>::quiet_NaN()).ok());
    EXPECT_FALSE(moveEdgeCommand(f.s.project(), right, 900).ok()); // nothing to change
    // Unknown item.
    auto ghost = right;
    ghost.itemId = "nope";
    EXPECT_EQ(moveEdgeCommand(f.s.project(), ghost, 950).error().code, core::ErrorCode::NotFound);
    // Stale projection: the length changed after the edge was taken.
    ASSERT_TRUE(run(f.s, moveEdgeCommand(f.s.project(), right, 950)).ok());
    r = moveEdgeCommand(f.s.project(), right, 1000);
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.error().message.find("out of date"), std::string::npos);
    // A read-only edge carries its reason.
    auto ro = right;
    ro.mapping = EdgeMapping{};
    ro.mapping.reason = "Because.";
    r = moveEdgeCommand(f.s.project(), ro, 1000);
    ASSERT_FALSE(r.ok());
    EXPECT_EQ(r.error().message, "Because.");
}

// --- cabinets ---------------------------------------------------------------------------------------

struct Cabinet {
    Session s;
    std::string id;
    Cabinet() {
        EXPECT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet, TemplateSize{800, 820, 560}).ok());
        id = s.project().items.front().id();
    }
};

TEST(ProjectionEdit, CabinetOutlineMapsToWidthHeightDepth) {
    Cabinet c;
    const auto front = projectParts(c.s, PV::Front);
    const auto* o = front.findOutline(c.id);
    ASSERT_NE(o, nullptr);
    expectRect(o->rect, {0, 0}, {800, 820}); // nominal envelope (x, z)
    EXPECT_EQ(o->edge(ViewSide::Left).mapping.parameter, "width");
    EXPECT_TRUE(o->edge(ViewSide::Left).mapping.assemblyNegative);
    EXPECT_EQ(o->edge(ViewSide::Top).mapping.parameter, "height");
    EXPECT_EQ(o->edge(ViewSide::Top).mapping.kind, EdgeEditKind::CabinetParameter);
    EXPECT_TRUE(o->edge(ViewSide::Left).partId.empty());
    const auto left = projectParts(c.s, PV::Left);
    const auto* ol = left.findOutline(c.id);
    ASSERT_NE(ol, nullptr);
    expectRect(ol->rect, {-560, 0}, {0, 820}); // u = -y
    EXPECT_EQ(ol->edge(ViewSide::Left).mapping.parameter, "depth");
    EXPECT_FALSE(ol->edge(ViewSide::Left).mapping.assemblyNegative); // the back (y = 560)
    EXPECT_TRUE(ol->edge(ViewSide::Right).mapping.assemblyNegative); // the front (y = 0)

    // Front right edge 800 -> 900: width 900, one undo step.
    ASSERT_TRUE(run(c.s, moveEdgeCommand(c.s.project(), o->edge(ViewSide::Right), 900)).ok());
    EXPECT_DOUBLE_EQ(param(c.s, c.id, "width"), 900);
    ASSERT_TRUE(c.s.undo().ok());
    EXPECT_DOUBLE_EQ(param(c.s, c.id, "width"), 800);
    // Left view, front edge u 0 -> 20 (outward +20): depth 580 and the cabinet moves to y = -20.
    ASSERT_TRUE(run(c.s, moveEdgeCommand(c.s.project(), ol->edge(ViewSide::Right), 20)).ok());
    EXPECT_DOUBLE_EQ(param(c.s, c.id, "depth"), 580);
    EXPECT_NEAR(c.s.project().findItem(c.id)->placement().origin.y, -20, 1e-9);
    ASSERT_TRUE(c.s.undo().ok());
    // Bottom edge 0 -> -10: height 830, placement down by 10 (the top stays at 820).
    ASSERT_TRUE(run(c.s, moveEdgeCommand(c.s.project(), o->edge(ViewSide::Bottom), -10)).ok());
    EXPECT_DOUBLE_EQ(param(c.s, c.id, "height"), 830);
    EXPECT_NEAR(c.s.project().findItem(c.id)->placement().origin.z, -10, 1e-9);
    ASSERT_TRUE(c.s.undo().ok());
    // A width the engine refuses is reported and leaves the project unchanged.
    const auto rev = c.s.revision();
    EXPECT_FALSE(run(c.s, moveEdgeCommand(c.s.project(), o->edge(ViewSide::Right), 20)).ok()); // width 20
    EXPECT_EQ(c.s.revision(), rev);
}

TEST(ProjectionEdit, CabinetPartsMapToOutlineOrPlinthOrConvert) {
    Cabinet c;
    const auto front = projectParts(c.s, PV::Front);
    const ProjectedPart* side = nullptr;
    const ProjectedPart* plinth = nullptr;
    const ProjectionEdge* readOnly = nullptr;
    for (const auto& p : front.parts) {
        EXPECT_TRUE(p.cabinetPart);
        if (p.role == domain::PartRole::Side && std::abs(p.rect.min.x) < 1e-9) side = &p;
        if (p.role == domain::PartRole::Plinth && p.aspect == drawings::PanelAspect::FaceOn) plinth = &p;
        for (const auto& e : p.edges)
            if (!e.mapping.editable() && !readOnly) readOnly = &e;
    }
    // The left side's outer edge lies on the outline's left edge -> width (assembly minimum).
    ASSERT_NE(side, nullptr);
    EXPECT_EQ(side->edge(ViewSide::Left).mapping.kind, EdgeEditKind::CabinetParameter);
    EXPECT_EQ(side->edge(ViewSide::Left).mapping.parameter, "width");
    EXPECT_TRUE(side->edge(ViewSide::Left).mapping.assemblyNegative);
    // Its inner edge (x = 18) has no parameter of its own: moving it converts the cabinet first.
    EXPECT_EQ(side->edge(ViewSide::Right).mapping.kind, EdgeEditKind::ConvertCabinet);
    EXPECT_TRUE(side->edge(ViewSide::Right).mapping.editable());
    EXPECT_NE(side->edge(ViewSide::Right).mapping.reason.find("converts the cabinet to panels"), std::string::npos);
    EXPECT_EQ(readOnly, nullptr); // a square cabinet has no read-only edge any more
    // Moving the side's outer edge 0 -> -50 widens the cabinet to 850 to the left.
    ASSERT_TRUE(run(c.s, moveEdgeCommand(c.s.project(), side->edge(ViewSide::Left), -50)).ok());
    EXPECT_DOUBLE_EQ(param(c.s, c.id, "width"), 850);
    EXPECT_NEAR(c.s.project().findItem(c.id)->placement().origin.x, -50, 1e-9);
    ASSERT_TRUE(c.s.undo().ok());
    // The plinth's top edge sits at z = plinth_height -> plinth_height.
    ASSERT_NE(plinth, nullptr);
    const double h = param(c.s, c.id, "plinth_height");
    const auto& pt = plinth->edge(ViewSide::Top);
    EXPECT_NEAR(pt.position, h, 1e-9);
    EXPECT_EQ(pt.mapping.parameter, "plinth_height");
    ASSERT_TRUE(run(c.s, moveEdgeCommand(c.s.project(), pt, h + 20)).ok());
    EXPECT_DOUBLE_EQ(param(c.s, c.id, "plinth_height"), h + 20);
    EXPECT_DOUBLE_EQ(param(c.s, c.id, "height"), 820); // overall height unchanged
    // Scaling a cabinet is refused.
    const auto sc = scaleInViewCommand(c.s.project(), *c.s.resolved(), {c.id}, PV::Front, {0, 0}, 2, 2);
    ASSERT_FALSE(sc.ok());
    EXPECT_NE(sc.error().message.find("cabinet"), std::string::npos);
}

// --- hit testing -------------------------------------------------------------------------------------

TEST(ProjectionEdit, HitTestPartsEdgesCornersAndPreference) {
    OnePanel f;
    const auto top = projectParts(f.s, PV::Top); // rect [100,900] x [50,450]
    auto h = hitTest(top, {500, 250}, 5);
    EXPECT_EQ(h.kind, HitKind::Part);
    EXPECT_EQ(h.itemId, f.id);
    EXPECT_EQ(h.partId, f.id + "/panel");
    h = hitTest(top, {902, 250}, 5);
    ASSERT_EQ(h.kind, HitKind::Edge);
    EXPECT_EQ(h.edge->side, ViewSide::Right);
    h = hitTest(top, {98, 452}, 5);
    ASSERT_EQ(h.kind, HitKind::Corner);
    EXPECT_DOUBLE_EQ(h.corner.x, 100);
    EXPECT_DOUBLE_EQ(h.corner.y, 450);
    ASSERT_TRUE(h.edge2.has_value());
    EXPECT_NE(isVertical(h.edge->side), isVertical(h.edge2->side));
    EXPECT_EQ(hitTest(top, {500, 600}, 5).kind, HitKind::None);
    EXPECT_EQ(hitTest(top, {906, 250}, 5).kind, HitKind::None);

    // A second panel above (nearer in the Top view) covering x [0, 200], y [0, 200].
    const std::string upper = addPanel(f.s, 200, 200, PanelOrientation::Horizontal, at({0, 0, 500}));
    const auto both = projectParts(f.s, PV::Top);
    h = hitTest(both, {101, 150}, 3);
    EXPECT_EQ(h.itemId, upper); // the nearer part wins
    EXPECT_EQ(h.kind, HitKind::Part);
    h = hitTest(both, {101, 150}, 3, {f.id, f.id + "/panel"});
    EXPECT_EQ(h.itemId, f.id); // the selected part's left edge wins
    EXPECT_EQ(h.kind, HitKind::Edge);
    EXPECT_EQ(h.edge->side, ViewSide::Left);
}

TEST(ProjectionEdit, HitTestCabinetOutline) {
    Cabinet c;
    const auto front = projectParts(c.s, PV::Front);
    // Preferring the cabinet (no part) tests its outline first: the right edge at u = 800.
    auto h = hitTest(front, {801, 400}, 3, {c.id, ""});
    ASSERT_EQ(h.kind, HitKind::Edge);
    EXPECT_TRUE(h.onOutline);
    EXPECT_TRUE(h.partId.empty());
    EXPECT_EQ(h.edge->mapping.parameter, "width");
}

// --- item operations -------------------------------------------------------------------------------

TEST(ProjectionEdit, MoveAndCopyInView) {
    OnePanel f;
    // Left view (100, 50) -> model (0, -100, 50): box min (100, -50, 350).
    auto plan = moveInViewCommand(f.s.project(), {f.id}, PV::Left, {100, 50}, false);
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    ASSERT_TRUE(f.s.execute(plan.value().command).ok());
    expectBox(box(f.s, f.id), {100, -50, 350}, {900, 350, 368});
    // Copy in the Back view by (-1000, 0) -> model dx = +1000.
    plan = moveInViewCommand(f.s.project(), {f.id}, PV::Back, {-1000, 0}, true);
    ASSERT_TRUE(plan.ok());
    ASSERT_EQ(plan.value().newIds.size(), 1u);
    ASSERT_TRUE(f.s.execute(plan.value().command).ok());
    expectBox(box(f.s, plan.value().newIds[0]), {1100, -50, 350}, {1900, 350, 368});
    EXPECT_FALSE(moveInViewCommand(f.s.project(), {f.id}, PV::Top, {0, 0}, false).ok());
    EXPECT_FALSE(moveInViewCommand(f.s.project(), {f.id}, PV::Top, {std::numeric_limits<double>::infinity(), 0}, false).ok());
    EXPECT_EQ(moveInViewCommand(f.s.project(), {"nope"}, PV::Top, {1, 0}, false).error().code,
              core::ErrorCode::NotFound);
}

TEST(ProjectionEdit, MirrorAboutAViewLine) {
    OnePanel f;
    // Top view, vertical line u = x = 1000: x [100, 900] -> [2000 - 900, 2000 - 100] = [1100, 1900].
    auto plan = mirrorInViewCommand(f.s.project(), *f.s.resolved(), {f.id}, PV::Top, {true, 1000});
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    ASSERT_TRUE(f.s.execute(plan.value().command).ok());
    ASSERT_EQ(plan.value().newIds.size(), 1u);
    expectBox(box(f.s, plan.value().newIds[0]), {1100, 50, 300}, {1900, 450, 318});
    EXPECT_TRUE(plan.value().notReflected.empty());
    ASSERT_TRUE(f.s.undo().ok()); // ONE step removes the copy
    EXPECT_EQ(f.s.project().items.size(), 1u);
    // Front view, horizontal line v = z = 0, originals removed: z [300, 318] -> [-318, -300].
    plan = mirrorInViewCommand(f.s.project(), *f.s.resolved(), {f.id}, PV::Front, {false, 0}, false);
    ASSERT_TRUE(plan.ok());
    ASSERT_TRUE(f.s.execute(plan.value().command).ok());
    ASSERT_EQ(f.s.project().items.size(), 1u);
    EXPECT_EQ(f.s.project().findItem(f.id), nullptr);
    expectBox(box(f.s, plan.value().newIds[0]), {100, 50, -318}, {900, 450, -300});
    ASSERT_TRUE(f.s.undo().ok());
    // Back view, vertical line u = 0 (x = 0): x [100, 900] -> [-900, -100].
    plan = mirrorInViewCommand(f.s.project(), *f.s.resolved(), {f.id}, PV::Back, {true, 0});
    ASSERT_TRUE(plan.ok());
    ASSERT_TRUE(f.s.execute(plan.value().command).ok());
    expectBox(box(f.s, plan.value().newIds[0]), {-900, 50, 300}, {-100, 450, 318});
    EXPECT_FALSE(mirrorInViewCommand(f.s.project(), *f.s.resolved(), {f.id}, PV::Top, {true, std::numeric_limits<double>::quiet_NaN()}).ok());
}

TEST(ProjectionEdit, ScaleFreePanelsAboutABasePoint) {
    OnePanel f;
    // Top view, base (100, 50), factors 0.5 (u = x, length) and 2 (v = y, width):
    // length 400, width 800; x [100, 100 + 400], y [50, 50 + 800]; z unchanged.
    auto c = scaleInViewCommand(f.s.project(), *f.s.resolved(), {f.id}, PV::Top, {100, 50}, 0.5, 2);
    ASSERT_TRUE(c.ok()) << c.error().message;
    ASSERT_TRUE(f.s.execute(c.value()).ok());
    EXPECT_DOUBLE_EQ(param(f.s, f.id, "length"), 400);
    EXPECT_DOUBLE_EQ(param(f.s, f.id, "width"), 800);
    expectBox(box(f.s, f.id), {100, 50, 300}, {500, 850, 318});
    ASSERT_TRUE(f.s.undo().ok()); // one step
    expectBox(box(f.s, f.id), {100, 50, 300}, {900, 450, 318});
    // Front view, base (0, 0), factors 1 and 2: along v = z (the thickness axis) only the centre
    // scales: 309 -> 618, z [609, 627]; the thickness stays 18.
    c = scaleInViewCommand(f.s.project(), *f.s.resolved(), {f.id}, PV::Front, {0, 0}, 1, 2);
    ASSERT_TRUE(c.ok()) << c.error().message;
    ASSERT_TRUE(f.s.execute(c.value()).ok());
    expectBox(box(f.s, f.id), {100, 50, 609}, {900, 450, 627});
    ASSERT_TRUE(f.s.undo().ok());
    // Left view (u = -y) base (-50, 0), factor 2 along u: width 800 and y [50 - 800, 50]... the
    // base u = -50 is y = 50; y min 50 -> 50 + (50 - 50) * 2 = 50, size 800 -> y [50, 850].
    c = scaleInViewCommand(f.s.project(), *f.s.resolved(), {f.id}, PV::Left, {-50, 0}, 2, 1);
    ASSERT_TRUE(c.ok());
    ASSERT_TRUE(f.s.execute(c.value()).ok());
    expectBox(box(f.s, f.id), {100, 50, 300}, {900, 850, 318});
    // Refusals.
    EXPECT_FALSE(scaleInViewCommand(f.s.project(), *f.s.resolved(), {f.id}, PV::Top, {0, 0}, 0, 1).ok());
    EXPECT_FALSE(scaleInViewCommand(f.s.project(), *f.s.resolved(), {f.id}, PV::Top, {0, 0}, 1, -1).ok());
    EXPECT_FALSE(scaleInViewCommand(f.s.project(), *f.s.resolved(), {f.id}, PV::Top, {0, 0}, 0.0001, 1).ok());
    EXPECT_EQ(scaleInViewCommand(f.s.project(), *f.s.resolved(), {"nope"}, PV::Top, {0, 0}, 2, 1).error().code,
              core::ErrorCode::NotFound);
}

TEST(ProjectionEdit, DeleteIsRemoveItemsCommand) {
    OnePanel f;
    ASSERT_TRUE(run(f.s, removeItemsCommand(f.s.project(), {f.id})).ok());
    EXPECT_TRUE(projectParts(f.s, PV::Front).parts.empty());
    ASSERT_TRUE(f.s.undo().ok());
    EXPECT_EQ(projectParts(f.s, PV::Front).parts.size(), 1u);
}

// --- drawing panels ----------------------------------------------------------------------------------

TEST(ProjectionEdit, DrawFaceOnPanel) {
    Session s;
    s.newProject();
    DrawPanelRequest r;
    r.view = PV::Front;
    r.rect = Rect2{{0, 0}, {600, 400}};
    r.depth = -100; // far face at depth -100 = y 100; thickness towards the viewer: y [82, 100]
    r.materialId = project::defaults::kParticleboard18;
    auto plan = drawPanelRectCommand(s.project(), r);
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    EXPECT_FALSE(plan.value().edgeOn); // short side 400 > 2 x 18
    EXPECT_EQ(plan.value().newItemId, "panel1");
    EXPECT_EQ(plan.value().panel.request.orientation, PanelOrientation::VerticalFront);
    ASSERT_TRUE(s.execute(plan.value().command).ok());
    expectBox(box(s, "panel1"), {0, 82, 0}, {600, 100, 400});
    EXPECT_EQ(s.document().undoLabel()->key, "Draw panel {0}");
    // Top view: depth = z, far face at z = 720 -> z [720, 738]; Horizontal 600 x 300.
    r.view = PV::Top;
    r.rect = Rect2{{0, 0}, {600, 300}};
    r.depth = 720;
    plan = drawPanelRectCommand(s.project(), r);
    ASSERT_TRUE(plan.ok());
    EXPECT_EQ(plan.value().newItemId, "panel2");
    ASSERT_TRUE(s.execute(plan.value().command).ok());
    expectBox(box(s, "panel2"), {0, 0, 720}, {600, 300, 738});
    // The drawn panel shows as exactly the drawn rectangle.
    expectRect(partOf(projectParts(s, PV::Top), "panel2").rect, {0, 0}, {600, 300});
}

TEST(ProjectionEdit, DrawEdgeOnPanels) {
    Session s;
    s.newProject();
    DrawPanelRequest r;
    r.materialId = project::defaults::kParticleboard18;
    // Front view strip u [0, 18], v [0, 720] (short side 18 <= 36): a side panel, thickness along
    // u = x from 0; depth [-560, 0] -> y [0, 560]. VerticalSide: length 720 (Z), width 560 (Y).
    r.view = PV::Front;
    r.rect = Rect2{{0, 0}, {18, 720}};
    r.depth = -560;
    r.depthSize = 560;
    auto plan = drawPanelRectCommand(s.project(), r);
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    EXPECT_TRUE(plan.value().edgeOn);
    EXPECT_EQ(plan.value().panel.request.orientation, PanelOrientation::VerticalSide);
    EXPECT_DOUBLE_EQ(plan.value().panel.plan.length, 720);
    EXPECT_DOUBLE_EQ(plan.value().panel.plan.width, 560);
    ASSERT_TRUE(s.execute(plan.value().command).ok());
    expectBox(box(s, "panel1"), {0, 0, 0}, {18, 560, 720});
    // Left view strip u [-500, -100], v [700, 710] (short 10 <= 36): thickness along v = z from
    // 700 -> z [700, 718]; u = -y -> y [100, 500]; depth = -x in [-800, -200] -> x [200, 800].
    r.view = PV::Left;
    r.rect = Rect2{{-500, 700}, {-100, 710}};
    r.depth = -800;
    r.depthSize = 600;
    plan = drawPanelRectCommand(s.project(), r);
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    EXPECT_EQ(plan.value().panel.request.orientation, PanelOrientation::Horizontal);
    ASSERT_TRUE(s.execute(plan.value().command).ok());
    expectBox(box(s, "panel2"), {200, 100, 700}, {800, 500, 718});
    // Back view (u = -x), forced edge-on of a wide rectangle u [-300, -100] x v [0, 400]: the
    // short side is u (200 < 400): thickness along x from u = -300 -> x [282, 300].
    r.view = PV::Back;
    r.rect = Rect2{{-300, 0}, {-100, 400}};
    r.depth = 0;
    r.depthSize = 300; // depth = y in [0, 300]
    r.mode = DrawPanelMode::EdgeOn;
    plan = drawPanelRectCommand(s.project(), r);
    ASSERT_TRUE(plan.ok()) << plan.error().message;
    ASSERT_TRUE(s.execute(plan.value().command).ok());
    expectBox(box(s, "panel3"), {282, 0, 0}, {300, 300, 400});
    // Refusals.
    r.mode = DrawPanelMode::Auto;
    r.rect = Rect2{{0, 0}, {0.5, 400}};
    EXPECT_FALSE(drawPanelRectCommand(s.project(), r).ok());
    r.rect = Rect2{{0, 0}, {10, 400}};
    r.depthSize = 0;
    EXPECT_FALSE(drawPanelRectCommand(s.project(), r).ok());
    r.depthSize = 300;
    r.materialId = "mat.none";
    EXPECT_EQ(drawPanelRectCommand(s.project(), r).error().code, core::ErrorCode::NotFound);
}

// --- snapping ----------------------------------------------------------------------------------------

/// A: box [100,900] x [50,450] x [300,318]; B: box [1000,1400] x [50,450] x [0,18].
struct TwoPanels {
    Session s;
    std::string a, b;
    TwoPanels() {
        s.newProject();
        a = addPanel(s, 800, 400, PanelOrientation::Horizontal, at({100, 50, 300}));
        b = addPanel(s, 400, 400, PanelOrientation::Horizontal, at({1000, 50, 0}));
    }
};

TEST(ProjectionEdit, SnapEdgePosition) {
    TwoPanels f;
    const auto top = projectParts(f.s, PV::Top);
    const auto& e = partOf(top, f.a).edge(ViewSide::Right); // u = 900
    SnapSettings st{5, 10};
    auto snap = snapEdgePosition(top, e, 1003, st); // B's left edge at 1000
    EXPECT_DOUBLE_EQ(snap.position, 1000);
    EXPECT_EQ(snap.type, SnapType::Edge);
    EXPECT_EQ(snap.partId, f.b + "/panel");
    ASSERT_TRUE(snap.guide.has_value());
    snap = snapEdgePosition(top, e, 1197, st); // B's centre line at 1200
    EXPECT_DOUBLE_EQ(snap.position, 1200);
    EXPECT_EQ(snap.type, SnapType::Midpoint);
    snap = snapEdgePosition(top, e, 1104, st); // nothing within 5 -> grid 10
    EXPECT_DOUBLE_EQ(snap.position, 1100);
    EXPECT_EQ(snap.type, SnapType::Grid);
    snap = snapEdgePosition(top, e, 1003, st, 1234.5); // typed wins
    EXPECT_DOUBLE_EQ(snap.position, 1234.5);
    EXPECT_EQ(snap.type, SnapType::None);
    // Its own item's edges are never targets: A's left edge (100) does not attract.
    snap = snapEdgePosition(top, partOf(top, f.a).edge(ViewSide::Left), 102, SnapSettings{5, 0});
    EXPECT_DOUBLE_EQ(snap.position, 102);
    EXPECT_EQ(snap.type, SnapType::None);
}

TEST(ProjectionEdit, SnapPointAndMoveInView) {
    TwoPanels f;
    // Back view: B is u = -x in [-1400, -1000], v = z in [0, 18]; (-1003, 17) -> corner (-1000, 18).
    auto p = snapPointInView(*f.s.resolved(), PV::Back, {-1003, 17}, SnapSettings{5, 10});
    EXPECT_EQ(p.type, SnapType::Corner);
    EXPECT_NEAR(p.value.x, -1000, 1e-9);
    EXPECT_NEAR(p.value.y, 18, 1e-9);
    ASSERT_TRUE(p.guideU.has_value());
    EXPECT_NEAR(*p.guideU, -1000, 1e-9);
    ASSERT_TRUE(p.guideV.has_value());
    // Excluding B: A's corner (-900, 300) is far; the point goes to the grid (-1000, 20).
    p = snapPointInView(*f.s.resolved(), PV::Back, {-1003, 17}, SnapSettings{5, 10}, {f.b});
    EXPECT_EQ(p.type, SnapType::Grid);
    EXPECT_NEAR(p.value.x, -1000, 1e-9);
    EXPECT_NEAR(p.value.y, 20, 1e-9);

    // Top view: moving A by (97, 0) puts its right side at 997 -> snaps to B's left side 1000.
    auto m = snapMoveInView(*f.s.resolved(), PV::Top, {f.a}, {97, 0}, SnapSettings{10, 10});
    EXPECT_NEAR(m.value.x, 100, 1e-9);
    EXPECT_NEAR(m.value.y, 0, 1e-9);
    ASSERT_TRUE(m.guideU.has_value());
    EXPECT_NEAR(*m.guideU, 1000, 1e-9);
    EXPECT_NE(m.type, SnapType::None);
    // Back view: the same move is (-97, 0) in view coordinates. Here B (v = z in [0, 18]) is
    // 282 mm below A (v in [300, 318]): not near in the picture, so no part snap; the grid puts A's
    // min x 100 + 97 = 197 on 200 -> model dx 100 -> view (-100, 0).
    m = snapMoveInView(*f.s.resolved(), PV::Back, {f.a}, {-97, 0}, SnapSettings{10, 10});
    EXPECT_NEAR(m.value.x, -100, 1e-9);
    EXPECT_EQ(m.type, SnapType::Grid);
    EXPECT_FALSE(m.guideU.has_value());
    // Lift B next to A (z 300): now (-97, 0) snaps A's right side to B's left side, guide u = -1000.
    ASSERT_TRUE(f.s.execute(project::commands::setPlacement(f.b, at({1000, 50, 300}))).ok());
    m = snapMoveInView(*f.s.resolved(), PV::Back, {f.a}, {-97, 0}, SnapSettings{10, 0});
    EXPECT_NEAR(m.value.x, -100, 1e-9);
    ASSERT_TRUE(m.guideU.has_value());
    EXPECT_NEAR(*m.guideU, -1000, 1e-9);
    // Unknown item: unchanged.
    m = snapMoveInView(*f.s.resolved(), PV::Top, {"nope"}, {3, 4}, SnapSettings{10, 10});
    EXPECT_EQ(m.type, SnapType::None);
    EXPECT_DOUBLE_EQ(m.value.x, 3);
}

// --- dimensions --------------------------------------------------------------------------------

TEST(ProjectionEdit, EdgeDistanceAndTypedDistance) {
    TwoPanels f;
    const auto top = projectParts(f.s, PV::Top);
    const auto& ar = partOf(top, f.a).edge(ViewSide::Right); // u 900, v [50, 450]
    const auto& bl = partOf(top, f.b).edge(ViewSide::Left);  // u 1000, v [50, 450]
    auto d = edgeDistance(ar, bl);
    ASSERT_TRUE(d.ok());
    EXPECT_DOUBLE_EQ(d.value().distance, 100);
    EXPECT_DOUBLE_EQ(d.value().from.x, 900);
    EXPECT_DOUBLE_EQ(d.value().from.y, 250); // middle of the common extent
    EXPECT_DOUBLE_EQ(d.value().to.x, 1000);
    EXPECT_FALSE(edgeDistance(ar, partOf(top, f.b).edge(ViewSide::Top)).ok());
    // Typed 50: A moves right by 50 -> x [150, 950].
    ASSERT_TRUE(run(f.s, setEdgeDistanceCommand(f.s.project(), ar, bl, 50)).ok());
    expectBox(box(f.s, f.a), {150, 50, 300}, {950, 450, 318});
    EXPECT_FALSE(setEdgeDistanceCommand(f.s.project(), ar, bl, -1).ok());
    EXPECT_FALSE(setEdgeDistanceCommand(f.s.project(), ar, partOf(top, f.a).edge(ViewSide::Left), 10).ok());
}

TEST(ProjectionEdit, ViewGapsKeepOnlyInPlaneAxes) {
    Session s;
    s.newProject();
    // A x [0, 400], B x [500, 900], same y [0, 300] and z [0, 18]: gap 100 along X.
    const std::string a = addPanel(s, 400, 300, PanelOrientation::Horizontal, at({0, 0, 0}));
    addPanel(s, 400, 300, PanelOrientation::Horizontal, at({500, 0, 0}));
    const auto front = viewGaps(*s.resolved(), PV::Front, a);
    ASSERT_EQ(front.size(), 1u);
    EXPECT_DOUBLE_EQ(front[0].gap.gap, 100);
    EXPECT_FALSE(front[0].vertical);
    EXPECT_NEAR(front[0].from.x, 400, 1e-9);
    EXPECT_NEAR(front[0].to.x, 500, 1e-9);
    // The Left view looks along X: the X gap is not visible.
    EXPECT_TRUE(viewGaps(*s.resolved(), PV::Left, a).empty());
    // Back view: u = -x -> from -400 to -500.
    const auto back = viewGaps(*s.resolved(), PV::Back, a);
    ASSERT_EQ(back.size(), 1u);
    EXPECT_NEAR(back[0].from.x, -400, 1e-9);
    EXPECT_NEAR(back[0].to.x, -500, 1e-9);
}


TEST(ProjectionEdit, CabinetPartEdgeConvertsTheCabinetAndResizesThePart) {
    Cabinet c;
    const auto front = projectParts(c.s, PV::Front);
    const ProjectedPart* side = nullptr;
    for (const auto& p : front.parts)
        if (p.role == domain::PartRole::Side && std::abs(p.rect.min.x) < 1e-9) side = &p;
    ASSERT_NE(side, nullptr);
    const std::string partId = side->partId;
    const ProjectionEdge inner = side->edge(ViewSide::Right); // x = thickness
    const double t = inner.position - inner.opposite;
    const std::size_t items = c.s.project().items.size();
    // Inner face of the left side 18 -> 25: the side becomes a 25 mm board (a material is added
    // when the library has none), the outer face stays at x = 0.
    auto command = moveEdgeCommand(c.s.project(), inner, inner.position + 7);
    ASSERT_TRUE(command.ok()) << command.error().message;
    EXPECT_EQ(command.value().label.key, kConvertAndResizeLabel);
    ASSERT_TRUE(run(c.s, std::move(command)).ok());
    const project::Item* left = c.s.project().findItem(c.id);
    EXPECT_TRUE(left == nullptr || left->panel() == nullptr); // the cabinet item is gone (its id names the group)
    EXPECT_FALSE(project::canExplode(c.s.project(), c.id));
    const auto after = projectParts(c.s, PV::Front);
    const ProjectedPart* converted = after.findPart(partId);
    ASSERT_NE(converted, nullptr);
    EXPECT_FALSE(converted->cabinetPart);
    EXPECT_NEAR(converted->rect.min.x, 0, 1e-9);
    EXPECT_NEAR(converted->rect.max.x, t + 7, 1e-9);
    // ONE undo step brings the cabinet back with all its parameters.
    ASSERT_TRUE(c.s.undo().ok());
    EXPECT_TRUE(project::canExplode(c.s.project(), c.id));
    EXPECT_EQ(c.s.project().items.size(), items);
    EXPECT_DOUBLE_EQ(param(c.s, c.id, "width"), 800);
}

TEST(ProjectionEdit, CabinetPartEdgeConversionRefusalsChangeNothing) {
    Cabinet c;
    const auto front = projectParts(c.s, PV::Front);
    const ProjectionEdge* convertible = nullptr;
    for (const auto& p : front.parts)
        for (const auto& e : p.edges)
            if (e.mapping.kind == EdgeEditKind::ConvertCabinet && !convertible) convertible = &e;
    ASSERT_NE(convertible, nullptr);
    const auto rev = c.s.revision();
    // Shrinking the part below 1 mm is refused before anything is converted.
    const double towards = convertible->opposite - outwardSign(convertible->side) * 0.5;
    auto r = moveEdgeCommand(c.s.project(), *convertible, towards);
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.error().message.find("at least 1 mm"), std::string::npos) << r.error().message;
    // A stale edge (the part is no longer where the view says) is refused too.
    auto stale = *convertible;
    stale.position += 3;
    stale.opposite += 3;
    r = moveEdgeCommand(c.s.project(), stale, stale.position + 5);
    ASSERT_FALSE(r.ok());
    EXPECT_EQ(c.s.revision(), rev);
    EXPECT_TRUE(project::canExplode(c.s.project(), c.id));
}

} // namespace
} // namespace fos::app::test
