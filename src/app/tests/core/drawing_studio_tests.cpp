// SPDX-License-Identifier: AGPL-3.0-only
// Drawing Studio: sheets stored in the project (byte-identical files without them), codec round
// trip, undo / redo through the project stack, view placement, clipboard, export with user geometry.
#include "fos/app/drawing_studio.hpp"
#include "fos/project/file.hpp"
#include "test_support.hpp"

#include <QTemporaryDir>

#include <fstream>
#include <sstream>

namespace fos::app::test {
namespace {

using namespace drawings;

DraftDocument fullDocument() {
    DraftDocument doc;
    doc.layers = {defaultLayer(), DraftLayer{"L1", "Dims", false, 0x1e90ff}};
    DraftSheet s;
    s.id = "s1";
    s.name = "Carcass";
    s.format = PaperFormat::Custom;
    s.custom = {500, 300};
    s.title = {"Kitchen", "", "Me", "2026-12-01", "", "Line 1\nLine 2"};
    SheetView v;
    v.id = "v1";
    v.assemblyIds = {"cab1"};
    v.kind = SheetViewKind::Exploded;
    v.explodeFactor = 2.0;
    v.balloons = true;
    v.direction = IsoDirection::FrontRight;
    v.scale = {1, 20};
    v.origin = {120.5, 80.25};
    v.label = "Exploded 1:20";
    s.views.push_back(v);
    SheetView w;
    w.id = "v2";
    w.kind = SheetViewKind::Top;
    w.sectionPosition = 300;
    w.hiddenLines = HiddenLineMode::Omit;
    w.autoDimensions = true;
    s.views.push_back(w);
    const DraftPoint a{{10, 20}, DraftAnchor{"v1", "cab1/bottom", {1, 0.5, 0}}};
    const DraftPoint b{{30, 20}, {}};
    DraftStyle dashed{DraftLineType::Dashed, 0.25, "L1"};
    s.entities = {
        {"e1", {}, DraftLine{a, b}},
        {"e2", dashed, DraftPolyline{{a, b, {{30, 40}, {}}}, true}},
        {"e3", {}, DraftCircle{b, 5}},
        {"e4", {}, DraftArc{b, 6, 10, 200}},
        {"e5", {}, DraftText{b, "Two\nlines", 5, 30}},
        {"e6", {}, DraftLeader{a, b, "Hinge", 2.5}},
        {"e7", {}, DraftHatch{{a, b, {{30, 40}, {}}}, 135, 2}},
        {"e8", {DraftLineType::Solid, 0.18, "0"},
         DraftDimension{DraftDimensionKind::Angular, {a, b, {{30, 40}, {}}}, 12, "v1", std::string("approx."), 3,
                        DraftLevelUnit::Metres}},
    };
    doc.sheets.push_back(s);
    return doc;
}

TEST(StudioScale, TypedScales) {
    const auto is = [](const char* text, double n, double m) {
        const Scale s = parseScale(QString::fromLatin1(text));
        return s.numerator == n && s.denominator == m;
    };
    EXPECT_TRUE(is("1:10", 1, 10));
    EXPECT_TRUE(is(" 2 : 1 ", 2, 1));
    EXPECT_TRUE(is("1:2,5", 1, 2.5)); // a standard reduction, with the decimal comma
    EXPECT_TRUE(is("1:2.5", 1, 2.5));
    for (const char* wrong : {"", "10", "1:0", "-1:5", "1:2:3", "a:b"}) EXPECT_TRUE(is(wrong, 0, 1)) << wrong;
}

TEST(DrawingStudio, CodecRoundTripIsLossless) {
    const DraftDocument doc = fullDocument();
    const auto back = draftFromJson(draftToJson(doc));
    ASSERT_TRUE(back.ok()) << back.error().message;
    EXPECT_EQ(back.value(), doc);
    // Same text again (deterministic).
    EXPECT_EQ(draftToJson(back.value()).dump(), draftToJson(doc).dump());
}

TEST(DrawingStudio, CodecStoresOrdinatesAndLevelMarks) {
    DraftDocument doc = fullDocument();
    const DraftPoint base{{10, 20}, DraftAnchor{"v1", "cab1/bottom", {0, 0, 0}}};
    const DraftPoint p{{40, 35}, {}};
    DraftDimension ox;
    ox.kind = DraftDimensionKind::OrdinateX;
    ox.points = {base, p};
    ox.offset = -10;
    ox.viewId = "v1";
    DraftDimension oy = ox;
    oy.kind = DraftDimensionKind::OrdinateY;
    DraftDimension lv = ox;
    lv.kind = DraftDimensionKind::Level;
    lv.offset = 12;
    DraftDimension lvmm = lv;
    lvmm.levelUnit = DraftLevelUnit::Millimetres;
    auto& ents = doc.sheets[0].entities;
    ents.push_back({"o1", {}, ox});
    ents.push_back({"o2", {}, oy});
    ents.push_back({"l1", {}, lv});
    ents.push_back({"l2", {}, lvmm});
    const formats::Json j = draftToJson(doc);
    const auto& je = j["sheets"][0]["entities"];
    const std::size_t n = je.size();
    ASSERT_EQ(n, 12u);
    EXPECT_EQ(je[n - 4]["kind"], "ordinateX");
    EXPECT_EQ(je[n - 3]["kind"], "ordinateY");
    EXPECT_EQ(je[n - 2]["kind"], "level");
    // The level unit is written only when it is not the default (metres).
    EXPECT_FALSE(je[n - 2].contains("levelUnit"));
    EXPECT_EQ(je[n - 1]["levelUnit"], "mm");
    for (std::size_t i = 0; i + 4 < n; ++i) EXPECT_FALSE(je[i].contains("levelUnit"));
    const auto back = draftFromJson(j);
    ASSERT_TRUE(back.ok()) << back.error().message;
    EXPECT_EQ(back.value(), doc);
    // An unknown unit is refused with its path.
    formats::Json bad = j;
    bad["sheets"][0]["entities"][n - 1]["levelUnit"] = "inch";
    const auto r = draftFromJson(bad);
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.error().message.find("levelUnit"), std::string::npos) << r.error().message;
    // A level mark needs its two points.
    bad = j;
    bad["sheets"][0]["entities"][n - 2]["points"].erase(1);
    EXPECT_FALSE(draftFromJson(bad).ok());
}

TEST(DrawingStudio, CodecRefusesMalformedData) {
    formats::Json j = draftToJson(fullDocument());
    j["sheets"][0]["entities"][0]["type"] = "spline";
    auto r = draftFromJson(j);
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.error().message.find("sheets[0].entities[0].type"), std::string::npos);
    j = draftToJson(fullDocument());
    j["sheets"][0]["views"][0]["scale"] = formats::Json::array({1, 0});
    r = draftFromJson(j);
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.error().message.find("scale"), std::string::npos);
    EXPECT_FALSE(draftFromJson(formats::Json::array()).ok());
}

