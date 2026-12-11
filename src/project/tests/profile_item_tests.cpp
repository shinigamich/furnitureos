// SPDX-License-Identifier: AGPL-3.0-only
// Free profile items (ADR-0010) in the .fosp payload, resolution, commands and components.
#include "test_support.hpp"

#include "fos/domain/profile.hpp"
#include "fos/project/codec.hpp"
#include "fos/project/components.hpp"
#include "fos/project/profile_item.hpp"

namespace fos::project::test {
namespace {

const char* kSavedAt = "2026-12-10T12:00:00Z";
const char* kBar = "prof.generic.bar40x20";

domain::ProfileSection builtin(const std::string& id) {
    for (const auto& s : domain::builtinProfileSections())
        if (s.id.str() == id) return s;
    ADD_FAILURE() << "no built-in section " << id;
    return {};
}

/// A 500 mm rail of the 40 x 20 bar, mitred 45 degrees at both ends (picture-frame rail).
ProfileItem rail(const std::string& id = "rail") {
    ProfileItem p;
    p.id = domain::AssemblyId(id);
    p.name = "Frame rail";
    p.partId = domain::PartId(id + "/profile");
    p.section = domain::ProfileSectionId(kBar);
    p.length = 500;
    p.startCut.angle = 45;
    p.endCut.angle = 45;
    p.placement = geometry::Transform::translation({100, 0, 720});
    return p;
}

Project projectWithRail() {
    Project p = newProject(meta());
    p.libraries.profileSections.push_back(builtin(kBar));
    p.items.push_back(Item{rail(), formats::Json::object()});
    return p;
}

std::string state(const Document& d) { return projectToJson(d.project()).dump(); }

const domain::ProfilePart* findProfile(const Resolved& r, const std::string& id) {
    for (const auto& a : r.model.assemblies)
        if (const auto* p = a.findProfile(domain::PartId(id))) return p;
    return nullptr;
}

} // namespace

TEST(ProjectProfile, SaveReloadRoundTripIsLossless) {
    Project p = projectWithRail();
    p.items[0].profile()->endCut.plane = domain::MitrePlane::Height;
    p.items[0].profile()->endCut.angle = -30;
    auto text = serializeProject(p, kSavedAt);
    ASSERT_TRUE(text.ok()) << text.error().message;
    EXPECT_NE(text.value().find("\"profileSections\""), std::string::npos);
    EXPECT_NE(text.value().find("\"type\": \"profile\""), std::string::npos);
    auto loaded = parseProject(text.value());
    ASSERT_TRUE(loaded.ok()) << loaded.error().message;
    EXPECT_FALSE(core::hasErrors(loaded.value().diagnostics));
    ASSERT_NE(loaded.value().project.items[0].profile(), nullptr);
    EXPECT_EQ(*loaded.value().project.items[0].profile(), *p.items[0].profile());
    ASSERT_EQ(loaded.value().project.libraries.profileSections.size(), 1u);
    EXPECT_EQ(formats::toJson(loaded.value().project.libraries.profileSections[0]),
              formats::toJson(p.libraries.profileSections[0]));
    EXPECT_EQ(serializeProject(loaded.value().project, kSavedAt).value(), text.value());
}

TEST(ProjectProfile, ProjectsWithoutProfilesWriteNoProfileKeys) {
    Project p = newProject(meta());
    p.items.push_back(baseCabinetItem());
    auto text = serializeProject(p, kSavedAt);
    ASSERT_TRUE(text.ok());
    EXPECT_EQ(text.value().find("profileSections"), std::string::npos);
    EXPECT_EQ(text.value().find("\"profiles\""), std::string::npos);
    EXPECT_EQ(text.value().find("\"profile\""), std::string::npos);
    // Loading and saving again changes nothing.
    auto loaded = parseProject(text.value());
    ASSERT_TRUE(loaded.ok());
    EXPECT_EQ(serializeProject(loaded.value().project, kSavedAt).value(), text.value());
}

TEST(ProjectProfile, ResolvesToOneProfilePartWithTheSectionOutline) {
    const Resolved r = resolved(projectWithRail());
    EXPECT_FALSE(core::hasErrors(r.diagnostics));
    ASSERT_EQ(r.model.assemblies.size(), 1u);
    const domain::Assembly& a = r.model.assemblies[0];
    EXPECT_EQ(a.id.str(), "rail");
    EXPECT_TRUE(a.parts.empty());
    ASSERT_EQ(a.profiles.size(), 1u);
    const domain::ProfilePart* part = findProfile(r, "rail/profile");
    ASSERT_NE(part, nullptr);
    EXPECT_EQ(part->outline, builtin(kBar).outline);
    EXPECT_DOUBLE_EQ(part->length, 500.0);
    // 40 mm wide bar, 45 degree mitres: each end sets back by 40 mm -> 420 short edge.
    EXPECT_NEAR(domain::profileShortLength(*part), 420.0, 1e-9);
    // Model carries the sections; assembly-frame bounds = 500 x 40 x 20, placed by the item.
    EXPECT_EQ(r.model.profileSections.size(), 1u);
    const auto b = a.bounds();
    EXPECT_NEAR(b.min.x, 0, 1e-9);
    EXPECT_NEAR(b.max.x, 500, 1e-9);
    EXPECT_NEAR(b.max.y, 40, 1e-9);
    EXPECT_NEAR(b.max.z, 20, 1e-9);
    EXPECT_NEAR(a.placement.origin.x, 100, 1e-9);
    EXPECT_NEAR(a.placement.origin.z, 720, 1e-9);
}

TEST(ProjectProfile, MissingSectionFailsGenerationWithItsId) {
    Project p = projectWithRail();
    p.libraries.profileSections.clear();
    const Resolved r = resolved(p);
    ASSERT_TRUE(core::hasErrors(r.diagnostics));
    bool found = false;
    for (const auto& d : r.diagnostics)
        if (d.code == "project.item.generation_failed" && d.message.find(kBar) != std::string::npos) found = true;
    EXPECT_TRUE(found);
}

TEST(ProjectProfile, DuplicatePartIdWithAPanelIsReported) {
    Project p = projectWithRail();
    ProfileItem second = rail("rail2");
    second.partId = domain::PartId("rail/profile");
    p.items.push_back(Item{second, formats::Json::object()});
    const Resolved r = resolved(p);
    bool found = false;
    for (const auto& d : r.diagnostics) found = found || d.code == "project.part.duplicate_id";
    EXPECT_TRUE(found);
}

TEST(ProjectProfile, BadProfileItemsInFilesAreRefusedWithLocation) {
    const formats::Json good = projectToJson(projectWithRail());
    formats::Json steep = good;
    steep["items"][0]["startCut"]["angle"] = 85;
    auto r = projectFromJson(steep);
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.error().message.find("/items/0/startCut/angle"), std::string::npos) << r.error().message;
    EXPECT_NE(r.error().message.find("-80 to 80"), std::string::npos) << r.error().message;

