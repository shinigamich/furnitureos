// SPDX-License-Identifier: AGPL-3.0-only
// Drawing Studio sheets: ESKD title block data in the studio JSON, one project view per straight
// run, part drawing sheets (grouping, cut sizes, packing) and part masses for the ESKD mass column.
#include "fos/app/drawing_request.hpp"
#include "fos/app/drawing_studio.hpp"
#include "fos/domain/fixtures.hpp"
#include "test_support.hpp"

#include <algorithm>

namespace fos::app::test {
namespace {

using namespace drawings;

const Text* findText(const Sheet& s, const std::string& elementId) {
    for (const Primitive& p : s.primitives)
        if (const Text* t = std::get_if<Text>(&p); t && t->elementId == elementId) return t;
    return nullptr;
}

const PartDrawingGroup* findGroup(const std::vector<PartDrawingGroup>& groups, const std::string& partId) {
    for (const PartDrawingGroup& g : groups)
        if (g.partId == partId) return &g;
    return nullptr;
}

bool overlap(const Rect2& a, const Rect2& b) {
    return a.min.x < b.max.x && b.min.x < a.max.x && a.min.y < b.max.y && b.min.y < a.max.y;
}

bool inside(const Rect2& inner, const Rect2& outer) {
    return inner.min.x >= outer.min.x - 1e-9 && inner.max.x <= outer.max.x + 1e-9 &&
           inner.min.y >= outer.min.y - 1e-9 && inner.max.y <= outer.max.y + 1e-9;
}

domain::Assembly box(const std::string& id, double l, geometry::Vec3 at, double yawDeg = 0) {
    domain::Part p;
    p.id = domain::PartId(id + "/box");
    p.name = id;
    p.length = l;
    p.width = 560;
    p.thickness = 720;
    domain::Assembly a;
    a.id = domain::AssemblyId(id);
    a.name = id;
    a.placement = geometry::Transform::translation(at) * geometry::Transform::rotationZ(yawDeg);
    a.parts.push_back(std::move(p));
    return a;
}

/// Two straight runs: A (800) + B (600) along the back wall, L1 (600) turned by 90 degrees.
domain::Model twoRuns() {
    domain::Model m;
    m.assemblies.push_back(box("A", 800, {0, 0, 0}));
    m.assemblies.push_back(box("B", 600, {800, 0, 0}));
    m.assemblies.push_back(box("L1", 600, {3000, 0, 0}, 90));
    return m;
}

/// basicCabinet with particleboard 650 kg/m3 (HDF density left unknown).
domain::Model weighedCabinet() {
    domain::Model m = domain::fixtures::basicCabinet();
    m.materials[0].density = 650;
    return m;
}

} // namespace

TEST(DrawingSheets, CodecStoresEskdRunAndPartFieldsOnlyWhenSet) {
    DraftDocument doc;
    doc.layers = {defaultLayer()};
    DraftSheet s;
    s.id = "s1";
    s.name = "Sheet 1";
    SheetView plain;
    plain.id = "v1";
    plain.kind = SheetViewKind::Front;
    s.views.push_back(plain);
    doc.sheets.push_back(s);
    // Defaults: none of the new keys.
    const formats::Json j0 = draftToJson(doc);
    const std::string text0 = j0.dump();
    for (const char* key : {"titleBlock", "eskd", "\"run\"", "\"quantity\"", "\"face\"", "\"part\""})
        EXPECT_EQ(text0.find(key), std::string::npos) << key;

    DraftSheet& e = doc.sheets[0];
    e.titleStyle = TitleBlockStyle::Eskd;
    e.eskd.designation = "KC-800.01";
    e.eskd.letter = "O";
    e.eskd.checker = {"Koval", ""};
    e.eskd.approver = {"", "2026-12-10"};
    SheetView run;
    run.id = "v2";
    run.kind = SheetViewKind::ProjectElevation;
    run.runIndex = 1;
    e.views.push_back(run);
    SheetView part;
    part.id = "v3";
    part.kind = SheetViewKind::Part;
    part.partId = "cab1/side.left";
    part.quantity = 3;
    part.face = PartViewFace::B;
    e.views.push_back(part);
    const formats::Json j = draftToJson(doc);
    const formats::Json& js = j["sheets"][0];
    EXPECT_EQ(js["titleBlock"], "eskd");
    EXPECT_EQ(js["eskd"]["designation"], "KC-800.01");
    EXPECT_EQ(js["eskd"]["letter"], "O");
    EXPECT_FALSE(js["eskd"].contains("material"));
    EXPECT_EQ(js["eskd"]["checker"]["surname"], "Koval");
    EXPECT_FALSE(js["eskd"]["checker"].contains("date"));
    EXPECT_EQ(js["eskd"]["approver"]["date"], "2026-12-10");
    EXPECT_FALSE(js["eskd"].contains("developer"));
    EXPECT_FALSE(js["views"][0].contains("run"));
    EXPECT_EQ(js["views"][1]["run"], 1);
    EXPECT_EQ(js["views"][2]["kind"], "part");
    EXPECT_EQ(js["views"][2]["part"], "cab1/side.left");
    EXPECT_EQ(js["views"][2]["quantity"], 3);
    EXPECT_EQ(js["views"][2]["face"], "B");
    const auto back = draftFromJson(j);
    ASSERT_TRUE(back.ok()) << back.error().message;
    EXPECT_EQ(back.value(), doc);

    formats::Json bad = j;
    bad["sheets"][0]["titleBlock"] = "fancy";
    auto r = draftFromJson(bad);
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.error().message.find("titleBlock"), std::string::npos) << r.error().message;
    bad = j;
    bad["sheets"][0]["views"][1]["run"] = 1.5;
    r = draftFromJson(bad);
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.error().message.find("run"), std::string::npos) << r.error().message;
    bad = j;
    bad["sheets"][0]["views"][2]["face"] = "C";
    EXPECT_FALSE(draftFromJson(bad).ok());
    bad = j;
    bad["sheets"][0]["eskd"]["checker"] = "Koval";
    EXPECT_FALSE(draftFromJson(bad).ok());
}

