// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/production/profiles.hpp"

#include "collect.hpp"
#include "fos/core/units.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <tuple>

namespace fos::production {
namespace {

using core::formatLength;

struct SectionInfo {
    const domain::ProfileSection* section = nullptr;
    std::size_t order = 0; ///< Library position, or library size + rank among missing ids.
};

std::string replaceArg(std::string text, const std::string& value) {
    const auto at = text.find("{0}");
    if (at != std::string::npos) text.replace(at, 3, value);
    return text;
}

bool sameCut(const domain::ProfileEndCut& a, const domain::ProfileEndCut& b) {
    return a.angle == b.angle && (a.angle == 0.0 || a.plane == b.plane);
}

} // namespace

ProfileBill profileBill(const domain::Model& model, const Scope& scope) {
    ProfileBill bill;
    detail::Collected c = detail::collect(model, scope);
    bill.diagnostics = std::move(c.diagnostics);

    // Every valid profile part in scope, model order.
    struct Ref {
        const domain::ProfilePart* part;
        double shortLength;
    };
    std::vector<Ref> refs;
    std::set<std::string> missingIds;
    for (const domain::Assembly* a : c.assemblies)
        for (const auto& p : a->profiles) {
            if (auto ok = domain::validateProfilePart(p); !ok) {
                bill.diagnostics.push_back({core::Severity::Error, "production.profile.invalid",
                                            ok.error().message + " It is left out of the profile bill.", p.id.str()});
                continue;
            }
            if (model.findProfileSection(p.section) == nullptr && missingIds.insert(p.section.str()).second)
                bill.diagnostics.push_back({core::Severity::Error, "production.profile.missing_section",
                                            "Profile \"" + p.name + "\" (" + p.id.str() + ") uses the section \"" +
                                                p.section.str() + "\", which is not in the profile library.",
                                            p.id.str()});
            refs.push_back({&p, domain::profileShortLength(p)});
        }

    auto orderOf = [&](const domain::ProfileSectionId& id) -> std::size_t {
        for (std::size_t i = 0; i < model.profileSections.size(); ++i)
            if (model.profileSections[i].id == id) return i;
        return model.profileSections.size() +
               static_cast<std::size_t>(std::distance(missingIds.begin(), missingIds.find(id.str())));
    };

    // Group identical pieces.
    for (const Ref& r : refs) {
        const domain::ProfilePart& p = *r.part;
        auto it = std::find_if(bill.pieces.begin(), bill.pieces.end(), [&](const ProfilePieceRow& row) {
            return row.sectionId == p.section && row.length == p.length && sameCut(row.startCut, p.startCut) &&
                   sameCut(row.endCut, p.endCut);
        });
        if (it == bill.pieces.end()) {
            ProfilePieceRow row;
            row.sectionId = p.section;
            const domain::ProfileSection* s = model.findProfileSection(p.section);
            row.missing = s == nullptr;
            row.sectionName = s ? s->name : p.section.str();
            if (s) {
                row.material = s->material;
                row.finish = s->finish;
            }
            row.length = p.length;
            row.shortLength = r.shortLength;
            row.startCut = p.startCut;
            row.endCut = p.endCut;
            bill.pieces.push_back(std::move(row));
            it = std::prev(bill.pieces.end());
        }
        ++it->quantity;
        if (std::find(it->names.begin(), it->names.end(), p.name) == it->names.end()) it->names.push_back(p.name);
        it->partIds.push_back(p.id.str());
    }
    for (auto& row : bill.pieces) row.totalLengthM = row.quantity * row.length / 1000.0;
    std::stable_sort(bill.pieces.begin(), bill.pieces.end(), [&](const ProfilePieceRow& a, const ProfilePieceRow& b) {
        const std::size_t oa = orderOf(a.sectionId), ob = orderOf(b.sectionId);
        if (oa != ob) return oa < ob;
        return a.length > b.length;
    });

    // Section totals.
    for (const auto& row : bill.pieces) {
        auto it = std::find_if(bill.sections.begin(), bill.sections.end(),
                               [&](const ProfileSectionRow& s) { return s.sectionId == row.sectionId; });
        if (it == bill.sections.end()) {
            ProfileSectionRow s;
            s.sectionId = row.sectionId;
            s.name = row.sectionName;
            s.missing = row.missing;
            if (const domain::ProfileSection* lib = model.findProfileSection(row.sectionId)) {
                s.material = lib->material;
                s.finish = lib->finish;
                s.code = lib->code;
                s.supplier = lib->supplier;
                s.stockLength = lib->stockLength;
                s.pricePerMetre = lib->pricePerMetre;
            }
            bill.sections.push_back(std::move(s));
            it = std::prev(bill.sections.end());
        }
        it->pieces += row.quantity;
        it->totalLengthM += row.quantity * row.length / 1000.0;
    }
    for (auto& s : bill.sections) {
        if (s.stockLength > 0.0)
            s.barsLowerBound = static_cast<int>(std::ceil(s.totalLengthM * 1000.0 / s.stockLength - 1e-9));
        s.costKnown = !s.missing && s.pricePerMetre > 0.0;
        if (s.costKnown) s.cost = s.totalLengthM * s.pricePerMetre;
        else if (!s.missing)
            bill.diagnostics.push_back({core::Severity::Info, "production.profile.unpriced",
                                        "Profile section \"" + s.name + "\" (" + s.sectionId.str() +
                                            ") has no price per metre; its cost is unknown.",
                                        s.sectionId.str()});
        bill.totalPieces += s.pieces;
        bill.totalLengthM += s.totalLengthM;
    }
    return bill;
}

const ProfileSawSettings& ProfileCuttingSettings::forSection(const std::string& sectionId) const {
    const auto it = sections.find(sectionId);
    return it == sections.end() ? defaults : it->second;
}

namespace {

core::Result<void> checkSaw(const ProfileSawSettings& s, const std::string& where) {
    const std::pair<const char*, double> values[] = {
        {"kerf", s.kerf}, {"trimStart", s.trimStart}, {"trimEnd", s.trimEnd}, {"minReusableOffcut", s.minReusableOffcut}};
    for (const auto& [name, value] : values)
        if (!std::isfinite(value) || value < 0.0)
            return core::makeError(core::ErrorCode::InvalidArgument, "Profile cutting settings" + where + ": " + name +
                                                                         " must be a number >= 0 mm, got " +
                                                                         core::formatLength(value, 3) + ".");
    return {};
}

} // namespace

core::Result<void> checkProfileCuttingSettings(const ProfileCuttingSettings& settings) {
    if (auto r = checkSaw(settings.defaults, ""); !r) return r;
    for (const auto& [id, s] : settings.sections) {
        if (id.empty())
            return core::makeError(core::ErrorCode::InvalidArgument, "Profile cutting settings name an empty section id.");
        if (auto r = checkSaw(s, " of section \"" + id + "\""); !r) return r;
    }
    return {};
}

std::string endCutText(const domain::ProfileEndCut& cut, const ProfileBillHeaders& h) {
    if (cut.isSquare()) return h.square;
    return replaceArg(cut.plane == domain::MitrePlane::Width ? h.mitreWidth : h.mitreHeight, formatLength(cut.angle, 2));
}

namespace {
std::string joined(const std::vector<std::string>& list) {
    std::string out;
    for (const auto& s : list) out += (out.empty() ? "" : "; ") + s;
    return out;
}
} // namespace

Table profilePiecesTable(const ProfileBill& bill, const ProfileBillHeaders& h) {
    Table t;
    t.header = {h.section, h.material, h.finish, h.length, h.shortLength, h.startCut, h.endCut,
                h.quantity, h.totalLength, h.names, h.partIds};
    for (const auto& r : bill.pieces)
        t.rows.push_back({r.missing ? r.sectionName + " (" + h.missing + ")" : r.sectionName, r.material, r.finish,
                          formatLength(r.length, 1), formatLength(r.shortLength, 1), endCutText(r.startCut, h),
                          endCutText(r.endCut, h), std::to_string(r.quantity), formatLength(r.totalLengthM, 3),
                          joined(r.names), joined(r.partIds)});
    return t;
}

Table profileSectionsTable(const ProfileBill& bill, const ProfileBillHeaders& h) {
    Table t;
    t.header = {h.section, h.material, h.finish, h.pieces, h.totalLength, h.stockLength,
                h.bars, h.pricePerMetre, h.cost, h.note};
    for (const auto& s : bill.sections) {
        std::string note;
        if (s.missing) note = h.missing;
        else {
            if (!s.costKnown) note = h.priceUnknown;
            if (s.stockLength <= 0.0) note += (note.empty() ? "" : "; ") + h.stockUnknown;
        }
        t.rows.push_back({s.missing ? s.name + " (" + h.missing + ")" : s.name, s.material, s.finish,
                          std::to_string(s.pieces), formatLength(s.totalLengthM, 3),
                          s.stockLength > 0.0 ? formatLength(s.stockLength, 1) : "",
                          s.stockLength > 0.0 ? std::to_string(s.barsLowerBound) : "",
                          s.pricePerMetre > 0.0 ? formatLength(s.pricePerMetre, 2) : "",
                          s.costKnown ? formatLength(s.cost, 2) : "", note});
    }
    return t;
}

} // namespace fos::production
