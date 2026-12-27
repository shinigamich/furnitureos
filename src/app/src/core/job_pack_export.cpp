// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/job_pack_export.hpp"
#include "fos/app/cutting_rows.hpp"

#include "fos/app/engine_text.hpp"
#include "fos/app/edge_banding_rows.hpp"
#include "fos/app/production_text.hpp"
#include "fos/app/profile_tools.hpp"
#include "fos/app/session.hpp"
#include "fos/core/units.hpp"
#include "fos/cutting/svg.hpp"
#include "fos/nesting/svg.hpp"

#include <QCoreApplication>

#include <algorithm>
#include <functional>
#include <iterator>
#include <set>

namespace fos::app {

namespace {
class JobPackText {
    Q_DECLARE_TR_FUNCTIONS(JobPackText)
};

/// Fixed texts of production::jobPackHtml and of the plan captions below, for lupdate.
constexpr const char* kTexts[] = {
    QT_TRANSLATE_NOOP("fos::app::JobPack", "none"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Job pack"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Part list"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Cut list"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Bought-in items"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Edge-banding jobs"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Hardware"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Profiles"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Packing list"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Assembly sheets"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Cutting plans"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Warnings"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "{0} (MISSING material)"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "{0} (MISSING edge band)"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "{0} (UNKNOWN DEFINITION)"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", " - {0} mm"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", " - {0} x {1} mm"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "{0} piece(s), cut area {1} m2"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "{0} ({1} m2)"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "{0} ({1} m)"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "{0} m2"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "{0} m"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "{0} kg"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "weight unknown"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Project"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Date"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Author"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Items"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Item"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Item ID"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "No."),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Qty"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Parts"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "W x D x H (mm)"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Totals"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Parts (incl. bought-in)"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Materials"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Finished panel area"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Cut area"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Edge banding applied"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Hardware pieces"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Profile pieces"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Operations"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Cutting-plan sheets"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Contents"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Ordered finished to size from the supplier; not cut, banded or machined in the workshop. Sizes "
                      "in mm."),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Total length (m) is given for linear fittings cut to length (rails, tracks)."),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Lengths in mm are long-point lengths (outside of the mitres). Total length and bars per "
                      "section; the bar count is a lower bound before saw kerf."),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Per section"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "error"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "warning"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Suggested order (common practice, not a machine requirement): long edges first, then short "
                      "edges, so the short-edge band overlaps the ends of the long-edge band."),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Overhang per strip end: {0} mm. Lengths in mm."),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "{0} edge(s), applied {1} m, strips incl. overhang {2} m"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "{0} contour strip(s), applied {1} m, strips {2} m"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Part"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Part ID"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Cut L x W"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Edge"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Step"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Cut edge"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Edge length"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Strip length"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Note"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "other edges carry another band"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Shaped parts"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "contour banding - manual / edge bander with contour unit"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Blank L x W"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Band"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Strip"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Applied length"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "lengths unavailable (see warnings)"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Packages: panels stacked flat, largest at the bottom (simple first-fit heuristic); size = "
                      "largest panel + 2 x {0} mm padding; weight limit {1} kg. Weights are panels only, from material "
                      "densities; never estimated."),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "OVERWEIGHT"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "OVERSIZE"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Package"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Size L x W x H (mm)"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Weight"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Panel"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Material"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "L x W x T (mm)"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Panel weight"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Packed"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Hardware bag {0}"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Group"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Article"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Kind"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Total length (m)"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Fittings"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Fasteners"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Hinge"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "MountingPlate"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "DrawerSlide"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Handle"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "ShelfSupport"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Confirmat"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Dowel"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "CamConnector"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Screw"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Foot"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Leg"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Suspension"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "SlidingSystem"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "LiftMechanism"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Other"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Generic step order derived from part roles and hardware kinds (carcass, back, shelves/dividers, "
                      "drawer boxes, fronts, handles); not a verified assembly instruction for this design."),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Carcass"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Back panel"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Shelves and dividers"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Drawer boxes"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Doors and drawer fronts"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Handles"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Other parts"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Join the sides, bottom and top (and rails / plinth) with the listed fasteners; fit feet or "
                      "legs. Check that the carcass is square (equal diagonals)."),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Fit the back panel; it holds the carcass square, so check the diagonals first."),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Insert the shelf supports, then fit the shelves and dividers."),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Assemble the drawer boxes and mount the drawer slides."),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Mount hinges / fittings, hang the doors and drawer fronts and adjust the gaps."),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Fit the handles."),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Fit the remaining parts and hardware."),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Layouts are produced by HEURISTIC optimisers (guillotine for rectangular parts, true-shape "
                      "nesting for shaped parts); they are in general not optimal."),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Material {0}: optimisation failed, see warnings."),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "Material {0}: nesting of shaped parts failed, see warnings."),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "{0} - sheet {1} of {2}: {3} x {4} mm, {5} pieces, utilisation {6} %"),
    QT_TRANSLATE_NOOP("fos::app::JobPack", "{0} - shaped parts, nest sheet {1} of {2}, {3} part(s)"),
};

std::string packText(const std::string& english) {
    static const std::set<std::string, std::less<>> known(std::begin(kTexts), std::end(kTexts));
    if (known.count(english) != 0) return QCoreApplication::translate("fos::app::JobPack", english.c_str()).toStdString();
    return engineText(english).toStdString(); // findings
}

