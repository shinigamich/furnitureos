// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/production/profile_cutting.hpp"

#include "fos/core/units.hpp"
#include "fos/linear/linear.hpp"
#include "fos/production/profiles.hpp"

#include <cmath>
#include <set>

namespace fos::production {

core::Result<ProfileCuttingReport> profileCuttingPlans(const domain::Model& model, const ProfileCuttingSettings& settings,
                                                       const Scope& scope) {
    if (auto ok = checkProfileCuttingSettings(settings); !ok) return ok.error();
    const ProfileBill bill = profileBill(model, scope);
    ProfileCuttingReport report;
    report.diagnostics = bill.diagnostics;

    for (const ProfileSectionRow& row : bill.sections) {
        ProfileCuttingPlan plan;
        plan.sectionId = row.sectionId;
        plan.name = row.name;
        plan.missing = row.missing;
        plan.stockLength = row.stockLength;
        plan.saw = settings.forSection(row.sectionId.str());
        if (!row.missing && row.stockLength <= 0.0)
            plan.diagnostics.push_back({core::Severity::Warning, "production.profile.no_stock_length",
                                        "Profile section \"" + row.name + "\" (" + row.sectionId.str() +
                                            ") has no stock length; no cutting plan is made for it.",
                                        row.sectionId.str()});

        linear::LinearJob& job = plan.job;
        job.kerf = plan.saw.kerf;
        job.trimStart = plan.saw.trimStart;
        job.trimEnd = plan.saw.trimEnd;
        job.minReusableOffcut = plan.saw.minReusableOffcut;
        job.objective = linear::Objective::MinimizeBars;
        std::set<std::string> used;
        for (const ProfilePieceRow& piece : bill.pieces) {
            if (piece.sectionId != row.sectionId) continue;
            for (std::size_t k = 0; k < piece.partIds.size(); ++k) {
                std::string id = piece.partIds[k];
                for (int n = 2; !used.insert(id).second; ++n) id = piece.partIds[k] + "#" + std::to_string(n);
                linear::Piece lp;
                lp.id = std::move(id);
                lp.label = piece.names.size() == 1 ? piece.names.front() : std::string();
                lp.length = piece.length;
                lp.quantity = 1;
                job.pieces.push_back(std::move(lp));
            }
        }
        if (!row.missing && row.stockLength > 0.0) {
            linear::Stock bar;
            bar.id = "bar";
            bar.length = row.stockLength;
            bar.unlimited = true;
            bar.cost = row.pricePerMetre * row.stockLength / 1000.0;
            job.stock.push_back(bar);
            if (row.stockLength <= plan.saw.trimStart + plan.saw.trimEnd) {
                plan.diagnostics.push_back({core::Severity::Warning, "production.profile.no_stock_length",
                                            "The trims of section \"" + row.name + "\" leave nothing of its " +
                                                core::formatLength(row.stockLength) + " mm bars; no cutting plan is made.",
                                            row.sectionId.str()});
            } else {
                auto result = linear::optimizeLinear(job);
                if (!result) {
                    plan.diagnostics.push_back({core::Severity::Error, "production.profile.plan_failed",
                                                "The cutting plan of section \"" + row.name +
                                                    "\" could not be made: " + result.error().message,
                                                row.sectionId.str()});
                } else {
                    plan.planned = true;
                    plan.result = std::move(result.value());
                    for (const auto& u : plan.result.unplaced)
                        plan.diagnostics.push_back({core::Severity::Warning, "production.profile.unplaced",
                                                    "Section \"" + row.name + "\": " + u.message, u.pieceId});
                    for (auto& d : linear::validateLinearPlan(job, plan.result)) plan.diagnostics.push_back(std::move(d));
                    report.totalBars += static_cast<int>(plan.result.bars.size());
                }
            }
        }
        report.diagnostics.insert(report.diagnostics.end(), plan.diagnostics.begin(), plan.diagnostics.end());
        report.plans.push_back(std::move(plan));
    }
    return report;
}

} // namespace fos::production