TEST(DrawingStudio, StoredInProjectWithUndoAndOldFilesUnchanged) {
    Session s;
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet).ok());
    const auto before = project::serializeProject(s.project(), "2026-12-01T00:00:00Z");
    ASSERT_TRUE(before.ok());
    EXPECT_EQ(before.value().find(kDraftingKey), std::string::npos);
    // Empty document: no key.
    auto doc = draftDocument(s.project());
    ASSERT_TRUE(doc.ok());
    EXPECT_TRUE(doc.value().empty());

    DraftDocument d = doc.value();
    addSheet(d, s.project(), "Sheet 1", "2026-12-01");
    const auto placed =
        placeView(d, 0, s.resolved()->model, {"cab1"}, SheetViewKind::Front, Scale{1, 10}, {200, 150});
    ASSERT_TRUE(placed.ok()) << placed.error().message;
    ASSERT_TRUE(s.execute(setDraftDocumentCommand(d, {"Place drawing view", {}})).ok());
    auto stored = draftDocument(s.project());
    ASSERT_TRUE(stored.ok());
    EXPECT_EQ(stored.value(), d);
    // The view is centred on (200, 150).
    auto r = renderStudioSheet(stored.value(), 0, s.resolved()->model);
    ASSERT_TRUE(r.ok());
    const Rect2 box = r.value().views.front().paperBounds;
    EXPECT_NEAR(box.center().x, 200.0, 1e-9);
    EXPECT_NEAR(box.center().y, 150.0, 1e-9);
    // Saved and loaded back.
    const auto text = project::serializeProject(s.project(), "2026-12-01T00:00:00Z");
    ASSERT_TRUE(text.ok());
    auto loaded = project::parseProject(text.value());
    ASSERT_TRUE(loaded.ok()) << loaded.error().message;
    EXPECT_EQ(draftDocument(loaded.value().project).value(), d);
    // Undo removes the key again: the file is byte-identical to the one before.
    ASSERT_TRUE(s.undo().ok());
    EXPECT_EQ(project::serializeProject(s.project(), "2026-12-01T00:00:00Z").value(), before.value());
    ASSERT_TRUE(s.redo().ok());
    EXPECT_EQ(draftDocument(s.project()).value(), d);
    // An invalid document is refused and changes nothing.
    DraftDocument broken = d;
    broken.sheets[0].views[0].scale = {1, -5};
    EXPECT_FALSE(s.execute(setDraftDocumentCommand(broken, {"Change drawing view", {}})).ok());
    EXPECT_EQ(draftDocument(s.project()).value(), d);
}

