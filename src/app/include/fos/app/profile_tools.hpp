// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// View-model of profile parts in the desktop application (ADR-0010): the section choices
/// (project library first, then the generic built-ins), the section form of the library editor
/// (parametric shapes, DXF import, validation), Edit > Add profile… and the Properties edits of
/// a profile item, and the rows of the profile cutting results. Every change is ONE project
/// command (one undo step); a built-in section is copied into the project library in the same
/// step as its first use.
#include "fos/app/library_editor.hpp"
#include "fos/domain/profile.hpp"
#include "fos/formats/dxf_import.hpp"
#include "fos/formats/profile_import.hpp"
#include "fos/geometry/aabb.hpp"
#include "fos/production/profile_cutting.hpp"
#include "fos/project/commands.hpp"
#include "fos/project/resolve.hpp"

#include <QCoreApplication>
#include <QString>
#include <QStringList>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace fos::app {

class Session;

// ------------------------------------------------------------------ sections

/// One entry of a section chooser: every section of the project library (library order), then
/// the generic built-ins whose id the library does not have (domain::builtinProfileSections()).
struct ProfileSectionChoice {
    std::string id;
    std::string name;
    bool inLibrary = false; ///< false = a built-in, copied into the library on first use.
};
std::vector<ProfileSectionChoice> profileSectionChoices(const project::Project& project);
/// The section `id` from the project library, else from the built-ins; nullopt when neither has it.
std::optional<domain::ProfileSection> profileSectionById(const project::Project& project, const std::string& id);

/// Parametric shapes of the section form (domain section builders).
enum class ProfileShapeKind { RectangleBar, RectangularTube, RoundTube, Angle, QuarterRound, Cornice };
/// Values of a parametric shape, mm. Meaning per kind (ProfileText::shapeValueLabels):
/// RectangleBar a = width, b = height; RectangularTube a = width, b = height, c = wall;
/// RoundTube a = diameter, c = wall (0 = solid bar); Angle a = leg along u, b = leg along v,
/// c = thickness; QuarterRound a = radius; Cornice a = projection, b = height, c = back thickness.
struct ProfileShapeInput {
    ProfileShapeKind kind = ProfileShapeKind::RectangleBar;
    double a = 40.0, b = 20.0, c = 2.0;
    bool operator==(const ProfileShapeInput&) const = default;
};
/// Which of a / b / c the kind uses.
std::vector<char> profileShapeValues(ProfileShapeKind kind);
/// The outline of a parametric shape (the domain builder's error names the bad value).
core::Result<domain::ProfileOutline> profileShapeOutline(const ProfileShapeInput& input);
/// Reads a DXF file and makes a section outline of its loops (formats::importProfileOutline:
/// the largest loop is the outline, loops inside it are holes). Unused loops are diagnostics.
core::Result<formats::ProfileOutlineImport> importProfileSectionDxf(const std::filesystem::path& path,
                                                                    const formats::DxfImportOptions& options = {});

/// New form: id "section<n>", name "New profile section" (translated), a 40 x 20 rectangle bar,
/// stock length and price 0 (unknown).
domain::ProfileSection newProfileSection(const project::Project& project);
/// Copy under "<id>-copy", "<id>-copy2", ... named "<name> (copy)"; the "origin" = "generic" mark
/// of a built-in is dropped (the copy is the user's own section).
domain::ProfileSection duplicateProfileSection(const project::Project& project, const domain::ProfileSection& source);
/// Translated problems of a section form (empty = valid): id (new entries), name, stock length
/// and price per metre finite and >= 0, the outline (domain::validateProfileSection).
QStringList validateProfileSectionForm(const project::Project& project, const domain::ProfileSection& section,
                                       bool isNew);
/// Validate, then commands::upsertProfileSection (refused when an item using it would break).
LibraryEditResult applyProfileSection(Session& session, const domain::ProfileSection& section, bool isNew);

// ------------------------------------------------------------------ items

/// Project axis a new profile runs along (its length axis). AlongX: section u along +Y, v along
/// +Z (a cornice or plinth along a cabinet front); AlongY: u along -X, v along +Z; AlongZ (a post
/// or leg): u along +X, v along +Y.
enum class ProfileRun { AlongX, AlongY, AlongZ };
/// Rotation (no translation) of a profile running along `run`.
geometry::Transform profileRunRotation(ProfileRun run);

struct AddProfileRequest {
    std::string name;      ///< Empty = "Profile", "Profile 2", ... (translated).
    std::string sectionId; ///< Library or built-in section.
    double length = 1000.0;
    domain::ProfileEndCut startCut, endCut;
    ProfileRun run = ProfileRun::AlongX;
    geometry::Vec3 position; ///< Minimum corner of the new profile's box in the project frame, mm.
};

struct AddProfilePlan {
    project::ProfileItem item; ///< Id nextItemId(project, "profile"), part id "<id>/profile".
    std::optional<domain::ProfileSection> addedSection; ///< The built-in copied into the library.
    geometry::Aabb box;        ///< The profile's box in the project frame.
    project::Command command;  ///< commands::addProfileItem: ONE undo step.
};
/// Checks the request (section known, length and end cuts valid) without changing the project.
core::Result<AddProfilePlan> planAddProfile(const project::Project& project, const AddProfileRequest& request);
/// Runs the plan and selects the new item; returns its id.
core::Result<std::string> applyAddProfile(Session& session, const AddProfileRequest& request);

/// commands::setProfile for an edited definition; when the new section is a built-in that the
/// library lacks, it is added in the same undo step (label "Edit profile {0}").
core::Result<project::Command> editProfileCommand(const project::Project& project, const std::string& itemId,
                                                  project::ProfileItem edited);

// ------------------------------------------------------------------ cutting

/// production::profileCuttingPlans over the resolved model with the project's profile saw settings.
core::Result<production::ProfileCuttingReport> projectProfileCutting(const project::Project& project,
                                                                     const project::Resolved& resolved);

/// One summary row per section of a profile cutting report.
struct ProfileCuttingRow {
    std::size_t planIndex = 0;
    std::string section;     ///< Section name.
    int pieces = 0;          ///< Piece instances.
    double stockLength = 0;  ///< mm, 0 = unknown.
    bool planned = false;
    int bars = 0;
    int lowerBound = 0;
    bool provenMinimal = false;
    double utilisationPct = 0;
    int unplaced = 0;
    int problems = 0;        ///< Error diagnostics of the plan (validator findings, missing section).
    double cost = 0;         ///< Sum of the bar costs; 0 = unpriced.
};
std::vector<ProfileCuttingRow> profileCuttingRows(const production::ProfileCuttingReport& report);

// ------------------------------------------------------------------ texts

class ProfileText {
    Q_DECLARE_TR_FUNCTIONS(ProfileText)
public:
    static QString shapeKind(ProfileShapeKind kind);
    static std::vector<std::pair<QString, ProfileShapeKind>> shapeKinds();
    /// Captions of a, b, c for the kind (empty = unused).
    static QStringList shapeValueLabels(ProfileShapeKind kind);
    static QString run(ProfileRun run);
    static std::vector<std::pair<QString, ProfileRun>> runs();
    static QString plane(domain::MitrePlane plane);
    /// "square" or "mitre 45° (width)".
    static QString endCut(const domain::ProfileEndCut& cut);
    /// "40 × 20 mm, area 800 mm², 1 hole".
    static QString sectionSummary(const domain::ProfileOutline& outline);
    static QString newSectionName();
    /// Translated captions of the profile bill tables (production::ProfileBillHeaders).
    static production::ProfileBillHeaders billHeaders();
    static QString defaultItemName();
};

} // namespace fos::app
