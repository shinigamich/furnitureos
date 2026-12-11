// SPDX-License-Identifier: AGPL-3.0-only
// Drawing Studio placed views: part drawings (SheetViewKind::Part), ESKD sheets that fill the
// material / mass of a single part, and project views of a chosen straight run (runIndex).
#include "fos/drawings/drafting_render.hpp"
#include "test_util.hpp"

#include <algorithm>

namespace fos::drawings {
namespace {

using testing::near;
using testing::samePoint;

const Text* findText(const Sheet& s, const std::string& elementId) {
    for (const Primitive& p : s.primitives)
        if (const Text* t = std::get_if<Text>(&p); t && t->elementId == elementId) return t;
    return nullptr;
}

bool hasDiagnostic(const core::Diagnostics& ds, const std::string& code, const std::string& fragment = {}) {
    return std::any_of(ds.begin(), ds.end(), [&](const core::Diagnostic& d) {
        return d.code == code && d.message.find(fragment) != std::string::npos;
    });
}

// Part view of the fixture's left side (720 x 560 x 18, L1 abs2, W1 + W2 abs04, two holes on
// face B) at 1:5 with the view origin (= part origin, face A: u = x, v = y) on paper (100, 100).
DraftDocument partDocument(int quantity = 1) {
    DraftDocument doc;
    doc.layers = {defaultLayer()};
    DraftSheet s;
    s.id = "s1";
    s.name = "Parts";
    SheetView v;
    v.id = "v1";
    v.kind = SheetViewKind::Part;
    v.partId = "cab1/side.left";
    v.quantity = quantity;
    v.scale = {1, 5};
    v.origin = {100, 100};
    s.views.push_back(v);
    doc.sheets.push_back(s);
    return doc;
}

domain::Assembly box(const std::string& id, double l, Vec3 at, double yawDeg = 0) {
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

/// Two straight runs: A + B along the back wall (run 1) and L1 turned by 90 degrees (run 2).
domain::Model twoRuns() {
    domain::Model m;
    m.assemblies.push_back(box("A", 800, {0, 0, 0}));
    m.assemblies.push_back(box("B", 600, {800, 0, 0}));
    m.assemblies.push_back(box("L1", 600, {3000, 0, 0}, 90));
    return m;
}

} // namespace

TEST(DraftPartView, DrawsThePartAtScaleWithNotesAndAnchors) {
    const domain::Model m = domain::fixtures::basicCabinet();
    auto r = renderDraftSheet(partDocument(2), 0, m);
    ASSERT_TRUE(r.ok()) << r.error().message;
    const RenderedSheetView* v = r.value().findView("v1");
    ASSERT_NE(v, nullptr);
    ASSERT_TRUE(v->ok) << v->problem;
    // Outline 720 x 560 at 1:5: paper x 100..244, y 100..212.
    bool bottom = false, right = false;
    for (const SnapSegment& s : r.value().segments) {
        bottom = bottom || ((samePoint(s.a, {100, 100}) && samePoint(s.b, {244, 100})) ||
                            (samePoint(s.b, {100, 100}) && samePoint(s.a, {244, 100})));
        right = right || ((samePoint(s.a, {244, 100}) && samePoint(s.b, {244, 212})) ||
                          (samePoint(s.b, {244, 100}) && samePoint(s.a, {244, 212})));
    }
    EXPECT_TRUE(bottom);
    EXPECT_TRUE(right);
    // The two 5 mm holes are drawn (hidden on face B seen from A): circles of radius 2.5 / 5 = 0.5.
    EXPECT_EQ(std::count_if(r.value().circles.begin(), r.value().circles.end(),
                            [](const SnapCircle& c) { return near(c.radius, 0.5); }),
              2);
    // Notes: name, finished size with quantity, cut size = 720 - 0.4 - 0.4 by 560 - 2 (domain::cutSize).
    const Sheet& sheet = r.value().sheet;
    ASSERT_NE(findText(sheet, "v1/title"), nullptr);
    EXPECT_EQ(findText(sheet, "v1/title")->text, "Left side");
    EXPECT_NE(findText(sheet, "v1/note.finished")->text.find("Qty: 2"), std::string::npos);
    EXPECT_EQ(findText(sheet, "v1/note.cutsize")->text, "Cut size: 719.2 \xC3\x97 558 mm");
    EXPECT_NE(findText(sheet, "v1/note.material")->text.find("Particleboard 18 mm"), std::string::npos);
    // Edge-band marks of the three banded edges and the overall dimensions.
    EXPECT_NE(findText(sheet, "v1/dim.overall.length"), nullptr);
    // A corner anchor follows the part frame: (L, W) is paper (244, 212).
    const auto a = anchorAt(*v, "cab1/side.left", {244, 212});
    ASSERT_TRUE(a.has_value());
    EXPECT_TRUE(near(a->fraction.x, 1));
    EXPECT_TRUE(near(a->fraction.y, 1));
    EXPECT_TRUE(samePoint(*resolveAnchor(*a, r.value()), {244, 212}));
}

TEST(DraftPartView, FaceBAndMissingPart) {
    const domain::Model m = domain::fixtures::basicCabinet();
    DraftDocument doc = partDocument();
    doc.sheets[0].views[0].face = PartViewFace::B;
    auto r = renderDraftSheet(doc, 0, m);
    ASSERT_TRUE(r.ok());
    ASSERT_TRUE(r.value().views[0].ok);
    // Face B: v = -y, so the outline spans paper y 100 - 112 .. 100.
    EXPECT_FALSE(r.value().segments.empty());
    for (const SnapSegment& s : r.value().segments) EXPECT_LE(std::max(s.a.y, s.b.y), 100 + 1e-9);

    doc.sheets[0].views[0].partId = "nope";
    auto missing = renderDraftSheet(doc, 0, m);
    ASSERT_TRUE(missing.ok());
    EXPECT_FALSE(missing.value().views[0].ok);
    EXPECT_TRUE(hasDiagnostic(missing.value().diagnostics, "drawings.drafting.view_failed", "'nope'"));
}

TEST(DraftPartView, EskdSheetFillsMaterialAndKnownMassOfASinglePart) {
    const domain::Model m = domain::fixtures::basicCabinet();
    DraftDocument doc = partDocument();
    doc.sheets[0].titleStyle = TitleBlockStyle::Eskd;
    doc.sheets[0].format = PaperFormat::A4;
    doc.sheets[0].orientation = PaperOrientation::Portrait;
    DraftRenderOptions options;
    // Without a mass function the mass column stays empty; the material comes from the model.
    auto r = renderDraftSheet(doc, 0, m, options);
    ASSERT_TRUE(r.ok()) << r.error().message;
    EXPECT_EQ(findText(r.value().sheet, "sheet/title.material")->text, "Particleboard 18 mm");
    EXPECT_EQ(findText(r.value().sheet, "sheet/title.mass"), nullptr);
    EXPECT_EQ(findText(r.value().sheet, "sheet/title.scale")->text, "1:5");
    EXPECT_EQ(findText(r.value().sheet, "sheet/title.title")->text, "Parts");
    // A known mass is printed with 2 decimals; an unknown one (nullopt) leaves the column empty.
    options.partMassKg = [](const domain::Part& p) -> std::optional<double> {
        return p.id.str() == "cab1/side.left" ? std::optional<double>(5.3424) : std::nullopt;
    };
    r = renderDraftSheet(doc, 0, m, options);
    EXPECT_EQ(findText(r.value().sheet, "sheet/title.mass")->text, "5.34");
    // Typed fields win; a second view makes it a multi-part sheet (nothing filled).
    doc.sheets[0].eskd.material = "MDF";
    r = renderDraftSheet(doc, 0, m, options);
    EXPECT_EQ(findText(r.value().sheet, "sheet/title.material")->text, "MDF");
    doc.sheets[0].eskd.material.clear();
    SheetView second = doc.sheets[0].views[0];
    second.id = "v2";
    second.partId = "cab1/shelf.1";
    doc.sheets[0].views.push_back(second);
    r = renderDraftSheet(doc, 0, m, options);
    EXPECT_EQ(findText(r.value().sheet, "sheet/title.material"), nullptr);
    EXPECT_EQ(findText(r.value().sheet, "sheet/title.mass"), nullptr);
}

TEST(DraftProjectRuns, RunIndexChoosesTheStraightRun) {
    const domain::Model m = twoRuns();
    DraftDocument doc;
    doc.layers = {defaultLayer()};
    DraftSheet s;
    s.id = "s1";
    for (int run = 0; run < 3; ++run) {
        SheetView v;
        v.id = "v" + std::to_string(run + 1);
        v.kind = SheetViewKind::ProjectElevation;
        v.scale = {1, 20};
        v.origin = {40.0 + 120.0 * run, 150};
        v.runIndex = run;
        s.views.push_back(v);
    }
    doc.sheets.push_back(s);
    auto r = renderDraftSheet(doc, 0, m);
    ASSERT_TRUE(r.ok());
    // Run 1: A and B (800 + 600 wide, run frame x 0..1400 -> paper 40..110); run 2: L1 alone.
    ASSERT_TRUE(r.value().views[0].ok);
    EXPECT_EQ(r.value().views[0].parts.size(), 2u);
    EXPECT_TRUE(near(r.value().views[0].paperBounds.max.x - 40.0, 70.0, 1e-6));
    ASSERT_TRUE(r.value().views[1].ok) << r.value().views[1].problem;
    ASSERT_EQ(r.value().views[1].parts.size(), 1u);
    EXPECT_TRUE(r.value().views[1].parts.contains("L1/box"));
    EXPECT_TRUE(hasDiagnostic(r.value().diagnostics, "drawings.overview.runs", "shows run 2"));
    // There is no third run: that view fails, the others are drawn.
    EXPECT_FALSE(r.value().views[2].ok);
    EXPECT_TRUE(hasDiagnostic(r.value().diagnostics, "drawings.drafting.view_failed", "only 2 run(s)"));
}

TEST(DraftProjectRuns, CheckDocumentRefusesBadPartAndRunFields) {
    DraftDocument doc = partDocument();
    EXPECT_TRUE(checkDocument(doc).ok());
    doc.sheets[0].views[0].quantity = 0;
    EXPECT_FALSE(checkDocument(doc).ok());
    doc.sheets[0].views[0].quantity = 1;
    doc.sheets[0].views[0].partId.clear();
    EXPECT_FALSE(checkDocument(doc).ok());
    doc = partDocument();
    doc.sheets[0].views[0].runIndex = -1;
    EXPECT_FALSE(checkDocument(doc).ok());
    EXPECT_STREQ(toString(SheetViewKind::Part), "part");
}

} // namespace fos::drawings
