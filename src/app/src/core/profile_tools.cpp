// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/profile_tools.hpp"
#include "fos/app/engine_text.hpp"

#include "fos/app/edit_tools.hpp"
#include "fos/app/session.hpp"
#include "fos/app/templates.hpp"
#include "fos/core/units.hpp"
#include "fos/project/profile_item.hpp"

#include <algorithm>
#include <cmath>

namespace fos::app {
namespace {

core::Error invalid(const std::string& message) { return core::makeError(core::ErrorCode::InvalidArgument, message); }

QString num(double v) { return QString::number(v, 'g', 10); }
QString mm(double v) { return QString::fromStdString(core::formatLength(v)); }

std::vector<std::string> sectionIds(const project::Project& project) {
    std::vector<std::string> ids;
    for (const auto& s : project.libraries.profileSections) ids.push_back(s.id.str());
    return ids;
}

} // namespace

// ------------------------------------------------------------------ sections

std::vector<ProfileSectionChoice> profileSectionChoices(const project::Project& project) {
    std::vector<ProfileSectionChoice> out;
    for (const auto& s : project.libraries.profileSections) out.push_back({s.id.str(), s.name, true});
    for (const auto& s : domain::builtinProfileSections())
        if (project.libraries.findProfileSection(s.id) == nullptr) out.push_back({s.id.str(), s.name, false});
    return out;
}

std::optional<domain::ProfileSection> profileSectionById(const project::Project& project, const std::string& id) {
    if (const auto* s = project.libraries.findProfileSection(domain::ProfileSectionId(id))) return *s;
    for (auto& s : domain::builtinProfileSections())
        if (s.id.str() == id) return std::move(s);
    return std::nullopt;
}

std::vector<char> profileShapeValues(ProfileShapeKind kind) {
    switch (kind) {
    case ProfileShapeKind::RectangleBar: return {'a', 'b'};
    case ProfileShapeKind::RectangularTube: return {'a', 'b', 'c'};
    case ProfileShapeKind::RoundTube: return {'a', 'c'};
    case ProfileShapeKind::Angle: return {'a', 'b', 'c'};
    case ProfileShapeKind::QuarterRound: return {'a'};
    case ProfileShapeKind::Cornice: return {'a', 'b', 'c'};
    }
    return {};
}

core::Result<domain::ProfileOutline> profileShapeOutline(const ProfileShapeInput& in) {
    switch (in.kind) {
    case ProfileShapeKind::RectangleBar: return domain::rectangleBarOutline(in.a, in.b);
    case ProfileShapeKind::RectangularTube: return domain::rectangularTubeOutline(in.a, in.b, in.c);
    case ProfileShapeKind::RoundTube: return domain::roundTubeOutline(in.a, in.c);
    case ProfileShapeKind::Angle: return domain::angleOutline(in.a, in.b, in.c);
    case ProfileShapeKind::QuarterRound: return domain::quarterRoundOutline(in.a);
    case ProfileShapeKind::Cornice: return domain::coveCorniceOutline(in.a, in.b, in.c);
    }
    return invalid("Unknown section shape.");
}

core::Result<formats::ProfileOutlineImport> importProfileSectionDxf(const std::filesystem::path& path,
                                                                    const formats::DxfImportOptions& options) {
    auto dxf = formats::importDxfFile(path, options);
    if (!dxf) return dxf.error();
    std::vector<geometry::Contour> loops;
    loops.reserve(dxf.value().loops.size());
    for (const auto& loop : dxf.value().loops) loops.push_back(loop.contour);
    auto outline = formats::importProfileOutline(loops);
    if (!outline) return outline.error();
    core::Diagnostics all = dxf.value().diagnostics;
    all.insert(all.end(), outline.value().diagnostics.begin(), outline.value().diagnostics.end());
    outline.value().diagnostics = std::move(all);
    return outline;
}

domain::ProfileSection newProfileSection(const project::Project& project) {
    domain::ProfileSection s;
    s.id = domain::ProfileSectionId(uniqueLibraryId("section", sectionIds(project)));
    s.name = ProfileText::newSectionName().toStdString();
    s.outline = domain::rectangleBarOutline(40.0, 20.0).value();
    return s;
}

domain::ProfileSection duplicateProfileSection(const project::Project& project, const domain::ProfileSection& source) {
    domain::ProfileSection s = source;
    const auto taken = sectionIds(project);
    std::string id = source.id.str() + "-copy";
    for (int n = 2; std::find(taken.begin(), taken.end(), id) != taken.end(); ++n)
        id = source.id.str() + "-copy" + std::to_string(n);
    s.id = domain::ProfileSectionId(id);
    s.name = LibraryText::copyName(source.name).toStdString();
    s.custom.erase("origin");
    return s;
}

QStringList validateProfileSectionForm(const project::Project& project, const domain::ProfileSection& s, bool isNew) {
    QStringList out;
    if (isNew) {
        const QString q = QString::fromStdString(s.id.str());
        const auto taken = sectionIds(project);
        if (s.id.empty())
            out << LibraryText::tr("The id must not be empty.");
        else if (q.trimmed() != q)
            out << LibraryText::tr("The id \"%1\" must not start or end with a space.").arg(q);
        else if (std::find(taken.begin(), taken.end(), s.id.str()) != taken.end())
            out << LibraryText::tr("The id \"%1\" is already used in this library.").arg(q);
    }
    if (QString::fromStdString(s.name).trimmed().isEmpty()) out << LibraryText::tr("The name must not be empty.");
    if (!std::isfinite(s.stockLength) || s.stockLength < 0)
        out << ProfileText::tr("The stock length must be 0 (unknown) or more mm, got %1.").arg(num(s.stockLength));
    if (!std::isfinite(s.pricePerMetre) || s.pricePerMetre < 0)
        out << LibraryText::tr("%1 must be 0 or more, got %2.").arg(ProfileText::tr("Price per metre"),
                                                                    num(s.pricePerMetre));
    if (out.isEmpty())
        if (auto r = domain::validateProfileSection(s); !r) out << engineText(r.error().message);
    return out;
}

LibraryEditResult applyProfileSection(Session& session, const domain::ProfileSection& section, bool isNew) {
    if (auto problems = validateProfileSectionForm(session.project(), section, isNew); !problems.isEmpty())
        return problems;
    if (auto r = session.execute(project::commands::upsertProfileSection(section)); !r)
        return {engineText(r.error().message)};
    return {};
}

// ------------------------------------------------------------------ items

geometry::Transform profileRunRotation(ProfileRun run) {
    switch (run) {
    case ProfileRun::AlongX: return {};
    case ProfileRun::AlongY: return {{0, 1, 0}, {-1, 0, 0}, {0, 0, 1}, {}};
    case ProfileRun::AlongZ: return {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}, {}};
    }
    return {};
}