    formats::Json noLength = good;
    noLength["items"][0]["length"] = 0;
    r = projectFromJson(noLength);
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.error().message.find("/items/0/length"), std::string::npos) << r.error().message;

    formats::Json noSection = good;
    noSection["items"][0].erase("section");
    r = projectFromJson(noSection);
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.error().message.find("section"), std::string::npos) << r.error().message;

    formats::Json unknownType = good;
    unknownType["items"][0]["type"] = "tube";
    r = projectFromJson(unknownType);
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.error().message.find("\"profile\""), std::string::npos) << r.error().message;

    formats::Json twice = good;
    twice["libraries"]["profileSections"].push_back(twice["libraries"]["profileSections"][0]);
    r = projectFromJson(twice);
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.error().message.find("profileSections"), std::string::npos) << r.error().message;
}

TEST(ProjectProfile, AddWithBuiltinSectionIsOneUndoStep) {
    Document doc(newProject(meta()));
    const std::string before = state(doc);
    ASSERT_TRUE(doc.execute(commands::addProfileItem(rail(), builtin(kBar))).ok());
    ASSERT_EQ(doc.project().libraries.profileSections.size(), 1u);
    ASSERT_EQ(doc.project().items.size(), 1u);
    EXPECT_TRUE(doc.project().items[0].isProfile());
    // A second item of the same section does not add the section again.
    ASSERT_TRUE(doc.execute(commands::addProfileItem(rail("rail2"), builtin(kBar))).ok());
    EXPECT_EQ(doc.project().libraries.profileSections.size(), 1u);
    ASSERT_TRUE(doc.undo().ok());
    ASSERT_TRUE(doc.undo().ok());
    EXPECT_EQ(state(doc), before);
    // Without the section the item cannot be generated: refused, nothing changes.
    auto r = doc.execute(commands::addProfileItem(rail()));
    EXPECT_FALSE(r.ok());
    EXPECT_EQ(state(doc), before);
}

