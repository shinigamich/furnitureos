// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Free profile items of a project (ADR-0010): generation of the one-profile assembly, the
/// "length" parameter and the undoable profile commands (section library, profile definition,
/// profile cutting settings).
#include "fos/core/result.hpp"
#include "fos/domain/model.hpp"
#include "fos/project/commands.hpp"
#include "fos/project/project.hpp"

#include <optional>
#include <string>

namespace fos::project {

/// Parameter name of a profile item accepted by commands::setParameter ("length").
inline constexpr const char* kProfileLengthParameter = "length";

/// Sets the long-point length (> 0, the end cuts must still fit). Unknown names fail with NotFound.
core::Result<void> setProfileParameter(ProfileItem& item, const std::string& name, double value);

/// The domain profile part of the item (section outline copied from `libs`, identity placement
/// inside the item assembly). Fails when the section is not in the libraries or the part is invalid
/// (domain::validateProfilePart).
core::Result<domain::ProfilePart> profilePartOf(const ProfileItem& item, const furniture::Libraries& libs);

/// The assembly of a profile item: id / name / placement of the item, one profile part, no panels.
core::Result<domain::Assembly> generateProfileItem(const ProfileItem& item, const furniture::Libraries& libs);

namespace commands {

/// Replaces the definition of a profile item (id must stay the same; part id non-empty). The new
/// definition is generated against the project libraries first; any error changes nothing.
/// mergeKey "profile:<item>" so dragging a length value merges into one undo step.
Command setProfile(std::string itemId, ProfileItem profile);
/// Adds a profile item; when `section` is given and the library has no section with that id yet,
/// the section is added in the same undo step (inserting a built-in section with its first use).
Command addProfileItem(ProfileItem item, std::optional<domain::ProfileSection> section = std::nullopt);
/// Adds the profile section, or replaces the section with the same id in place (validateProfileSection).
Command upsertProfileSection(domain::ProfileSection section);
/// Fails (naming the items) while any profile item still uses the section.
Command removeProfileSection(std::string sectionId);
/// Sets the saw settings of the linear cutting of profiles (production::checkProfileCuttingSettings),
/// or with nullopt removes them (back to defaults, key no longer written).
Command setProfileCuttingSettings(std::optional<production::ProfileCuttingSettings> settings);

} // namespace commands
} // namespace fos::project
