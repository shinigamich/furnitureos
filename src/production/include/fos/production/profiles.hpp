// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// PROFILE BILL (ADR-0010): what profile bars a model needs. Pieces are grouped by section,
/// long-point length and end cuts; totals per section are running metres of the long-point
/// lengths (what is marked on the bar) with the price per metre when the library knows it.
/// Prices are never invented: an unpriced section has costKnown = false and a
/// production.profile.unpriced Info diagnostic.
///
/// Diagnostic codes: production.profile.missing_section (Error: the section id is not in the
/// model's library; the row is kept with the raw id), production.profile.unpriced (Info),
/// production.profile.invalid (Error: domain::validateProfilePart refused the part; it is left
/// out), production.scope.unknown_assembly.
#include "fos/production/common.hpp"

#include <map>
#include <string>
#include <vector>

namespace fos::production {

/// One group of identical pieces (same section, length and end cuts).
struct ProfilePieceRow {
    domain::ProfileSectionId sectionId;
    std::string sectionName;            ///< The raw id when `missing`.
    bool missing = false;
    std::string material, finish;       ///< Of the section (empty when missing).
    double length = 0;                  ///< Long-point length, mm.
    double shortLength = 0;             ///< Short-point length (= length for square ends), mm.
    domain::ProfileEndCut startCut, endCut;
    int quantity = 0;
    std::vector<std::string> names;     ///< Distinct part names in model order.
    std::vector<std::string> partIds;   ///< Model order.
    double totalLengthM = 0;            ///< quantity * length / 1000.
};

/// Totals of one section.
struct ProfileSectionRow {
    domain::ProfileSectionId sectionId;
    std::string name;                   ///< The raw id when `missing`.
    bool missing = false;
    std::string material, finish, code, supplier;
    int pieces = 0;
    double totalLengthM = 0;            ///< Sum of the long-point lengths, metres.
    double stockLength = 0;             ///< mm, 0 = unknown.
    /// ceil(totalLength / stockLength): a LOWER BOUND on the bars to buy (ignores kerf, trims
    /// and how pieces combine); the real count comes from the profile cutting plan. 0 when the
    /// stock length is unknown.
    int barsLowerBound = 0;
    double pricePerMetre = 0;           ///< 0 = unknown.
    bool costKnown = false;
    double cost = 0;                    ///< totalLengthM * pricePerMetre when costKnown.
};

struct ProfileBill {
    std::vector<ProfilePieceRow> pieces;     ///< Section order (library order, then missing ids sorted), then length descending, then cuts.
    std::vector<ProfileSectionRow> sections; ///< Same section order.
    int totalPieces = 0;
    double totalLengthM = 0;
    core::Diagnostics diagnostics;
};

ProfileBill profileBill(const domain::Model& model, const Scope& scope = {});

/// Saw settings for cutting bars of one section. mm, all >= 0 and finite.
struct ProfileSawSettings {
    double kerf = 3.0;             ///< Generic saw blade width; set the workshop's own value.
    double trimStart = 0.0;        ///< Removed at the bar start (squaring cut included).
    double trimEnd = 0.0;          ///< Removed at the bar end.
    double minReusableOffcut = 0.0; ///< Offcuts at least this long are reusable (0 = none).
    bool operator==(const ProfileSawSettings&) const = default;
};

/// Saw settings per section id (falls back to `defaults`).
struct ProfileCuttingSettings {
    ProfileSawSettings defaults;
    std::map<std::string, ProfileSawSettings> sections;
    const ProfileSawSettings& forSection(const std::string& sectionId) const;
    bool operator==(const ProfileCuttingSettings&) const = default;
};

/// InvalidArgument naming the field and the value when a value is negative or not finite.
core::Result<void> checkProfileCuttingSettings(const ProfileCuttingSettings& settings);

/// Captions of the profile tables (English defaults; the application passes translations).
struct ProfileBillHeaders {
    std::string section = "Section", material = "Material", finish = "Finish", length = "Length",
                shortLength = "Short length", startCut = "Start cut", endCut = "End cut", quantity = "Qty",
                totalLength = "Total length (m)", names = "Names", partIds = "Part IDs", pieces = "Pieces",
                stockLength = "Stock length", bars = "Bars (lower bound)", pricePerMetre = "Price per m",
                cost = "Cost", note = "Note";
    std::string square = "square", mitreWidth = "mitre {0} deg (width)", mitreHeight = "mitre {0} deg (height)";
    std::string missing = "MISSING", priceUnknown = "price unknown", stockUnknown = "stock length unknown";
};

/// Text of an end cut: `square`, or the mitre caption with {0} = signed angle.
std::string endCutText(const domain::ProfileEndCut& cut, const ProfileBillHeaders& headers = {});

/// Pieces: Section, Material, Finish, Length, Short length, Start cut, End cut, Qty,
/// Total length (m), Names, Part IDs. Lengths with 1 decimal, metres with 3.
Table profilePiecesTable(const ProfileBill& bill, const ProfileBillHeaders& headers = {});
/// Sections: Section, Material, Finish, Pieces, Total length (m), Stock length, Bars (lower
/// bound), Price per m, Cost, Note.
Table profileSectionsTable(const ProfileBill& bill, const ProfileBillHeaders& headers = {});

} // namespace fos::production