TEST(ProjectProfile, LengthParameterChecksTheEndCuts) {
    Document doc(projectWithRail());
    ASSERT_TRUE(doc.execute(commands::setParameter("rail", "length", 81)).ok());
    EXPECT_DOUBLE_EQ(doc.project().items[0].profile()->length, 81.0);
    const std::string before = state(doc);
    // 60 mm with two 45 degree mitres on a 40 mm bar: the mitres would cross (60 - 2 x 40 < 0).
    auto crossed = doc.execute(commands::setParameter("rail", "length", 60));
    ASSERT_FALSE(crossed.ok());
    EXPECT_NE(crossed.error().message.find("mitres meet"), std::string::npos) << crossed.error().message;
    EXPECT_FALSE(doc.execute(commands::setParameter("rail", "length", -5)).ok());
    EXPECT_FALSE(doc.execute(commands::setParameter("rail", "width", 30)).ok());
    EXPECT_FALSE(doc.execute(commands::setParameterExpression("rail", "length", "500")).ok());
    EXPECT_EQ(state(doc), before);
}

TEST(ProjectProfile, SetProfileEditsAndUndoes) {
    Document doc(projectWithRail());
    const std::string before = state(doc);
    ProfileItem edited = rail();
    edited.startCut = {};
    edited.endCut = {};
    edited.length = 1200;
    ASSERT_TRUE(doc.execute(commands::setProfile("rail", edited)).ok());
    EXPECT_EQ(*doc.project().items[0].profile(), edited);
    ASSERT_TRUE(doc.undo().ok());
    EXPECT_EQ(state(doc), before);
    ProfileItem renamedId = edited;
    renamedId.id = domain::AssemblyId("other");
    EXPECT_FALSE(doc.execute(commands::setProfile("rail", renamedId)).ok());
    EXPECT_FALSE(doc.execute(commands::setProfile("missing", edited)).ok());
    Project withCabinet = projectWithRail();
    withCabinet.items.push_back(baseCabinetItem());
    Document doc2(withCabinet);
    EXPECT_FALSE(doc2.execute(commands::setProfile("cab1", edited)).ok());
}

TEST(ProjectProfile, SectionsInUseCannotBeRemovedOrBroken) {
    Document doc(projectWithRail());
    auto used = doc.execute(commands::removeProfileSection(kBar));
    ASSERT_FALSE(used.ok());
    EXPECT_NE(used.error().message.find("\"rail\""), std::string::npos) << used.error().message;
    // Making the bar 30 mm deep keeps the rail valid; it now generates with the new outline.
    domain::ProfileSection wider = builtin(kBar);
    wider.outline = domain::rectangleBarOutline(40, 30).value();
    ASSERT_TRUE(doc.execute(commands::upsertProfileSection(wider)).ok());
    const Resolved r = resolved(doc.project());
    ASSERT_NE(findProfile(r, "rail/profile"), nullptr);
    EXPECT_EQ(findProfile(r, "rail/profile")->outline, wider.outline);
    // A 300 mm wide section would make the 45 degree mitres of the 500 mm rail cross: refused.
    domain::ProfileSection huge = builtin(kBar);
    huge.outline = domain::rectangleBarOutline(300, 20).value();
    EXPECT_FALSE(doc.execute(commands::upsertProfileSection(huge)).ok());
    // After the rail is gone, the section can be removed.
    ASSERT_TRUE(doc.execute(commands::removeItem("rail")).ok());
    ASSERT_TRUE(doc.execute(commands::removeProfileSection(kBar)).ok());
    EXPECT_TRUE(doc.project().libraries.profileSections.empty());
}

TEST(ProjectProfile, MoveDuplicateAndRenameWork) {
    Document doc(projectWithRail());
    ASSERT_TRUE(doc.execute(commands::setPlacement("rail", geometry::Transform::translation({0, 0, 0}))).ok());
    ASSERT_TRUE(doc.execute(commands::renameItem("rail", "Top rail")).ok());
    EXPECT_EQ(doc.project().items[0].name(), "Top rail");
    ASSERT_TRUE(doc.execute(commands::duplicateItem("rail", "rail2", "Bottom rail",
                                                    geometry::Transform::translation({0, 0, 100})))
                    .ok());
    ASSERT_EQ(doc.project().items.size(), 2u);
    const ProfileItem* copy = doc.project().items[1].profile();
    ASSERT_NE(copy, nullptr);
    EXPECT_EQ(copy->partId.str(), "rail2/profile");
    EXPECT_EQ(copy->name, "Bottom rail");
    const Resolved r = resolved(doc.project());
    EXPECT_FALSE(core::hasErrors(r.diagnostics));
    EXPECT_NE(findProfile(r, "rail2/profile"), nullptr);
}