core::Result<AddProfilePlan> planAddProfile(const project::Project& project, const AddProfileRequest& request) {
    if (!std::isfinite(request.position.x) || !std::isfinite(request.position.y) || !std::isfinite(request.position.z))
        return invalid("The position must be finite numbers of mm.");
    auto section = profileSectionById(project, request.sectionId);
    if (!section)
        return core::makeError(core::ErrorCode::NotFound,
                               "The profile section \"" + request.sectionId + "\" is not in the project library or "
                               "among the built-in sections.",
                               request.sectionId);
    AddProfilePlan plan;
    const std::string id = nextItemId(project, "profile");
    project::ProfileItem& item = plan.item;
    item.id = domain::AssemblyId(id);
    item.name = request.name.empty() ? uniqueItemName(project, ProfileText::defaultItemName().toStdString())
                                     : request.name;
    item.partId = domain::PartId(id + "/profile");
    item.section = section->id;
    item.length = request.length;
    item.startCut = request.startCut;
    item.endCut = request.endCut;
    item.placement = profileRunRotation(request.run);
    furniture::Libraries libs = project.libraries;
    if (project.libraries.findProfileSection(section->id) == nullptr) {
        libs.profileSections.push_back(*section);
        plan.addedSection = *section;
    }
    auto assembly = project::generateProfileItem(item, libs);
    if (!assembly) return assembly.error();
    const geometry::Aabb rotated = assembly.value().bounds().transformed(item.placement);
    item.placement = geometry::Transform::translation(request.position - rotated.min) * item.placement;
    plan.box = assembly.value().bounds().transformed(item.placement);
    plan.command = project::commands::addProfileItem(item, plan.addedSection);
    return plan;
}

