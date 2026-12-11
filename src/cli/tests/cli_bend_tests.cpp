// SPDX-License-Identifier: AGPL-3.0-only
// Bent free panels (ADR-0009) through the CLI: the reference project gets a free panel bent
// R 300 inner, 90 deg, straights 100 / 50 on 18 mm particleboard (flat blank
// 100 + pi/2 x 309 + 50 = 635.38 mm) through the project command (the CLI has no bend editing).
#include "cli_test_support.hpp"

#include "fos/furniture/panel.hpp"
#include "fos/project/bend.hpp"
#include "fos/project/document.hpp"
#include "fos/project/file.hpp"

namespace fos::cli::test {
namespace {

class CliBend : public ::testing::Test {
protected:
    TempDir dir;
    std::string project = dir.file("bent.fosp");
    void SetUp() override {
        ASSERT_EQ(newBaseCabinet(project).code, kExitOk);
        auto loaded = project::loadProject(u8path(project));
        ASSERT_TRUE(loaded.ok());
        project::Document doc(loaded.value().project);
        project::Item item{project::PanelItem{
            domain::AssemblyId("door"), geometry::Transform::translation({0, -400, 0}),
            furniture::makePanel(domain::PartId("door/panel"), "Radius door",
                                 domain::MaterialId(project::defaults::kParticleboard18))}};
        ASSERT_TRUE(doc.execute(project::commands::addItem(item)).ok());
        domain::PartBend b;
        b.radius = 300;
        b.angle = 90;
        b.straightBefore = 100;
        ASSERT_TRUE(doc.execute(project::commands::setPanelBend("door", b, 50.0)).ok());
        ASSERT_TRUE(project::saveProject(u8path(project), doc.project()).ok());
    }
};

TEST_F(CliBend, CutListShowsTheBendAndTheFlatBlank) {
    const auto r = fos({"report", project, "--type", "cutlist"});
    ASSERT_EQ(r.code, kExitOk) << r.err << r.out;
    EXPECT_TRUE(contains(r.out, "Bend"));
    EXPECT_TRUE(contains(r.out, "bent R300 inner, 90\xC2\xB0, inside face A, straights 100 / 50, developed on neutral"));
    EXPECT_TRUE(contains(r.out, "635.4"));
}

TEST_F(CliBend, CutIsTheFlatBlankWithANote) {
    const std::string out = dir.file("cut");
    const auto r = fos({"cut", project, "--out-dir", out});
    ASSERT_EQ(r.code, kExitOk) << r.err << r.out;
    EXPECT_TRUE(contains(r.out, "cutting.adapter.bent"));
    EXPECT_TRUE(contains(r.out, "1 bent part(s) are cut as flat blanks"));
}

TEST_F(CliBend, CamWarnsThatBendingIsManual) {
    const std::string nc = dir.file("door.nc");
    const auto r = fos({"cam", project, "door/panel", "--face", "A", "--out", nc});
    // A plain panel has nothing to machine; the bend warning is still reported before that.
    EXPECT_TRUE(contains(r.out, "cam.part.bent_manual")) << r.out << r.err;
}

TEST_F(CliBend, ObjExportHasTheBentBody) {
    const std::string obj = dir.file("model.obj");
    const auto r = fos({"export-obj", project, obj});
    ASSERT_EQ(r.code, kExitOk) << r.err << r.out;
    const std::string text = readFile(u8path(obj));
    EXPECT_TRUE(contains(text, "# Bent parts"));
    EXPECT_TRUE(contains(text, "bent R 300 inner, 90 deg"));
}

} // namespace
} // namespace fos::cli::test