TEST(ProjectProfile, CuttingSettingsAreStoredOnlyWhenSet) {
    Document doc(projectWithRail());
    production::ProfileCuttingSettings s;
    s.defaults.kerf = 2.5;
    production::ProfileSawSettings alu;
    alu.kerf = 3.2;
    alu.trimStart = 10;
    alu.trimEnd = 5;
    alu.minReusableOffcut = 300;
    s.sections[kBar] = alu;
    ASSERT_TRUE(doc.execute(commands::setProfileCuttingSettings(s)).ok());
    auto text = serializeProject(doc.project(), kSavedAt);
    ASSERT_TRUE(text.ok());
    EXPECT_NE(text.value().find("\"minReusableOffcut\": 300"), std::string::npos);
    auto loaded = parseProject(text.value());
    ASSERT_TRUE(loaded.ok()) << loaded.error().message;
    ASSERT_TRUE(loaded.value().project.cutting.profiles.has_value());
    EXPECT_EQ(*loaded.value().project.cutting.profiles, s);
    production::ProfileCuttingSettings bad;
    bad.defaults.kerf = -1;
    EXPECT_FALSE(doc.execute(commands::setProfileCuttingSettings(bad)).ok());
    ASSERT_TRUE(doc.execute(commands::setProfileCuttingSettings(std::nullopt)).ok());
    EXPECT_EQ(serializeProject(doc.project(), kSavedAt).value().find("\"profiles\""), std::string::npos);
}

TEST(ProjectProfile, ComponentsEmbedAndRestoreTheSection) {
    const Project source = projectWithRail();
    formats::ComponentMeta m;
    m.name = "Frame rail";
    auto comp = makeComponent(source, "rail", m);
    ASSERT_TRUE(comp.ok()) << comp.error().message;
    ASSERT_EQ(comp.value().library.profileSections.size(), 1u);
    EXPECT_EQ(comp.value().library.profileSections[0].id.str(), kBar);
    // Preview size = bounding box: 500 long (x), 40 deep (y), 20 high (z).
    EXPECT_NEAR(comp.value().meta.previewSize.width, 500, 1e-9);
    EXPECT_NEAR(comp.value().meta.previewSize.depth, 40, 1e-9);
    EXPECT_NEAR(comp.value().meta.previewSize.height, 20, 1e-9);
    // Through the file record and back.
    auto back = componentFromRecord(toRecord(comp.value()), "/components/0");
    ASSERT_TRUE(back.ok()) << back.error().message;
    // Inserted into an empty project, the section comes along.
    Document doc(newProject(meta()));
    ASSERT_TRUE(doc.execute(insertComponent(back.value(), "rail9", geometry::Transform::identity(),
                                            formats::ConflictPolicy::RenameWithNewId))
                    .ok());
    ASSERT_EQ(doc.project().libraries.profileSections.size(), 1u);
    const ProfileItem* inserted = doc.project().items[0].profile();
    ASSERT_NE(inserted, nullptr);
    EXPECT_EQ(inserted->partId.str(), "rail9/profile");
    EXPECT_EQ(inserted->section.str(), kBar);
    // A record without the section is refused.
    auto record = toRecord(comp.value());
    record.library.profileSections.clear();
    auto missing = componentFromRecord(record, "/components/0");
    ASSERT_FALSE(missing.ok());
    EXPECT_NE(missing.error().message.find("profile section"), std::string::npos) << missing.error().message;
}

TEST(ProjectProfile, LibraryReferencesNameTheSection) {
    const Project p = projectWithRail();
    const LibraryRefs refs = libraryReferences(p.items[0]);
    EXPECT_TRUE(refs.materials.empty());
    ASSERT_EQ(refs.profileSections.size(), 1u);
    EXPECT_EQ(refs.profileSections[0], kBar);
    Item copy = p.items[0];
    LibraryRemap remap;
    remap.profileSections[kBar] = "prof.copy";
    remapLibraryReferences(copy, remap);
    EXPECT_EQ(copy.profile()->section.str(), "prof.copy");
}

} // namespace fos::project::test

namespace fos::project::test {

TEST(ProjectProfile, AssemblyDrawingShowsTheProfile) {
    const Project p = projectWithRail();
    const Resolved r = resolved(p);
    auto drawing = assemblyDrawing(p, r, "rail");
    ASSERT_TRUE(drawing.ok()) << drawing.error().message;
    bool noted = false;
    for (const auto& d : drawing.value().diagnostics) noted = noted || d.code == "drawings.profile.approximate";
    EXPECT_TRUE(noted);
}

TEST(ProjectProfile, ProductionReportsCarryTheProfileBill) {
    const Project p = projectWithRail();
    const auto reports = productionReports(resolved(p), productionOptions(p));
    EXPECT_EQ(reports.profiles.totalPieces, 1);
    EXPECT_NEAR(reports.profiles.totalLengthM, 0.5, 1e-12);
    ASSERT_EQ(reports.profiles.pieces.size(), 1u);
    EXPECT_NEAR(reports.profiles.pieces[0].shortLength, 420, 1e-9);
}

} // namespace fos::project::test
