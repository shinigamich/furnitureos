// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/distribute_panels.hpp"

#include "edit_tools_detail.hpp"
#include "fos/app/session.hpp"
#include "fos/app/templates.hpp"
#include "fos/core/units.hpp"
#include "fos/furniture/spacing.hpp"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>

namespace fos::app {
namespace {

[[maybe_unused]] const char* const kDistributeKeys[] = {
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Add {0} panels between {1} and {2}"),
};

using detail::axisValue;
using furniture::PanelOrientation;

constexpr int kMaxBoards = 100;

Axis thicknessAxis(PanelOrientation o) {
    switch (o) {
    case PanelOrientation::Horizontal: return Axis::Z;
    case PanelOrientation::VerticalSide: return Axis::X;
    case PanelOrientation::VerticalFront: return Axis::Y;
    }
    return Axis::Z;
}

struct Gap {
    Axis axis = Axis::X;    ///< Separation axis.
    geometry::Aabb region;  ///< The free space between the two boxes.
};

/// The gap of planAddPanel FillGap (largest positive clearance; overlap along the others).
std::optional<Gap> gapBetween(const project::Resolved& resolved, const std::vector<std::string>& ids) {
    if (ids.size() != 2) return std::nullopt;
    const auto a = itemBounds(resolved, ids[0]);
    const auto b = itemBounds(resolved, ids[1]);
    if (!a || !b) return std::nullopt;
    std::optional<Gap> gap;
    double clearance = 0;
    for (Axis ax : {Axis::X, Axis::Y, Axis::Z}) {
        const bool aFirst = axisValue(a->min, ax) <= axisValue(b->min, ax);
        const geometry::Aabb& lo = aFirst ? *a : *b;
        const geometry::Aabb& hi = aFirst ? *b : *a;
        const double c = axisValue(hi.min, ax) - axisValue(lo.max, ax);
        if (c > clearance + 1e-9) {
            clearance = c;
            gap = Gap{ax, {}};
        }
    }
    if (!gap) return std::nullopt;
    geometry::Aabb region;
    for (Axis ax : {Axis::X, Axis::Y, Axis::Z}) {
        // Along the separation axis the free space [lower box max, upper box min]; along the
        // others the overlap of the two boxes.
        const bool sep = ax == gap->axis;
        const double lo = sep ? std::min(axisValue(a->max, ax), axisValue(b->max, ax))
                              : std::max(axisValue(a->min, ax), axisValue(b->min, ax));
        const double hi = sep ? std::max(axisValue(a->min, ax), axisValue(b->min, ax))
                              : std::min(axisValue(a->max, ax), axisValue(b->max, ax));
        if (hi - lo <= 1e-9) return std::nullopt;
        (ax == Axis::X ? region.min.x : ax == Axis::Y ? region.min.y : region.min.z) = lo;
        (ax == Axis::X ? region.max.x : ax == Axis::Y ? region.max.y : region.max.z) = hi;
    }
    gap->region = region;
    return gap;
}

std::string itemName(const project::Project& project, const std::string& id) {
    const project::Item* item = project.findItem(id);
    return item ? item->name() : id;
}

} // namespace

core::Result<DistributePanelsPlan> planDistributePanels(const project::Project& project,
                                                        const project::Resolved* resolved,
                                                        const DistributePanelsRequest& request) {
    AddPanelRequest base;
    base.orientation = request.orientation;
    base.materialId = request.materialId;
    base.edges = request.edges;
    base.placement = PanelPlacement::FillGap;
    base.referenceIds = request.referenceIds;
    // The first call checks material, references and gap (its messages are the user's).
    auto first = planAddPanel(project, resolved, base);
    if (!first) return first.error();
    const auto gap = gapBetween(*resolved, request.referenceIds);
    if (!gap)
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "The two selected items have no gap between them to place panels in.");
    DistributePanelsPlan plan;
    const Axis t = thicknessAxis(request.orientation);
    plan.span = axisValue(gap->region.max, t) - axisValue(gap->region.min, t);
    plan.thickness = first.value().thickness;
    auto offsets = furniture::spacingOffsets(request.rule, plan.span, plan.thickness, kMaxBoards,
                                             "The space between '" + itemName(project, request.referenceIds[0]) +
                                                 "' and '" + itemName(project, request.referenceIds[1]) + "' (" +
                                                 core::formatLength(plan.span) + " mm)");
    if (!offsets) return offsets.error();
    if (offsets.value().empty())
        return core::makeError(core::ErrorCode::ConstraintViolation,
                               "No panel fits: the space between the two items is " + core::formatLength(plan.span) +
                                   " mm (" + furniture::describe(request.rule) + ", panels " +
                                   core::formatLength(plan.thickness) + " mm thick).");
    for (double offset : offsets.value()) {
        AddPanelRequest one = base;
        one.thicknessOffset = offset;
        auto p = planAddPanel(project, resolved, one);
        if (!p) return p.error();
        plan.panels.push_back(p.value());
    }
    return plan;
}

