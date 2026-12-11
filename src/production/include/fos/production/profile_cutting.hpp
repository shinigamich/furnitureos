// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// PROFILE CUTTING (ADR-0010): one fos::linear job per profile section, whose pieces are the
/// long-point lengths of the profile parts and whose stock is bars of the section's stock
/// length. Optimised with linear::optimizeLinear (a HEURISTIC) and checked with the independent
/// linear::validateLinearPlan. Available only when the `linear` module is built (target
/// fos::production links fos::linear then).
///
/// Mitred pieces are cut at their long-point length with a full kerf between pieces; two
/// mitres that could share one saw cut are not nested against each other (conservative).
#include "fos/linear/types.hpp"
#include "fos/production/profiles.hpp"

#include <map>
#include <string>
#include <vector>

namespace fos::production {

/// The linear job and its plan for one section.
struct ProfileCuttingPlan {
    domain::ProfileSectionId sectionId;
    std::string name;      ///< Section name; the raw id when `missing`.
    bool missing = false;  ///< Not in the profile library: no plan.
    double stockLength = 0; ///< mm; 0 = unknown: no plan.
    ProfileSawSettings saw;
    /// Pieces: one per profile part, id = part id (made unique with "#2", "#3", ... when a model
    /// repeats one), label = part name, length = long-point length, quantity 1. Stock: one
    /// unlimited bar type "bar" of `stockLength`, cost = pricePerMetre * stockLength / 1000
    /// (0 when unpriced). Objective MinimizeBars.
    linear::LinearJob job;
    bool planned = false;  ///< `result` holds an optimised plan.
    linear::LinearResult result;
    core::Diagnostics diagnostics; ///< Section problems and validateLinearPlan findings.
};

struct ProfileCuttingReport {
    std::vector<ProfileCuttingPlan> plans; ///< ProfileBill section order.
    int totalBars = 0;                     ///< Bars of all planned sections.
    core::Diagnostics diagnostics;         ///< All plan diagnostics plus the bill's.
};

/// Plans every section used by valid profile parts in scope. A missing section or one without a
/// stock length gets no plan (Warning production.profile.no_stock_length / Error
/// production.profile.missing_section); pieces longer than the usable bar are reported by the
/// optimiser as unplaced (Warning production.profile.unplaced naming the piece); an
/// inconsistent plan reports the validator's Error diagnostics (linear.validate.*).
/// InvalidArgument when checkProfileCuttingSettings fails.
core::Result<ProfileCuttingReport> profileCuttingPlans(const domain::Model& model,
                                                       const ProfileCuttingSettings& settings = {},
                                                       const Scope& scope = {});

} // namespace fos::production