TEST(DrawingSheets, PartMassNeedsTheMaterialDensity) {
    const domain::Model m = weighedCabinet();
    const domain::Part* side = m.assemblies[0].findPart(domain::PartId("cab1/side.left"));
    const domain::Part* back = m.assemblies[0].findPart(domain::PartId("cab1/back"));
    ASSERT_NE(side, nullptr);
    ASSERT_NE(back, nullptr);
    // 0.72 m x 0.56 m x 0.018 m x 650 kg/m3 = 4.71744 kg.
    const auto mass = partMassKg(m, *side);
    ASSERT_TRUE(mass.has_value());
    EXPECT_NEAR(*mass, 4.71744, 1e-9);
    // HDF has no density: unknown, never estimated.
    EXPECT_FALSE(partMassKg(m, *back).has_value());
}

TEST(DrawingSheets, PartGroupsUseTheCutListAndFilters) {
    const domain::Model m = domain::fixtures::basicCabinet();
    PartDrawingSheetsOptions o;
    const auto all = partDrawingGroups(m, o);
    // Left side (with shelf-pin holes), right side, bottom + top (identical), shelf, back.
    ASSERT_EQ(all.size(), 5u);
    const PartDrawingGroup* left = findGroup(all, "cab1/side.left");
    const PartDrawingGroup* right = findGroup(all, "cab1/side.right");
    const PartDrawingGroup* bottom = findGroup(all, "cab1/bottom");
    ASSERT_NE(left, nullptr);
    ASSERT_NE(right, nullptr);
    ASSERT_NE(bottom, nullptr);
    EXPECT_EQ(left->quantity, 1);
    EXPECT_EQ(right->quantity, 1);
    EXPECT_EQ(bottom->quantity, 2);
    EXPECT_EQ(bottom->name, "Bottom / Top");
    EXPECT_EQ(bottom->numbers.size(), 2u);
    EXPECT_TRUE(std::is_sorted(bottom->numbers.begin(), bottom->numbers.end()));
    EXPECT_EQ(findGroup(all, "cab1/top"), nullptr);
    EXPECT_NE(findGroup(all, "cab1/shelf.1"), nullptr);
    EXPECT_NE(findGroup(all, "cab1/back"), nullptr);

    o.filter = PartDrawingFilter::Machined;
    const auto machined = partDrawingGroups(m, o);
    ASSERT_EQ(machined.size(), 1u);
    EXPECT_EQ(machined[0].partId, "cab1/side.left");
    o.filter = PartDrawingFilter::Shaped;
    EXPECT_TRUE(partDrawingGroups(m, o).empty());

    o.filter = PartDrawingFilter::All;
    o.itemIds = {"cab1"};
    EXPECT_EQ(partDrawingGroups(m, o).size(), 5u);
    o.itemIds = {"no.such.item"};
    EXPECT_TRUE(partDrawingGroups(m, o).empty());
}

