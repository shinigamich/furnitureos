// SPDX-License-Identifier: AGPL-3.0-only
// File > CNC programs: grouping, programs, file names, refusals and the export to a folder.
#include "fos/app/cnc_export.hpp"
#include "test_support.hpp"

#include "fos/formats/tool_table.hpp"

#include <fstream>
#include <sstream>

namespace fos::app::test {
namespace {

using domain::Face;

domain::Operation op(std::string id, domain::OperationShape shape) {
    domain::Operation o;
    o.id = domain::OperationId(std::move(id));
    o.shape = std::move(shape);
    return o;
}
domain::Hole hole(Face face, double u, double v, double diameter = 8) { return {face, u, v, diameter, 10, false}; }

domain::Part panel(const std::string& id, const std::string& name) { // 600 x 400 x 18
    domain::Part p;
    p.id = domain::PartId(id);
    p.name = name;
    p.length = 600;
    p.width = 400;
    p.thickness = 18;
    return p;
}

domain::Model oneAssembly(std::vector<domain::Part> parts) {
    domain::Model m;
    domain::EdgeBand band;
    band.id = domain::EdgeBandId("abs2");
    band.thickness = 2;
    m.edgeBands.push_back(band);
    domain::Assembly a;
    a.id = domain::AssemblyId("cab1");
    a.parts = std::move(parts);
    m.assemblies.push_back(std::move(a));
    return m;
}

void cutCorner(domain::Part& p) { // 40 x 40 off the corner (600, 400)
    domain::PartShape sh;
    sh.outer = domain::finishedContour(p);
    sh.outer.vertices[2].point = {560, 400};
    sh.outer.vertices.insert(sh.outer.vertices.begin() + 2, geometry::ContourVertex{{600, 360}, 0});
    p.shape = sh;
}

CncSettings demo() {
    CncSettings s;
    s.tools = cncDemoTools();
    return s;
}

std::string read(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

TEST(CncExport, GroupsIdenticalPartsAndSeparatesFaces) {
    auto a = panel("a", "Side"), b = panel("b", "Side"), c = panel("c", "Side"), d = panel("d", "Top"),
         e = panel("e", "Edge only"), g = panel("g", "Glass");
    a.operations = {op("a1", hole(Face::A, 50, 50)), op("a2", hole(Face::B, 70, 50))};
    b.operations = {op("b1", hole(Face::A, 50, 50)), op("b2", hole(Face::B, 70, 50))}; // identical to a
    c.operations = {op("c1", hole(Face::A, 51, 50))};                                 // other position
    e.operations = {op("e1", hole(Face::W1, 50, 9))};
    g.operations = {op("g1", hole(Face::A, 50, 50))};
    g.custom[domain::kGlassPaneKey] = "true";
    const auto list = cncJobs(oneAssembly({a, b, c, d, e, g}));
    ASSERT_EQ(list.jobs.size(), 3u); // a+b face A, a+b face B, c face A
    EXPECT_EQ(list.jobs[0].quantity(), 2);
    EXPECT_EQ(list.jobs[0].partIds, QStringList({QStringLiteral("a"), QStringLiteral("b")}));
    EXPECT_EQ(list.jobs[0].face, Face::A);
    EXPECT_EQ(list.jobs[1].face, Face::B);
    EXPECT_EQ(list.jobs[1].quantity(), 2);
    EXPECT_EQ(list.jobs[2].quantity(), 1);
    EXPECT_EQ(list.jobs[0].fileStem, QStringLiteral("Side_600x400x18_A"));
    EXPECT_EQ(list.jobs[1].fileStem, QStringLiteral("Side_600x400x18_B"));
    EXPECT_EQ(list.jobs[2].fileStem, QStringLiteral("Side_600x400x18_A-2")); // same name, other holes
}

TEST(CncExport, SafeFileNames) {
    EXPECT_EQ(cncFileStem(QStringLiteral("Полиця верхня"), 562, 540.5, 18), QStringLiteral("Polytsia verkhnia_562x540.5x18"));
    EXPECT_EQ(cncFileStem(QStringLiteral("../a\\b:c*?\"<>|"), 1, 2, 3), QStringLiteral("_a_b_c_______1x2x3"));
    EXPECT_EQ(cncFileStem(QStringLiteral("  ... "), 1, 2, 3), QStringLiteral("part_1x2x3"));
    EXPECT_EQ(cncFileStem(QString(200, QLatin1Char('x')), 1, 2, 3).size(), 60 + 6); // "_1x2x3"
}

TEST(CncExport, StockStateShiftsTheHole) {
    auto p = panel("a", "Side");
    for (auto& e : p.edges) e = domain::EdgeBandId("abs2");
    p.operations = {op("h", hole(Face::A, 50, 50)), op("w", hole(Face::W2, 50, 9)), op("v", hole(Face::W1, 50, 9))};
    const auto list = cncJobs(oneAssembly({p}));
    ASSERT_EQ(list.jobs.size(), 1u);
    auto s = demo();
    auto r = makeCncResult(list, list.jobs[0], s);
    ASSERT_TRUE(r.ready()) << r.message.toStdString();
    EXPECT_NE(r.text.find("G1 X70.000 Y70.000 Z8.000"), std::string::npos); // 20 + 50
    EXPECT_EQ(r.operationsDone, 1);
    ASSERT_EQ(r.skipped.size(), 2u);
    EXPECT_EQ(r.skipped[0].reason, QStringLiteral("on edge W2: needs a horizontal spindle"));
    EXPECT_EQ(CncText::skipped(r), QStringLiteral("2 on edge W1, W2: horizontal spindle needed"));
    EXPECT_EQ(r.fileName, QStringLiteral("Side_600x400x18_A.nc"));
    s.stockState = cam::StockState::SawBlank;
    r = makeCncResult(list, list.jobs[0], s);
    ASSERT_TRUE(r.ready()) << r.message.toStdString();
    EXPECT_NE(r.text.find("G1 X68.000 Y68.000 Z8.000"), std::string::npos); // 20 + 50 - 2
    EXPECT_EQ(r.fileName, QStringLiteral("Side_600x400x18_A_blank.nc"));    // never mistaken for the other one
}

TEST(CncExport, ShapedPartOnBothFacesRoutesTheOutlineOnce) {
    auto p = panel("a", "Top"), q = panel("b", "Shelf");
    cutCorner(p);
    cutCorner(q);
    p.operations = {op("ha", hole(Face::A, 50, 50)), op("hb", hole(Face::B, 90, 50))};
    const auto list = cncJobs(oneAssembly({p, q}));
    ASSERT_EQ(list.jobs.size(), 3u);
    EXPECT_FALSE(list.jobs[0].routesContours);
    EXPECT_TRUE(list.jobs[1].routesContours);
    EXPECT_EQ(list.jobs[2].face, Face::A); // no operation at all: outline only
    EXPECT_TRUE(list.jobs[2].routesContours);
    auto s = demo();
    s.stockState = cam::StockState::SawBlank; // does not apply to shaped parts
    const auto a = makeCncResult(list, list.jobs[0], s), b = makeCncResult(list, list.jobs[1], s),
               c = makeCncResult(list, list.jobs[2], s);
    ASSERT_TRUE(a.ready() && b.ready() && c.ready());
    EXPECT_EQ(a.contoursDone, 0);
    EXPECT_EQ(b.contoursDone, 1);
    EXPECT_EQ(c.contoursDone, 1);
    EXPECT_EQ(a.text.find("contour.outline"), std::string::npos);
    EXPECT_NE(b.text.find("contour.outline"), std::string::npos);
    EXPECT_EQ(a.fileName, QStringLiteral("Top_600x400x18_A.nc"));
    EXPECT_EQ(CncText::done(b), QStringLiteral("1 + outline"));
    EXPECT_EQ(CncText::done(c), QStringLiteral("outline"));
    EXPECT_TRUE(CncText::details(list.jobs[0], a).contains(QStringLiteral("Run this program first")));
}

TEST(CncExport, SavesOnlyConfirmedProgramsWithoutErrors) {
    auto good = panel("a", "Side"), longPart = panel("b", "Long"), odd = panel("c", "Odd");
    good.operations = {op("h", hole(Face::A, 50, 50))};
    longPart.length = 3300; // X 20 + 3280 = 3300 > 3200, the demo envelope
    longPart.operations = {op("h", hole(Face::A, 3280, 50))};
    odd.operations = {op("h", hole(Face::A, 50, 50, 6.3))}; // no such drill
    const auto list = cncJobs(oneAssembly({good, longPart, odd}));
    ASSERT_EQ(list.jobs.size(), 3u);
    std::vector<CncResult> r;
    for (const auto& job : list.jobs) r.push_back(makeCncResult(list, job, demo()));
    EXPECT_TRUE(r[0].ready());
    for (std::size_t i : {std::size_t{1}, std::size_t{2}}) {
        EXPECT_FALSE(r[i].ready());
        EXPECT_TRUE(r[i].text.empty());
        EXPECT_TRUE(r[i].fileName.isEmpty());
        EXPECT_FALSE(r[i].message.isEmpty());
    }
    TempDir dir;
    auto files = [&] { return std::distance(std::filesystem::directory_iterator(dir.path), {}); };
    EXPECT_FALSE(saveCncPrograms({&r[0]}, dir.path, false).ok()); // no confirmation
    EXPECT_FALSE(saveCncPrograms({&r[0], &r[1]}, dir.path, true).ok()); // one refused: nothing at all
    EXPECT_FALSE(saveCncPrograms({}, dir.path, true).ok());
    EXPECT_FALSE(saveCncPrograms({&r[0]}, dir.path / "missing", true).ok());
    EXPECT_EQ(files(), 0);
    EXPECT_TRUE(existingCncFiles({&r[0]}, dir.path).isEmpty());
    auto written = saveCncPrograms({&r[0]}, dir.path, true);
    ASSERT_TRUE(written.ok()) << written.error().message;
    EXPECT_EQ(written.value(), QStringList({QStringLiteral("Side_600x400x18_A.nc")}));
    EXPECT_EQ(files(), 1); // no temporary or backup file left
    EXPECT_EQ(read(dir.path / "Side_600x400x18_A.nc"), r[0].text);
    EXPECT_NE(r[0].text.find("UNVERIFIED"), std::string::npos);
    EXPECT_EQ(existingCncFiles({&r[0]}, dir.path).size(), 1);
}

TEST(CncExport, ToolTableFile) {
    TempDir dir;
    const auto file = dir.path / "t.fostools";
    ASSERT_TRUE(formats::saveToolTable(file, formats::toolTableFromLibrary(cncDemoTools()), {"test", "1"}).ok());
    auto tools = loadCncTools(file);
    ASSERT_TRUE(tools.ok()) << tools.error().message;
    EXPECT_EQ(tools.value().tools().size(), 15u); // 11 drills + 4 end mills
    EXPECT_FALSE(loadCncTools(dir.path / "none.fostools").ok());
    std::ofstream(dir.path / "bad.fostools") << "{}";
    EXPECT_FALSE(loadCncTools(dir.path / "bad.fostools").ok());
}

TEST(CncExport, SessionProject) {
    Session s;
    ASSERT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet).ok());
    const auto list = cncJobs(s);
    EXPECT_EQ(list.modelErrors, 0);
    ASSERT_FALSE(list.jobs.empty());
    for (const auto& job : list.jobs) {
        const auto r = makeCncResult(list, job, demo());
        EXPECT_TRUE(r.ready()) << job.name.toStdString() << ": " << r.message.toStdString();
    }
}

TEST(CncExport, DemoToolsReachPilotHolesAndNarrowGrooves) {
    // The same library without the 2.5 mm drill and the 3 mm end mill.
    CncSettings fewer = demo();
    fewer.tools = cam::ToolLibrary{};
    const cam::ToolLibrary all = cncDemoTools();
    for (const auto& tool : all.tools()) {
        if (tool.diameter == 2.5 || (tool.kind == cam::ToolKind::EndMill && tool.diameter == 3)) continue;
        ASSERT_TRUE(fewer.tools.add(tool).ok());
    }
    int before = 0, now = 0, total = 0;
    for (const TemplateKind kind : allTemplates()) {
        Session s;
        ASSERT_TRUE(s.newFromTemplate(kind).ok());
        const auto list = cncJobs(s);
        for (const auto& job : list.jobs) {
            const bool a = makeCncResult(list, job, fewer).ready(), b = makeCncResult(list, job, demo()).ready();
            EXPECT_TRUE(b || !a) << templateToken(kind) << " " << job.fileStem.toStdString(); // nothing gets worse
            before += a;
            now += b;
            ++total;
        }
    }
    EXPECT_LT(before, total);
    EXPECT_EQ(now, total); // every program of the ready-made cabinets
}

} // namespace
} // namespace fos::app::test