core::Result<std::string> applyAddProfile(Session& session, const AddProfileRequest& request) {
    auto plan = planAddProfile(session.project(), request);
    if (!plan) return plan.error();
    if (auto r = session.execute(plan.value().command); !r) return r.error();
    const std::string id = plan.value().item.id.str();
    session.selectItem(id);
    return id;
}

core::Result<project::Command> editProfileCommand(const project::Project& project, const std::string& itemId,
                                                  project::ProfileItem edited) {
    const project::Item* item = project.findItem(itemId);
    if (item == nullptr || item->profile() == nullptr)
        return core::makeError(core::ErrorCode::NotFound, "There is no profile item '" + itemId + "' in the project.",
                               itemId);
    if (project.libraries.findProfileSection(edited.section) != nullptr)
        return project::commands::setProfile(itemId, std::move(edited));
    auto builtin = profileSectionById(project, edited.section.str());
    if (!builtin)
        return core::makeError(core::ErrorCode::NotFound,
                               "The profile section \"" + edited.section.str() + "\" is not in the project libraries.",
                               edited.section.str());
    return groupCommands({"Edit profile {0}", {itemId}},
                         {project::commands::upsertProfileSection(std::move(*builtin)),
                          project::commands::setProfile(itemId, std::move(edited))});
}

// ------------------------------------------------------------------ cutting

core::Result<production::ProfileCuttingReport> projectProfileCutting(const project::Project& project,
                                                                     const project::Resolved& resolved) {
    return production::profileCuttingPlans(resolved.model, project.cutting.profileSettings());
}

