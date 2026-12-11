// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/project/profile_item.hpp"

#include "fos/domain/profile.hpp"
#include "fos/project/components.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace fos::project {
namespace {

std::string number(double v) {
    char buf[64];
    const auto [ptr, ec] = std::to_chars(buf, buf + sizeof buf, v);
    return ec == std::errc() ? std::string(buf, ptr) : std::string("?");
}

core::Error noItem(const std::string& id) {
    return core::makeError(core::ErrorCode::NotFound, "The project has no furniture item \"" + id + "\".", id);
}

std::vector<std::string> allItemIds(const Project& p) {
    std::vector<std::string> ids;
    for (const auto& item : p.items) ids.push_back(item.id());
    return ids;
}

core::Result<void> checkPartIdFree(const Project& p, const std::string& itemId, const domain::PartId& partId) {
    if (partId.empty())
        return core::makeError(core::ErrorCode::InvalidArgument, "Profile item \"" + itemId + "\" needs a non-empty part id.",
                               itemId);
    for (const auto& other : p.items) {
        if (other.id() == itemId) continue;
        const domain::PartId* used = nullptr;
        if (const auto* pn = other.panel()) used = &pn->panel.id;
        else if (const auto* pr = other.profile()) used = &pr->partId;
        if (used != nullptr && *used == partId)
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "The part id \"" + partId.str() + "\" is already used by item \"" + other.id() + "\".",
                                   partId.str());
    }
    return {};
}

} // namespace

core::Result<void> setProfileParameter(ProfileItem& item, const std::string& name, double value) {
    if (name != kProfileLengthParameter)
        return core::makeError(core::ErrorCode::NotFound,
                               "Profile item \"" + item.id.str() + "\" has no parameter \"" + name +
                                   "\"; its only parameter is \"length\".",
                               name);
    if (!std::isfinite(value) || value <= 0.0)
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "The profile length must be greater than 0 mm (got " + number(value) + ").", name);
    item.length = value;
    return {};
}

core::Result<domain::ProfilePart> profilePartOf(const ProfileItem& item, const furniture::Libraries& libs) {
    const domain::ProfileSection* section = libs.findProfileSection(item.section);
    if (section == nullptr)
        return core::makeError(core::ErrorCode::NotFound,
                               "The profile section \"" + item.section.str() + "\" is not in the project libraries.",
                               item.section.str());
    domain::ProfilePart part;
    part.id = item.partId;
    part.name = item.name;
    part.section = item.section;
    part.outline = section->outline;
    part.length = item.length;
    part.startCut = item.startCut;
    part.endCut = item.endCut;
    if (auto ok = domain::validateProfilePart(part); !ok) return ok.error();
    return part;
}

core::Result<domain::Assembly> generateProfileItem(const ProfileItem& item, const furniture::Libraries& libs) {
    auto part = profilePartOf(item, libs);
    if (!part) return part.error();
    domain::Assembly a;
    a.id = item.id;
    a.name = item.name;
    a.placement = item.placement;
    a.profiles.push_back(std::move(part.value()));
    return a;
}

namespace commands {

Command setProfile(std::string itemId, ProfileItem profile) {
    Command c;
    c.label = {"Edit profile {0}", {profile.name}};
    c.mergeKey = "profile:" + itemId;
    c.apply = [itemId, profile](Project& p) -> core::Result<Affected> {
        Item* item = p.findItem(itemId);
        if (item == nullptr) return noItem(itemId);
        ProfileItem* target = item->profile();
        if (target == nullptr)
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "Item \"" + itemId + "\" is not a profile; this edit applies to profiles only.", itemId);
        if (profile.id.str() != itemId)
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "The id of profile item \"" + itemId + "\" cannot be changed by this edit.", itemId);
        if (!profile.placement.isRigid())
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "The placement of profile item \"" + itemId + "\" must be a rotation and a move.", itemId);
        if (auto ok = checkPartIdFree(p, itemId, profile.partId); !ok) return ok.error();
        if (auto gen = generateProfileItem(profile, p.libraries); !gen) return gen.error();
        *target = profile;
        Affected a;
        a.items = {itemId};
        return a;
    };
    return c;
}

