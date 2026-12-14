// SPDX-License-Identifier: AGPL-3.0-only
// Profile parts (ADR-0010) through `fos report --type profiles|profilesections` and `fos profile-cut`.
#include "cli_test_support.hpp"

#include "fos/domain/profile.hpp"
#include "fos/project/file.hpp"

namespace fos::cli::test {
namespace {

project::ProfileItem bar(const std::string& id, const std::string& name, double length, double mitre) {
    project::ProfileItem p;
    p.id = domain::AssemblyId(id);
    p.name = name;
    p.partId = domain::PartId(id + "/profile");
    p.section = domain::ProfileSectionId("prof.generic.bar40x20");
    p.length = length;
    p.startCut.angle = mitre;
    p.endCut.angle = mitre;
    return p;
}

/// Two 600 mm frame rails (45 degree mitres) and one 720 mm post of the generic 40 x 20 bar.
void writeFrame(const std::filesystem::path& file) {
    project::Metadata m;
    m.id = kTestUuid;
    m.name = "Frame";
    m.createdAt = m.modifiedAt = kTestDate;
    project::Project p = project::newProject(m);
    for (const auto& s : domain::builtinProfileSections())
        if (s.id.str() == "prof.generic.bar40x20") p.libraries.profileSections.push_back(s);
    p.items.push_back(project::Item{bar("top", "Rail", 600, 45), formats::Json::object()});
    p.items.push_back(project::Item{bar("bottom", "Rail", 600, 45), formats::Json::object()});
    p.items.push_back(project::Item{bar("post", "Post", 720, 0), formats::Json::object()});
    ASSERT_TRUE(project::saveProject(file, p).ok());
}

} // namespace

TEST(CliProfiles, ReportListsPiecesAndSections) {
    TempDir dir;
    const auto file = dir.file("frame.fosp");
    writeFrame(file);
    auto r = fos({"report", file, "--type", "profiles"});
    EXPECT_EQ(r.code, kExitOk) << r.out << r.err;
    EXPECT_TRUE(contains(r.out, "mitre 45 deg (width)")) << r.out;
    EXPECT_TRUE(contains(r.out, "520")) << r.out; // 600 - 2 x 40 short edge
    r = fos({"report", file, "--type", "profilesections", "--csv", dir.file("sections.csv")});
    EXPECT_EQ(r.code, kExitOk) << r.out << r.err;
    const std::string csv = readFile(dir.path / "sections.csv");
    // 600 + 600 + 720 = 1920 mm = 1.92 m.
    EXPECT_TRUE(contains(csv, "1.92")) << csv;
    EXPECT_TRUE(contains(csv, "Rectangle bar 40 x 20 (generic),Generic,,3,1.92,6000,1,,,price unknown")) << csv;
    EXPECT_EQ(fos({"report", file, "--type", "tubes"}).code, kExitUsageOrIo);
}

TEST(CliProfiles, ProfileCutPlansBarsAndWritesSvg) {
    TempDir dir;
    const auto file = dir.file("frame.fosp");
    writeFrame(file);
    auto r = fos({"profile-cut", file, "--svg-dir", dir.file("svg")});
    EXPECT_EQ(r.code, kExitOk) << r.out << r.err;
    EXPECT_TRUE(contains(r.out, "3 piece(s), bars of 6000 mm, kerf 3 mm")) << r.out;
    EXPECT_TRUE(contains(r.out, "bars needed: 1")) << r.out;
    // 6000 - (720 + 600 + 600) - 3 kerfs x 3 = 4071 mm offcut.
    EXPECT_TRUE(contains(r.out, "offcut 4071 mm")) << r.out;
    EXPECT_TRUE(contains(r.out, "validator (linear::validateLinearPlan): no findings")) << r.out;
    EXPECT_TRUE(contains(r.out, "Total: 1 bar(s)")) << r.out;
    EXPECT_TRUE(std::filesystem::exists(dir.path / "svg" / "profile-prof.generic.bar40x20.svg"));
    EXPECT_EQ(fos({"profile-cut"}).code, kExitUsageOrIo);
}

TEST(CliProfiles, ProjectWithoutProfilesHasNoPlan) {
    TempDir dir;
    const auto file = dir.file("kitchen.fosp");
    ASSERT_EQ(newBaseCabinet(file).code, kExitOk);
    auto r = fos({"profile-cut", file});
    EXPECT_EQ(r.code, kExitOk) << r.out << r.err;
    EXPECT_TRUE(contains(r.out, "no profile parts")) << r.out;
}

TEST(CliProfiles, SetOnAProfileIsRefusedNotACrash) {
    TempDir dir;
    const auto file = dir.file("frame.fosp");
    writeFrame(file);
    const auto r = fos({"set", file, "post", "width", "500"});
    EXPECT_EQ(r.code, kExitUsageOrIo) << r.out << r.err;
    EXPECT_TRUE(contains(r.err, "has no parameters")) << r.err;
}

} // namespace fos::cli::test