/// packText with "{0}".. replaced by `values`.
std::string filled(const char* english, std::initializer_list<std::string> values) {
    QString text = QString::fromStdString(packText(english));
    QString out;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const int n = text[i] == QLatin1Char('{') && i + 2 < text.size() ? text[i + 1].digitValue() : -1;
        if (n < 0 || static_cast<std::size_t>(n) >= values.size()) {
            out += text[i];
            continue;
        }
        out += QString::fromStdString(*(values.begin() + n));
        i += 2;
    }
    return out.toStdString();
}
} // namespace

QString jobPackSectionTitle(production::JobPackSection section) {
    using S = production::JobPackSection;
    switch (section) {
    case S::Cover: return JobPackText::tr("Cover page");
    case S::Parts: return JobPackText::tr("Part list");
    case S::CutList: return JobPackText::tr("Cut list per material");
    case S::BoughtIn: return JobPackText::tr("Bought-in items");
    case S::EdgeBanding: return JobPackText::tr("Edge banding");
    case S::Hardware: return JobPackText::tr("Hardware");
    case S::Profiles: return JobPackText::tr("Profiles");
    case S::Packing: return JobPackText::tr("Packing list");
    case S::Assembly: return JobPackText::tr("Assembly sheets");
    case S::Plans: return JobPackText::tr("Cutting plans");
    case S::Warnings: return JobPackText::tr("Warnings");
    }
    return {};
}

void addCuttingPlanImages(const project::CuttingPlans& plans, production::JobPackOptions& o) {
    o.planNotes.push_back("Layouts are produced by HEURISTIC optimisers (guillotine for rectangular parts, true-shape "
                          "nesting for shaped parts); they are in general not optimal.");
    for (const auto& material : plans.materials) {
        if (material.guillotine && *material.guillotine < plans.plans.size()) {
            const auto& plan = plans.plans[*material.guillotine];
            if (!plan.result) {
                o.planNotes.push_back(filled("Material {0}: optimisation failed, see warnings.",
                                             {plan.job.name + " (" + plan.job.id + ")"}));
            } else {
                const auto& sheets = plan.result->sheets;
                for (std::size_t i = 0; i < sheets.size(); ++i)
                    o.cuttingPlans.push_back(
                        {filled("{0} - sheet {1} of {2}: {3} x {4} mm, {5} pieces, utilisation {6} %",
                                {plan.job.name, std::to_string(i + 1), std::to_string(sheets.size()),
                                 core::formatLength(sheets[i].sheetLength), core::formatLength(sheets[i].sheetWidth),
                                 std::to_string(sheets[i].placements.size()),
                                 core::formatLength(sheets[i].utilisationOfSheetPct, 1)}),
                         cutting::renderSheetSvg(plan.job, sheets[i], sheetSvgOptions())});
            }
        }
        if (material.nesting && *material.nesting < plans.nestingPlans.size()) {
            const auto& plan = plans.nestingPlans[*material.nesting];
            const std::string name = plan.job.materialName + " (" + plan.job.materialId + ")";
            if (!plan.result) {
                o.planNotes.push_back(filled("Material {0}: nesting of shaped parts failed, see warnings.", {name}));
            } else {
                const auto& sheets = plan.result->sheets;
                for (std::size_t i = 0; i < sheets.size(); ++i)
                    o.cuttingPlans.push_back({filled("{0} - shaped parts, nest sheet {1} of {2}, {3} part(s)",
                                                     {name, std::to_string(i + 1), std::to_string(sheets.size()),
                                                      std::to_string(sheets[i].placements.size())}),
                                              nesting::renderNestSvg(plan.job.job, sheets[i])});
            }
        }
    }
    o.extraDiagnostics.insert(o.extraDiagnostics.end(), plans.diagnostics.begin(), plans.diagnostics.end());
}

core::Result<std::string> jobPackHtml(const project::Project& project, const project::Resolved& resolved,
                                      const project::CuttingPlans* plans, const JobPackRequest& request) {
    production::JobPackOptions o;
    o.sections = request.sections;
    o.projectName = project.metadata.name;
    o.author = project.metadata.author;
    o.date = request.date;
    o.tables = ProductionText::localisation();
    o.lang = ProductionText::htmlSheetText().lang;
    o.translate = packText;
    o.profileHeaders = ProfileText::billHeaders();
    o.boughtInTable = BoughtInText::table;
    const auto settings = project::productionOptions(project);
    o.cutList = settings.cutList;
    o.edgeBanding = settings.edgeBanding;
    const bool withPlans =
        std::find(o.sections.begin(), o.sections.end(), production::JobPackSection::Plans) != o.sections.end();
    if (withPlans && plans)
        addCuttingPlanImages(*plans, o);
    return production::jobPackHtml(resolved.model, o);
}

core::Result<std::string> jobPackHtml(Session& session, const JobPackRequest& request) {
    const project::Resolved* resolved = session.resolved();
    if (!resolved)
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "The project cannot be resolved, so no job pack can be made: " + session.resolveError());
    const bool withPlans = std::find(request.sections.begin(), request.sections.end(),
                                     production::JobPackSection::Plans) != request.sections.end();
    const project::CuttingPlans* plans = withPlans ? &session.cuttingPlans() : nullptr;
    return jobPackHtml(session.project(), *resolved, plans, request);
}

} // namespace fos::app