Command addProfileItem(ProfileItem profile, std::optional<domain::ProfileSection> section) {
    Command c;
    c.label = {"Add profile {0}", {profile.name}};
    c.apply = [profile, section](Project& p) -> core::Result<Affected> {
        const std::string id = profile.id.str();
        if (id.empty()) return core::makeError(core::ErrorCode::InvalidArgument, "A profile item needs a non-empty id.");
        if (p.findItem(id) != nullptr)
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "The project already has a furniture item \"" + id + "\".", id);
        if (!profile.placement.isRigid())
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "The placement of profile item \"" + id + "\" must be a rotation and a move.", id);
        if (auto ok = checkPartIdFree(p, id, profile.partId); !ok) return ok.error();
        Affected a;
        if (section && p.libraries.findProfileSection(section->id) == nullptr) {
            if (section->id != profile.section)
                return core::makeError(core::ErrorCode::InvalidArgument,
                                       "The profile section \"" + section->id.str() + "\" is not the section of profile \"" +
                                           id + "\".",
                                       id);
            if (auto ok = domain::validateProfileSection(*section); !ok) return ok.error();
            p.libraries.profileSections.push_back(*section);
            a.libraries = true;
        }
        if (auto gen = generateProfileItem(profile, p.libraries); !gen) return gen.error();
        Item item;
        item.definition = profile;
        p.items.push_back(std::move(item));
        a.items = {id};
        return a;
    };
    return c;
}

Command upsertProfileSection(domain::ProfileSection section) {
    Command c;
    c.label = {"Edit profile section {0}", {section.name}};
    c.apply = [section](Project& p) -> core::Result<Affected> {
        if (auto ok = domain::validateProfileSection(section); !ok) return ok.error();
        auto& list = p.libraries.profileSections;
        const auto it = std::find_if(list.begin(), list.end(), [&](const auto& e) { return e.id == section.id; });
        if (it == list.end()) list.push_back(section);
        else *it = section;
        // A changed outline may make an existing mitre impossible; refuse instead of breaking items.
        for (const auto& item : p.items)
            if (const auto* pr = item.profile(); pr != nullptr && pr->section == section.id)
                if (auto gen = generateProfileItem(*pr, p.libraries); !gen)
                    return core::makeError(core::ErrorCode::ConstraintViolation,
                                           "Profile item \"" + item.id() + "\" would become invalid: " + gen.error().message,
                                           item.id());
        Affected a;
        a.items = allItemIds(p);
        a.libraries = true;
        return a;
    };
    return c;
}

Command removeProfileSection(std::string sectionId) {
    Command c;
    c.label = {"Remove profile section {0}", {sectionId}};
    c.apply = [sectionId](Project& p) -> core::Result<Affected> {
        auto& list = p.libraries.profileSections;
        const auto it = std::find_if(list.begin(), list.end(), [&](const auto& e) { return e.id.str() == sectionId; });
        if (it == list.end())
            return core::makeError(core::ErrorCode::NotFound, "The library has no profile section \"" + sectionId + "\".",
                                   sectionId);
        std::string users;
        for (const auto& item : p.items) {
            const auto refs = libraryReferences(item).profileSections;
            if (std::find(refs.begin(), refs.end(), sectionId) != refs.end())
                users += (users.empty() ? "\"" : ", \"") + item.id() + "\"";
        }
        if (!users.empty())
            return core::makeError(core::ErrorCode::ConstraintViolation,
                                   "The profile section \"" + sectionId + "\" cannot be removed because it is used by " +
                                       users + ".",
                                   sectionId);
        list.erase(it);
        Affected a;
        a.items = allItemIds(p);
        a.libraries = true;
        return a;
    };
    return c;
}

Command setProfileCuttingSettings(std::optional<production::ProfileCuttingSettings> settings) {
    Command c;
    c.label = {"Change profile cutting settings", {}};
    c.apply = [settings](Project& p) -> core::Result<Affected> {
        if (settings)
            if (auto ok = production::checkProfileCuttingSettings(*settings); !ok) return ok.error();
        p.cutting.profiles = settings;
        Affected a;
        a.settings = true;
        return a;
    };
    return c;
}

} // namespace commands
} // namespace fos::project