TEST(DrawingSheets, PartDrawingSheetsShowCutSizesWithoutOverlap) {
    Session s;
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet).ok());
    const domain::Model m = domain::fixtures::basicCabinet();
    DraftDocument d;
    PartDrawingSheetsOptions o;
    o.format = PaperFormat::A3;
    o.orientation = PaperOrientation::Landscape;
    o.date = "2026-12-10";
    auto r = addPartDrawingSheets(d, s.project(), m, o, "Part drawings", QStringLiteral("No. %1 — %2"));
    ASSERT_TRUE(r.ok()) << r.error().message;
    ASSERT_EQ(r.value().groups.size(), 5u);
    ASSERT_EQ(r.value().viewIds.size(), 5u);
    ASSERT_FALSE(r.value().sheets.empty());
    EXPECT_EQ(d.sheets.size(), r.value().sheets.size());
    EXPECT_TRUE(checkDocument(d).ok());

    std::size_t drawn = 0;
    for (const std::size_t index : r.value().sheets) {
        const DraftSheet& sheet = d.sheets[index];
        EXPECT_EQ(sheet.format, PaperFormat::A3);
        EXPECT_EQ(sheet.orientation, PaperOrientation::Landscape);
        auto rr = renderStudioSheet(d, index, m);
        ASSERT_TRUE(rr.ok()) << rr.error().message;
        const DraftSheetRender& render = rr.value();
        for (std::size_t i = 0; i < render.views.size(); ++i) {
            const RenderedSheetView& v = render.views[i];
            ASSERT_TRUE(v.ok) << v.problem;
            EXPECT_TRUE(inside(v.paperBounds, render.sheet.drawingArea)) << v.id;
            for (std::size_t k = i + 1; k < render.views.size(); ++k)
                EXPECT_FALSE(overlap(v.paperBounds, render.views[k].paperBounds)) << v.id << " / " << render.views[k].id;
            ++drawn;
        }
        for (const SheetView& v : sheet.views) {
            EXPECT_EQ(v.kind, SheetViewKind::Part);
            EXPECT_TRUE(v.autoDimensions);
            // Standard scale and the caption "No. <numbers> — <scale>".
            EXPECT_EQ(v.scale.numerator, 1.0);
            EXPECT_EQ(v.label.find("No. "), 0u) << v.label;
            EXPECT_NE(v.label.find(v.scale.text()), std::string::npos) << v.label;
            const std::string id = v.id;
            if (v.partId == "cab1/bottom") {
                // 764 x 560 with ABS 2 mm on L1: cut 764 x (560 - 2) = 764 x 558; two parts.
                EXPECT_EQ(v.quantity, 2);
                EXPECT_EQ(findText(render.sheet, id + "/note.cutsize")->text, "Cut size: 764 \xC3\x97 558 mm");
                EXPECT_NE(findText(render.sheet, id + "/note.finished")->text.find("Qty: 2"), std::string::npos);
            }
            if (v.partId == "cab1/side.right") { // 720 - 2 x 0.4 = 719.2 by 560 - 2 = 558
                EXPECT_EQ(findText(render.sheet, id + "/note.cutsize")->text, "Cut size: 719.2 \xC3\x97 558 mm");
            }
            if (v.partId == "cab1/back") { // no edge band: cut = finished
                EXPECT_EQ(findText(render.sheet, id + "/note.cutsize")->text, "Cut size: 796 \xC3\x97 716 mm");
            }
        }
    }
    EXPECT_EQ(drawn, 5u);

    // Nothing matches: refused, the document stays as it was.
    const DraftDocument before = d;
    o.filter = PartDrawingFilter::Shaped;
    auto none = addPartDrawingSheets(d, s.project(), m, o, "Part drawings", QStringLiteral("No. %1 — %2"));
    ASSERT_FALSE(none.ok());
    EXPECT_EQ(none.error().code, core::ErrorCode::InvalidArgument);
    EXPECT_EQ(d, before);
}