core::Result<project::Command> distributePanelsCommand(const project::Project& project,
                                                       const project::Resolved* resolved,
                                                       const DistributePanelsRequest& request,
                                                       std::vector<std::string>* newIds) {
    auto plan = planDistributePanels(project, resolved, request);
    if (!plan) return plan.error();
    AddPanelRequest base;
    base.orientation = request.orientation;
    base.materialId = request.materialId;
    base.edges = request.edges;
    base.name = !request.name.empty() ? request.name
                : request.orientation == PanelOrientation::Horizontal
                    ? QCoreApplication::translate("fos::app::PanelTools", "Shelf").toStdString()
                    : QCoreApplication::translate("fos::app::PanelTools", "Partition").toStdString();
    project::Project scratch = project; // ids and names unique against the panels added before
    std::vector<project::Item> items;
    std::vector<std::string> ids;
    for (const AddPanelPlan& p : plan.value().panels) {
        const std::string id = nextItemId(scratch, "panel");
        auto item = makePanelItem(scratch, id, base, p);
        if (!item) return item.error();
        scratch.items.push_back(item.value());
        items.push_back(std::move(item).value());
        ids.push_back(id);
    }
    if (newIds != nullptr) *newIds = ids;
    project::Command c;
    c.label = {"Add {0} panels between {1} and {2}",
               {std::to_string(items.size()), itemName(project, request.referenceIds[0]),
                itemName(project, request.referenceIds[1])}};
    c.apply = [items](project::Project& p) -> core::Result<project::Affected> {
        project::Affected all;
        for (const project::Item& item : items) {
            auto r = project::commands::addItem(item).apply(p);
            if (!r) return r.error();
            all.items.insert(all.items.end(), r.value().items.begin(), r.value().items.end());
            all.libraries = all.libraries || r.value().libraries;
        }
        return all;
    };
    return c;
}

core::Result<std::vector<std::string>> applyDistributePanels(Session& session, const DistributePanelsRequest& request) {
    std::vector<std::string> ids;
    auto command = distributePanelsCommand(session.project(), session.resolved(), request, &ids);
    if (!command) return command.error();
    if (auto r = session.execute(command.value()); !r) return r.error();
    session.selectItems(ids);
    return ids;
}

std::optional<PanelOrientation> suggestedBoardOrientation(const project::Project& project,
                                                          const project::Resolved& resolved,
                                                          const std::vector<std::string>& referenceIds) {
    (void)project;
    const auto gap = gapBetween(resolved, referenceIds);
    if (!gap) return std::nullopt;
    switch (gap->axis) {
    case Axis::X: return PanelOrientation::Horizontal;   // between two sides: shelves
    case Axis::Z: return PanelOrientation::VerticalSide; // between a bottom and a top: partitions
    case Axis::Y: return PanelOrientation::Horizontal;   // between a back and a front: shelves
    }
    return std::nullopt;
}

} // namespace fos::app
