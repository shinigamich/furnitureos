// SPDX-License-Identifier: AGPL-3.0-only
// User drafting on sheets: snapping, dimension values at scale, live and stale anchors, export.
#include "fos/drawings/drafting_snap.hpp"
#include "fos/drawings/dxf.hpp"
#include "fos/drawings/svg.hpp"
#include "test_util.hpp"

#include <algorithm>

namespace fos::drawings {
namespace {

using testing::near;
using testing::samePoint;

// Fixture cabinet (domain::fixtures basicCabinet): front view (u, v) = (x, z). The bottom spans
// x 18..782, z 0..18; the sides x 0..18 and 782..800, z 0..720. View "v1" = front view at 1:10
// with view origin on paper (100, 100): paper = (100 + x / 10, 100 + z / 10).
DraftDocument baseDocument() {
    DraftDocument doc;
    doc.layers = {defaultLayer()};
    DraftSheet s;
    s.id = "s1";
    s.name = "Sheet 1";
    SheetView v;
    v.id = "v1";
    v.assemblyIds = {"cab1"};
    v.kind = SheetViewKind::Front;
    v.scale = {1, 10};
    v.origin = {100, 100};
    v.label = "FRONT";
    s.views.push_back(v);
    doc.sheets.push_back(s);
    return doc;
}

DraftEntity line(std::string id, Vec2 a, Vec2 b) {
    return DraftEntity{std::move(id), {}, DraftLine{{a, {}}, {b, {}}}};
}

DraftSheetRender render(const DraftDocument& doc, const domain::Model& model) {
    auto r = renderDraftSheet(doc, 0, model);
    EXPECT_TRUE(r.ok()) << (r.ok() ? "" : r.error().message);
    return r.value();
}

DraftPoint anchored(const DraftSheetRender& r, const std::string& part, Vec2 paper) {
    const auto a = anchorAt(*r.findView("v1"), part, paper);
    EXPECT_TRUE(a.has_value());
    return DraftPoint{paper, a};
}

TEST(Drafting, SnapsToViewCornerWithModelAnchor) {
    const domain::Model model = domain::fixtures::basicCabinet();
    const DraftSheetRender r = render(baseDocument(), model);
    // Inner bottom-left corner of the carcass at view (18, 0) -> paper (101.8, 100). (The dashed
    // back panel edge at paper y 100.2 crosses x 101.8 at 0.36 mm from the cursor: farther.)
    const auto s = snapPoint(r, {102.0, 99.9}, SnapOptions{});
    ASSERT_TRUE(s.has_value());
    EXPECT_EQ(s->kind, SnapKind::Endpoint);
    EXPECT_TRUE(samePoint(s->point, {101.8, 100.0}, 1e-9));
    ASSERT_TRUE(s->anchor.has_value());
    const auto back = resolveAnchor(*s->anchor, r);
    ASSERT_TRUE(back.has_value());
    EXPECT_TRUE(samePoint(*back, {101.8, 100.0}, 1e-9));
    // Nothing within 2 mm far away from any geometry.
    EXPECT_FALSE(snapPoint(r, {30, 250}, SnapOptions{}).has_value());
}

TEST(Drafting, SnapsMidpointIntersectionPerpendicularCentre) {
    const domain::Model model = domain::fixtures::basicCabinet();
    DraftDocument doc = baseDocument();
    auto& e = doc.sheets[0].entities;
    e.push_back(line("a", {300, 50}, {340, 50}));  // midpoint (320, 50)
    e.push_back(line("b", {390, 60}, {420, 60}));  // crosses c at (400, 60)
    e.push_back(line("c", {400, 50}, {400, 80}));
    e.push_back(line("d", {480, 40}, {540, 40}));  // foot of the perpendicular from (500, 100): (500, 40)
    e.push_back(DraftEntity{"k", {}, DraftCircle{{{600, 100}, {}}, 5}});
    const DraftSheetRender r = render(doc, model);
    auto mid = snapPoint(r, {320.5, 50.5}, SnapOptions{});
    ASSERT_TRUE(mid);
    EXPECT_EQ(mid->kind, SnapKind::Midpoint);
    EXPECT_TRUE(samePoint(mid->point, {320, 50}));
    EXPECT_EQ(mid->entityId, "a");
    auto x = snapPoint(r, {400.4, 60.3}, SnapOptions{});
    ASSERT_TRUE(x);
    EXPECT_EQ(x->kind, SnapKind::Intersection);
    EXPECT_TRUE(samePoint(x->point, {400, 60}));
    auto perp = snapPoint(r, {501, 40.5}, SnapOptions{}, Vec2{500, 100});
    ASSERT_TRUE(perp);
    EXPECT_EQ(perp->kind, SnapKind::Perpendicular);
    EXPECT_TRUE(samePoint(perp->point, {500, 40}));
    // Without `from` there is no perpendicular candidate and nothing else within 2 mm.
    EXPECT_FALSE(snapPoint(r, {501, 40.5}, SnapOptions{}).has_value());
    auto c = snapPoint(r, {600.5, 100.5}, SnapOptions{});
    ASSERT_TRUE(c);
    EXPECT_EQ(c->kind, SnapKind::Center);
    // Quadrant of the circle: (605, 100).
    auto q = snapPoint(r, {605.3, 100.2}, SnapOptions{});
    ASSERT_TRUE(q);
    EXPECT_EQ(q->kind, SnapKind::Quadrant);
    EXPECT_TRUE(samePoint(q->point, {605, 100}));
}

TEST(Drafting, AnchorFractionsAreExactAtCorners) {
    const domain::Model model = domain::fixtures::basicCabinet();
    const DraftSheetRender r = render(baseDocument(), model);
    // Bottom: part frame x along X, z (thickness) along Z, origin (18, 0, 0). View (18, 0) is
    // local x = 0, z = 0; the depth y is free and taken at the box centre -> (0, 0.5, 0).
    const auto a = anchorAt(*r.findView("v1"), "cab1/bottom", {101.8, 100.0});
    ASSERT_TRUE(a);
    EXPECT_EQ(a->fraction, (Vec3{0, 0.5, 0}));
    // (782, 18) -> local x = 764 (fraction 1), z = 18 (fraction 1).
    const auto b = anchorAt(*r.findView("v1"), "cab1/bottom", {178.2, 101.8});
    ASSERT_TRUE(b);
    EXPECT_EQ(b->fraction, (Vec3{1, 0.5, 1}));
    EXPECT_FALSE(anchorAt(*r.findView("v1"), "no.such.part", {101.8, 100.0}));
}

TEST(Drafting, DimensionValueAtViewScaleFollowsTheModel) {
    domain::Model model = domain::fixtures::basicCabinet();
    DraftDocument doc = baseDocument();
    const DraftSheetRender r0 = render(doc, model);
    DraftDimension d;
    d.kind = DraftDimensionKind::Aligned;
    d.viewId = "v1";
    d.offset = -8;
    // Bottom front corners: view (18, 0) and (782, 0) -> paper (101.8, 100) and (178.2, 100).
    d.points = {anchored(r0, "cab1/bottom", {101.8, 100}), anchored(r0, "cab1/bottom", {178.2, 100})};
    doc.sheets[0].entities.push_back(DraftEntity{"dim1", {}, d});
    // Horizontal overall width: outer corners of the sides, view (0, 720) and (800, 720).
    DraftDimension w;
    w.kind = DraftDimensionKind::Horizontal;
    w.viewId = "v1";
    w.points = {anchored(r0, "cab1/side.left", {100, 172}), anchored(r0, "cab1/side.right", {180, 172})};
    doc.sheets[0].entities.push_back(DraftEntity{"dim2", {}, w});
    // Radius of a user circle of 5 paper mm in the 1:10 view: R 50.
    DraftDimension rad;
    rad.kind = DraftDimensionKind::Radius;
    rad.viewId = "v1";
    rad.points = {{{250, 150}, {}}, {{255, 150}, {}}};
    doc.sheets[0].entities.push_back(DraftEntity{"dim3", {}, rad});
    DraftDimension ang;
    ang.kind = DraftDimensionKind::Angular;
    ang.points = {{{300, 150}, {}}, {{310, 150}, {}}, {{300, 160}, {}}};
    doc.sheets[0].entities.push_back(DraftEntity{"dim4", {}, ang});

    DraftSheetRender r = render(doc, model);
    // 76.4 paper mm / 0.1 = 764 mm; 80 / 0.1 = 800; 5 / 0.1 = 50; legs (10,0) and (0,10): 90 deg.
    EXPECT_NEAR(r.findEntity("dim1")->measure->value, 764.0, 1e-9);
    EXPECT_NEAR(r.findEntity("dim2")->measure->value, 800.0, 1e-9);
    EXPECT_NEAR(r.findEntity("dim3")->measure->value, 50.0, 1e-9);
    EXPECT_NEAR(r.findEntity("dim4")->measure->value, 90.0, 1e-9);
    EXPECT_EQ(dimensionLabel(d, *r.findEntity("dim1")->measure, {}), "764");
    EXPECT_EQ(dimensionLabel(rad, *r.findEntity("dim3")->measure, {}), "R 50");
    EXPECT_FALSE(r.findEntity("dim1")->stale);

    // The bottom gets 100 mm longer: its right corner is fraction 1 of the length -> 864.
    model.assemblies[0].findPart(domain::PartId("cab1/bottom"))->length = 864;
    r = render(doc, model);
    EXPECT_NEAR(r.findEntity("dim1")->measure->value, 864.0, 1e-9);
    // Moving the view moves anchored dimensions with it; the value is unchanged.
    doc.sheets[0].views[0].origin = {120, 90};
    r = render(doc, model);
    EXPECT_NEAR(r.findEntity("dim1")->measure->value, 864.0, 1e-9);
    const auto p = resolveAnchor(*std::get<DraftDimension>(doc.sheets[0].entities[0].shape).points[0].anchor, r);
    ASSERT_TRUE(p);
    EXPECT_TRUE(samePoint(*p, {121.8, 90}, 1e-9));
}

TEST(Drafting, MissingAnchorsAreFlaggedStaleNotDropped) {
    domain::Model model = domain::fixtures::basicCabinet();
    DraftDocument doc = baseDocument();
    const DraftSheetRender r0 = render(doc, model);
    DraftDimension d;
    d.kind = DraftDimensionKind::Horizontal;
    d.viewId = "v1";
    d.points = {anchored(r0, "cab1/bottom", {101.8, 100}), anchored(r0, "cab1/bottom", {178.2, 100})};
    doc.sheets[0].entities.push_back(DraftEntity{"dim1", {}, d});
    auto& parts = model.assemblies[0].parts;
    parts.erase(std::remove_if(parts.begin(), parts.end(), [](const domain::Part& p) { return p.id.str() == "cab1/bottom"; }),
                parts.end());
    const DraftSheetRender r = render(doc, model);
    const DraftEntityState* st = r.findEntity("dim1");
    ASSERT_NE(st, nullptr);
    EXPECT_TRUE(st->stale);
    EXPECT_TRUE(st->measure->stale);
    // Last known points: 76.4 paper mm at 1:10.
    EXPECT_NEAR(st->measure->value, 764.0, 1e-9);
    EXPECT_EQ(dimensionLabel(d, *st->measure, {}), "764 ?");
    EXPECT_TRUE(std::any_of(r.diagnostics.begin(), r.diagnostics.end(), [](const core::Diagnostic& g) {
        return g.code == "drawings.drafting.stale_anchor" && g.entityId == "dim1" &&
               g.message.find("cab1/bottom") != std::string::npos;
    }));
    // Still drawn.
    EXPECT_TRUE(std::any_of(r.sheet.primitives.begin(), r.sheet.primitives.end(),
                            [](const Primitive& p) { return elementIdOf(p) == "draft/dim1"; }));
    // Removing the view makes it stale as well.
    doc.sheets[0].views.clear();
    const DraftSheetRender r2 = render(doc, domain::fixtures::basicCabinet());
    EXPECT_TRUE(r2.findEntity("dim1")->stale);
}

TEST(Drafting, PictorialTrueLengthOnlyForAnchoredAligned) {
    const domain::Model model = domain::fixtures::basicCabinet();
    DraftDocument doc = baseDocument();
    SheetView iso;
    iso.id = "v2";
    iso.assemblyIds = {"cab1"};
    iso.kind = SheetViewKind::Isometric;
    iso.scale = {1, 20};
    iso.origin = {300, 120};
    doc.sheets[0].views.push_back(iso);
    DraftDimension d;
    d.kind = DraftDimensionKind::Aligned;
    d.viewId = "v2";
    // Left side, local corners (0,0,0) and (L,0,0): its 720 mm length.
    d.points = {{{0, 0}, DraftAnchor{"v2", "cab1/side.left", {0, 0, 0}}}, {{0, 0}, DraftAnchor{"v2", "cab1/side.left", {1, 0, 0}}}};
    doc.sheets[0].entities.push_back(DraftEntity{"iso1", {}, d});
    d.kind = DraftDimensionKind::Horizontal;
    doc.sheets[0].entities.push_back(DraftEntity{"iso2", {}, d});
    const DraftSheetRender r = render(doc, model);
    EXPECT_NEAR(r.findEntity("iso1")->measure->value, 720.0, 1e-9);
    EXPECT_FALSE(r.findEntity("iso1")->measure->notTrueLength);
    EXPECT_TRUE(r.findEntity("iso2")->measure->notTrueLength);
}

TEST(Drafting, ExportContainsUserGeometryAtPaperScale) {
    const domain::Model model = domain::fixtures::basicCabinet();
    DraftDocument doc = baseDocument();
    doc.sheets[0].entities.push_back(line("ln", {30, 40}, {130, 40}));
    DraftEntity t{"tx", {}, DraftText{{{30, 50}, {}}, "Glue here", 3.5, 0}};
    doc.sheets[0].entities.push_back(t);
    DraftEntity h{"h", {}, DraftHatch{{{{0, 0}, {}}, {{10, 0}, {}}, {{10, 10}, {}}, {{0, 10}, {}}}, 0, 3}};
    doc.sheets[0].entities.push_back(h);
    const DraftSheetRender r = render(doc, model);
    const std::string svg = toSvg(r.sheet);
    EXPECT_NE(svg.find("data-element=\"draft/ln\""), std::string::npos);
    EXPECT_NE(svg.find("Glue here"), std::string::npos);
    const std::string dxf = draftSheetToDxf(r);
    EXPECT_NE(dxf.find("Glue here"), std::string::npos);
    // The 100 mm user line is exported at paper scale: a LINE from (30, 40) to (130, 40).
    const Line* l = nullptr;
    std::size_t hatchLines = 0;
    for (const Primitive& p : r.sheet.primitives)
        if (const auto* x = std::get_if<Line>(&p)) {
            if (x->elementId == "draft/ln") l = x;
            if (x->elementId == "draft/h" && x->style == LineStyle::Thin) ++hatchLines;
        }
    ASSERT_NE(l, nullptr);
    EXPECT_TRUE(samePoint(l->a, {30, 40}) && samePoint(l->b, {130, 40}));
    // Square 10 x 10, horizontal hatch every 3 mm: lines at y = 3, 6, 9 (0 and 10 only touch).
    EXPECT_EQ(hatchLines, 3u);
    // The view label is on the sheet.
    EXPECT_TRUE(std::any_of(r.sheet.primitives.begin(), r.sheet.primitives.end(), [](const Primitive& p) {
        const auto* x = std::get_if<Text>(&p);
        return x != nullptr && x->text == "FRONT" && x->elementId == "v1/label";
    }));
}

TEST(Drafting, HiddenLayersAreNotDrawnAndTitleFieldsApply) {
    const domain::Model model = domain::fixtures::basicCabinet();
    DraftDocument doc = baseDocument();
    doc.layers.push_back(DraftLayer{"L1", "Construction", false, 0xff0000});
    DraftEntity e = line("ln", {30, 40}, {130, 40});
    e.style.layer = "L1";
    doc.sheets[0].entities.push_back(e);
    doc.sheets[0].title.scale = "1:10 / 1:20";
    doc.sheets[0].title.notes = "All edges ABS 2 mm";
    doc.sheets.push_back(DraftSheet{"s2", "Sheet 2", PaperFormat::A4, PaperOrientation::Portrait, {}, {}, {}, {}});
    const DraftSheetRender r = render(doc, model);
    EXPECT_FALSE(std::any_of(r.sheet.primitives.begin(), r.sheet.primitives.end(),
                             [](const Primitive& p) { return elementIdOf(p) == "draft/ln"; }));
    EXPECT_FALSE(r.findEntity("ln")->visible);
    EXPECT_EQ(r.primitiveLayers.size(), r.sheet.primitives.size());
    bool scale = false, notes = false, sheetNo = false;
    for (const Primitive& p : r.sheet.primitives)
        if (const auto* t = std::get_if<Text>(&p)) {
            scale |= t->elementId == "sheet/title.scale" && t->text == "1:10 / 1:20";
            notes |= t->elementId == "sheet/notes" && t->text == "All edges ABS 2 mm";
            sheetNo |= t->elementId == "sheet/title.sheet" && t->text.find('2') != std::string::npos;
        }
    EXPECT_TRUE(scale);
    EXPECT_TRUE(notes);
    EXPECT_TRUE(sheetNo); // sheet 1 of 2
    EXPECT_FALSE(renderDraftSheet(doc, 5, model).ok());
}

TEST(Drafting, EditingHelpersAndChecks) {
    const domain::Model model = domain::fixtures::basicCabinet();
    DraftDocument doc = baseDocument();
    EXPECT_EQ(nextId(doc, "v"), "v2");
    EXPECT_EQ(nextId(doc, "e"), "e1");
    const DraftSheetRender r0 = render(doc, model);
    DraftEntity e{"e1", {}, DraftLine{anchored(r0, "cab1/bottom", {101.8, 100}), {{150, 150}, {}}}};
    translateEntity(e, {10, 5}, r0);
    const auto& l = std::get<DraftLine>(e.shape);
    EXPECT_FALSE(l.a.anchor.has_value());
    EXPECT_TRUE(samePoint(l.a.paper, {111.8, 105}));
    EXPECT_TRUE(samePoint(l.b.paper, {160, 155}));
    EXPECT_TRUE(checkDocument(doc).ok());
    doc.sheets[0].entities.push_back(e);
    doc.sheets[0].entities.push_back(e); // duplicate id
    EXPECT_FALSE(checkDocument(doc).ok());
    doc.sheets[0].entities.pop_back();
    DraftDimension bad;
    bad.kind = DraftDimensionKind::Angular;
    bad.points = {{}, {}};
    doc.sheets[0].entities.push_back(DraftEntity{"e2", {}, bad});
    const auto chk = checkDocument(doc);
    ASSERT_FALSE(chk.ok());
    EXPECT_NE(chk.error().message.find("needs 3 points"), std::string::npos);
    EXPECT_TRUE((DraftDocument{{defaultLayer()}, {}}.empty()));
    // entityAt / viewAt.
    doc.sheets[0].entities.pop_back();
    const DraftSheetRender r = render(doc, model);
    EXPECT_EQ(entityAt(r, {135.9, 130}), "e1");
    EXPECT_EQ(viewAt(r, {140, 130}), "v1");
    EXPECT_EQ(viewAt(r, {5, 5}), "");
}

} // namespace
} // namespace fos::drawings