TEST(DrawingSheets, SinglePartEskdSheetFillsMaterialAndMass) {
    Session s;
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet).ok());
    const domain::Model m = weighedCabinet();
    DraftDocument d;
    PartDrawingSheetsOptions o;
    o.filter = PartDrawingFilter::Machined;
    o.titleStyle = TitleBlockStyle::Eskd;
    o.date = "2026-12-10";
    auto r = addPartDrawingSheets(d, s.project(), m, o, "Part drawings", QStringLiteral("No. %1 — %2"));
    ASSERT_TRUE(r.ok()) << r.error().message;
    ASSERT_EQ(r.value().sheets.size(), 1u);
    const DraftSheet& sheet = d.sheets[r.value().sheets[0]];
    EXPECT_EQ(sheet.name, "Left side"); // one part on the sheet: named after it
    EXPECT_EQ(sheet.titleStyle, TitleBlockStyle::Eskd);
    EXPECT_EQ(sheet.format, PaperFormat::A4);
    EXPECT_EQ(sheet.orientation, PaperOrientation::Portrait);
    auto rr = renderStudioSheet(d, r.value().sheets[0], m);
    ASSERT_TRUE(rr.ok()) << rr.error().message;
    const Sheet& paper = rr.value().sheet;
    ASSERT_NE(findText(paper, "sheet/title.material"), nullptr);
    EXPECT_EQ(findText(paper, "sheet/title.material")->text, "Particleboard 18 mm");
    ASSERT_NE(findText(paper, "sheet/title.mass"), nullptr);
    EXPECT_EQ(findText(paper, "sheet/title.mass")->text, "4.72"); // 4.71744 kg
    EXPECT_EQ(findText(paper, "sheet/title.developer.label")->text, "Drawn");
    EXPECT_EQ(findText(paper, "sheet/title.scale")->text, sheet.views[0].scale.text());
}

TEST(DrawingSheets, ProjectViewOfSeveralRunsPlacesOneViewPerRun) {
    Session s;
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet).ok());
    const domain::Model m = twoRuns();
    EXPECT_EQ(runCount(m, {}), 2u);
    EXPECT_EQ(runCount(m, {"A", "B"}), 1u);
    DraftDocument d;
    addSheet(d, s.project(), "Sheet 1", "2026-12-10");
    auto r = placeViews(d, 0, m, {}, SheetViewKind::ProjectElevation, Scale{1, 20}, {200, 150});
    ASSERT_TRUE(r.ok()) << r.error().message;
    ASSERT_EQ(r.value().size(), 2u);
    const SheetView* first = findView(d.sheets[0], r.value()[0]);
    const SheetView* second = findView(d.sheets[0], r.value()[1]);
    ASSERT_NE(first, nullptr);
    ASSERT_NE(second, nullptr);
    EXPECT_EQ(first->runIndex, 0);
    EXPECT_EQ(second->runIndex, 1);
    EXPECT_NE(first->label.find("Run 1"), std::string::npos) << first->label;
    EXPECT_NE(second->label.find("Run 2"), std::string::npos) << second->label;
    auto rr = renderStudioSheet(d, 0, m);
    ASSERT_TRUE(rr.ok()) << rr.error().message;
    const Rect2 a = rr.value().findView(first->id)->paperBounds;
    const Rect2 b = rr.value().findView(second->id)->paperBounds;
    // Run 1 above run 2, 12 mm apart, the pair centred on the click point.
    EXPECT_NEAR(a.min.y - b.max.y, 12.0, 1e-9);
    EXPECT_NEAR((a.max.y + b.min.y) / 2, 150.0, 1e-9);
    EXPECT_NEAR(a.center().x, 200.0, 1e-9);
    EXPECT_NEAR(b.center().x, 200.0, 1e-9);
    // Run 1 is A + B: 1400 mm at 1:20 = 70 mm of carcass width; run 2 is the single 600 mm box.
    EXPECT_GE(a.width(), 70.0);

    // One run: a single view, no run caption.
    DraftDocument one;
    addSheet(one, s.project(), "Sheet 1", "2026-12-10");
    auto single = placeViews(one, 0, m, {"A", "B"}, SheetViewKind::ProjectElevation, Scale{1, 20}, {200, 150});
    ASSERT_TRUE(single.ok()) << single.error().message;
    ASSERT_EQ(single.value().size(), 1u);
    EXPECT_EQ(findView(one.sheets[0], single.value()[0])->runIndex, 0);
    EXPECT_EQ(findView(one.sheets[0], single.value()[0])->label.find("Run"), std::string::npos);
}

} // namespace fos::app::test