std::vector<ProfileCuttingRow> profileCuttingRows(const production::ProfileCuttingReport& report) {
    std::vector<ProfileCuttingRow> rows;
    for (std::size_t i = 0; i < report.plans.size(); ++i) {
        const auto& p = report.plans[i];
        ProfileCuttingRow row;
        row.planIndex = i;
        row.section = p.name;
        for (const auto& piece : p.job.pieces) row.pieces += piece.quantity;
        row.stockLength = p.stockLength;
        row.planned = p.planned;
        for (const auto& d : p.diagnostics)
            if (d.severity == core::Severity::Error) ++row.problems;
        if (p.planned) {
            row.bars = static_cast<int>(p.result.bars.size());
            row.lowerBound = p.result.barCountLowerBound;
            row.provenMinimal = p.result.isBarCountProvenMinimal;
            row.utilisationPct = p.result.utilisation * 100.0;
            row.unplaced = static_cast<int>(p.result.unplaced.size());
            row.cost = p.result.totalCost;
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

// ------------------------------------------------------------------ texts

QString ProfileText::shapeKind(ProfileShapeKind kind) {
    switch (kind) {
    case ProfileShapeKind::RectangleBar: return tr("Rectangle bar");
    case ProfileShapeKind::RectangularTube: return tr("Rectangular tube");
    case ProfileShapeKind::RoundTube: return tr("Round tube or bar");
    case ProfileShapeKind::Angle: return tr("L angle");
    case ProfileShapeKind::QuarterRound: return tr("Quarter round");
    case ProfileShapeKind::Cornice: return tr("Cove cornice");
    }
    return {};
}

std::vector<std::pair<QString, ProfileShapeKind>> ProfileText::shapeKinds() {
    std::vector<std::pair<QString, ProfileShapeKind>> out;
    for (auto k : {ProfileShapeKind::RectangleBar, ProfileShapeKind::RectangularTube, ProfileShapeKind::RoundTube,
                   ProfileShapeKind::Angle, ProfileShapeKind::QuarterRound, ProfileShapeKind::Cornice})
        out.emplace_back(shapeKind(k), k);
    return out;
}

QStringList ProfileText::shapeValueLabels(ProfileShapeKind kind) {
    switch (kind) {
    case ProfileShapeKind::RectangleBar: return {tr("Width:"), tr("Height:"), {}};
    case ProfileShapeKind::RectangularTube: return {tr("Width:"), tr("Height:"), tr("Wall:")};
    case ProfileShapeKind::RoundTube: return {tr("Diameter:"), {}, tr("Wall (0 = solid):")};
    case ProfileShapeKind::Angle: return {tr("Leg (width):"), tr("Leg (height):"), tr("Thickness:")};
    case ProfileShapeKind::QuarterRound: return {tr("Radius:"), {}, {}};
    case ProfileShapeKind::Cornice: return {tr("Projection:"), tr("Height:"), tr("Back thickness:")};
    }
    return {{}, {}, {}};
}

QString ProfileText::run(ProfileRun r) {
    switch (r) {
    case ProfileRun::AlongX: return tr("Along X (left to right)");
    case ProfileRun::AlongY: return tr("Along Y (front to back)");
    case ProfileRun::AlongZ: return tr("Along Z (upright)");
    }
    return {};
}

std::vector<std::pair<QString, ProfileRun>> ProfileText::runs() {
    return {{run(ProfileRun::AlongX), ProfileRun::AlongX},
            {run(ProfileRun::AlongY), ProfileRun::AlongY},
            {run(ProfileRun::AlongZ), ProfileRun::AlongZ}};
}

QString ProfileText::plane(domain::MitrePlane p) {
    return p == domain::MitrePlane::Width ? tr("across the width") : tr("across the height");
}

QString ProfileText::endCut(const domain::ProfileEndCut& cut) {
    if (cut.isSquare()) return tr("square");
    return cut.plane == domain::MitrePlane::Width ? tr("mitre %1° (width)").arg(num(cut.angle))
                                                  : tr("mitre %1° (height)").arg(num(cut.angle));
}

QString ProfileText::sectionSummary(const domain::ProfileOutline& outline) {
    const auto box = domain::sectionBounds(outline);
    QString text = tr("%1 × %2 mm, area %3 mm²")
                       .arg(mm(box.max.x - box.min.x), mm(box.max.y - box.min.y),
                            QString::number(domain::sectionArea(outline), 'f', 1));
    if (!outline.holes.empty())
        text += tr(", %n hole(s)", nullptr, static_cast<int>(outline.holes.size()));
    return text;
}

production::ProfileBillHeaders ProfileText::billHeaders() {
    production::ProfileBillHeaders h;
    const auto s = [](const QString& text) { return text.toStdString(); };
    h.section = s(tr("Section"));
    h.material = s(tr("Material"));
    h.finish = s(tr("Finish"));
    h.length = s(tr("Length"));
    h.shortLength = s(tr("Short length"));
    h.startCut = s(tr("Start cut"));
    h.endCut = s(tr("End cut"));
    h.quantity = s(tr("Qty"));
    h.totalLength = s(tr("Total length (m)"));
    h.names = s(tr("Names"));
    h.partIds = s(tr("Part IDs"));
    h.pieces = s(tr("Pieces"));
    h.stockLength = s(tr("Stock length"));
    h.bars = s(tr("Bars (lower bound)"));
    h.pricePerMetre = s(tr("Price per m"));
    h.cost = s(tr("Cost"));
    h.note = s(tr("Note"));
    h.square = s(tr("square"));
    h.mitreWidth = s(tr("mitre {0} deg (width)"));
    h.mitreHeight = s(tr("mitre {0} deg (height)"));
    h.missing = s(tr("MISSING"));
    h.priceUnknown = s(tr("price unknown"));
    h.stockUnknown = s(tr("stock length unknown"));
    return h;
}

QString ProfileText::newSectionName() { return tr("New profile section"); }
QString ProfileText::defaultItemName() { return tr("Profile"); }

} // namespace fos::app