TEST(DrawingStudio, CopyPasteAndExportWithUserGeometry) {
    Session s;
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet).ok());
    DraftDocument d = draftDocument(s.project()).value();
    addSheet(d, s.project(), "Sheet 1", "2026-12-01");
    ASSERT_TRUE(placeView(d, 0, s.resolved()->model, {}, SheetViewKind::Front, Scale{1, 10}, {200, 150}).ok());
    d.sheets[0].entities.push_back({"e1", {}, DraftLine{{{30, 40}, {}}, {{130, 40}, {}}}});
    d.sheets[0].entities.push_back({"e2", {}, DraftText{{{30, 50}, {}}, "Glue here", 3.5, 0}});
    auto r = renderStudioSheet(d, 0, s.resolved()->model);
    ASSERT_TRUE(r.ok());
    const std::string clip = copyEntities(d.sheets[0], r.value(), {"e1", "e2"});
    ASSERT_FALSE(clip.empty());
    auto ids = pasteEntities(d, 0, clip, {10, -5});
    ASSERT_TRUE(ids.ok()) << ids.error().message;
    ASSERT_EQ(ids.value().size(), 2u);
    const DraftEntity* pasted = findEntity(d.sheets[0], ids.value()[0]);
    ASSERT_NE(pasted, nullptr);
    EXPECT_EQ(std::get<DraftLine>(pasted->shape).a.paper, (geometry::Vec2{40, 35}));
    EXPECT_FALSE(pasteEntities(d, 0, "hello", {}).ok());

    auto sheets = renderAllSheets(d, s.resolved()->model);
    ASSERT_TRUE(sheets.ok());
    QTemporaryDir dir;
    const std::filesystem::path svg = dir.filePath(QStringLiteral("s.svg")).toStdString();
    ASSERT_TRUE(exportStudioSvg(sheets.value(), svg).ok());
    std::ifstream in(svg);
    std::stringstream ss;
    ss << in.rdbuf();
    EXPECT_NE(ss.str().find("data-element=\"draft/e1\""), std::string::npos);
    EXPECT_NE(ss.str().find("Glue here"), std::string::npos);
    const std::filesystem::path dxf = dir.filePath(QStringLiteral("s.dxf")).toStdString();
    ASSERT_TRUE(exportStudioDxf(sheets.value(), dxf).ok());
    std::ifstream dxfIn(dxf);
    std::stringstream ds;
    ds << dxfIn.rdbuf();
    EXPECT_NE(ds.str().find("Glue here"), std::string::npos);
    EXPECT_TRUE(exportStudioPdf(sheets.value(), dir.filePath(QStringLiteral("s.pdf")).toStdString(), "t").ok());
}

} // namespace
} // namespace fos::app::test
