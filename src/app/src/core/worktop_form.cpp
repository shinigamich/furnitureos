// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/worktop_form.hpp"
#include "fos/app/engine_text.hpp"

#include "fos/app/generated_text.hpp"
#include "fos/app/session.hpp"
#include "fos/app/templates.hpp"
#include "fos/core/units.hpp"

#include <QCoreApplication>

namespace fos::app {
namespace {
// Context "fos::app": lupdate files these free tr() calls under the enclosing namespace.
QString tr(const char* text) { return QCoreApplication::translate("fos::app", text); }
QString len(double mm) { return QString::fromStdString(core::formatLength(mm)); }
QString qs(const std::string& s) { return QString::fromStdString(s); }
} // namespace

std::vector<WorktopChoice> worktopMaterialChoices(const project::Project& project) {
    std::vector<WorktopChoice> out;
    out.push_back({std::string{}, tr("Generic placeholder (38 mm)")});
    for (const auto& m : project.libraries.materials) {
        if (m.id.str() == project::kGenericWorktopMaterial) continue; // = the first entry
        out.push_back({m.id.str(), materialChoiceText(m)});
    }
    return out;
}

std::vector<WorktopChoice> worktopBandChoices(const project::Project& project) {
    std::vector<WorktopChoice> out;
    out.push_back({std::string{}, tr("Automatic")});
    for (const auto& b : project.libraries.edgeBands)
        out.push_back({b.id.str(),
                       tr("%1 — %2 × %3 mm (%4)").arg(generatedText(b.name), len(b.thickness), len(b.width), qs(b.id.str()))});
    return out;
}

QString worktopCutoutKindTitle(project::WorktopCutoutKind kind) {
    return kind == project::WorktopCutoutKind::Hob ? tr("Hob") : tr("Sink");
}

const std::vector<project::WorktopCutoutKind>& worktopCutoutKinds() {
    static const std::vector<project::WorktopCutoutKind> kinds{project::WorktopCutoutKind::Sink,
                                                               project::WorktopCutoutKind::Hob};
    return kinds;
}

std::string nextWorktopId(const project::Project& project) { return nextRunItemId(project, "worktop"); }

project::WorktopRequest defaultWorktopRequest(const project::Project& project, std::vector<std::string> itemIds) {
    project::WorktopRequest request;
    request.id = nextWorktopId(project);
    request.name = uniqueItemName(project, tr("Worktop").toStdString());
    request.itemIds = std::move(itemIds);
    return request;
}

WorktopPreview worktopPreview(const project::Project& project, const project::WorktopRequest& request) {
    WorktopPreview preview;
    auto plan = project::planWorktop(project, request);
    if (!plan) {
        preview.error = engineText(plan.error().message);
        return preview;
    }
    const project::WorktopPlan& p = plan.value();
    preview.ok = true;
    preview.middleX = p.left - p.runStart + p.length / 2;
    for (const auto& item : p.items) preview.pieceIds.push_back(item.id());

    QStringList lines;
    std::size_t first = 0;
    for (std::size_t l = 0; l < p.legs.size(); ++l) {
        const project::WorktopLeg& leg = p.legs[l];
        if (p.legs.size() > 1) lines << tr("Run %1").arg(l + 1);
        lines << tr("Length %1 mm, depth %2 mm, thickness %3 mm").arg(len(leg.length), len(leg.depth), len(p.thickness));
        if (l == 0) lines << tr("Longest piece allowed: %1 mm").arg(len(p.usableStockLength));
        // Piece lengths from the joint positions (measured from the left end).
        std::vector<double> bounds{0.0};
        bounds.insert(bounds.end(), leg.joints.begin(), leg.joints.end());
        bounds.push_back(leg.length);
        lines << tr("Pieces: %1").arg(leg.pieces);
        for (std::size_t i = 0; i < leg.pieces && first + i < p.items.size(); ++i)
            lines << tr("  %1 (%2): %3 mm").arg(qs(p.items[first + i].name()), qs(p.items[first + i].id()),
                                                len(bounds[i + 1] - bounds[i]));
        first += leg.pieces;
        if (leg.joints.empty()) {
            lines << tr("No joints.");
        } else {
            QStringList joints;
            for (double j : leg.joints) joints << len(j);
            lines << tr("Butt joints at %1 mm from the left end").arg(joints.join(QStringLiteral(", ")));
        }
    }
    if (p.addedMaterial)
        lines << tr("Adds the material %1 to the library.").arg(qs(p.addedMaterial->id.str()));
    if (p.addedEdgeBand)
        lines << tr("Adds the edge band %1 to the library.").arg(qs(p.addedEdgeBand->id.str()));
    lines << diagnosticLines(p.notes);
    preview.text = lines.join(QLatin1Char('\n'));
    return preview;
}

core::Result<std::vector<std::string>> applyWorktop(Session& session, const project::WorktopRequest& request) {
    auto plan = project::planWorktop(session.project(), request);
    if (!plan) return plan.error();
    std::vector<std::string> ids;
    for (const auto& item : plan.value().items) ids.push_back(item.id());
    if (auto r = session.execute(project::commands::addWorktop(request)); !r) return r.error();
    if (!ids.empty()) session.selectItem(ids.front());
    return ids;
}

void splitWorktopRuns(const project::Project& project, project::WorktopRequest& request,
                      const project::WorktopCorner& cornerValues) {
    request.corner.reset();
    const project::Item* reference = request.itemIds.empty() ? nullptr : project.findItem(request.itemIds.front());
    if (reference == nullptr) return;
    const geometry::Transform& at = reference->placement();
    std::vector<std::string> first, second;
    for (const std::string& id : request.itemIds) {
        const project::Item* item = project.findItem(id);
        const bool same = item == nullptr || (geometry::approxEqual(item->placement().xAxis, at.xAxis, 1e-9) &&
                                              geometry::approxEqual(item->placement().yAxis, at.yAxis, 1e-9));
        (same ? first : second).push_back(id);
    }
    if (second.empty()) return;
    request.itemIds = std::move(first);
    request.corner = cornerValues;
    request.corner->itemIds = std::move(second);
}

core::Result<project::StoredKitchenBuild> selectedWorktop(const project::Project& project, const Selection& selection) {
    const project::Item* item = project.findItem(selection.itemId);
    if (item == nullptr || item->panel() == nullptr || item->panel()->panel.role != domain::PartRole::Worktop)
        return core::makeError(core::ErrorCode::InvalidArgument, tr("Select a worktop first.").toStdString());
    if (!item->extra.contains(project::kKitchenBuildKey))
        return core::makeError(
            core::ErrorCode::InvalidArgument,
            tr("\"%1\" has no stored settings: it was made before they were saved, or by hand. "
               "Delete it and add the worktop again.")
                .arg(qs(item->name()))
                .toStdString());
    return project::storedKitchenBuild(project, selection.itemId);
}

QStringList handEditLines(const std::vector<project::KitchenHandEdit>& edits) {
    QStringList lines;
    for (const project::KitchenHandEdit& e : edits) {
        QStringList what;
        if (e.deleted) what << tr("deleted");
        if (e.size) what << tr("size or position");
        if (e.shape) what << tr("shape");
        if (e.machining) what << tr("machining");
        if (e.other) what << tr("material or edges");
        if (e.moved) what << tr("moved");
        lines << tr("Changed by hand: %1 (%2)").arg(qs(e.name), what.join(QStringLiteral(", ")));
    }
    return lines;
}

core::Result<void> applyWorktopEdit(Session& session, const std::string& pieceId, const project::WorktopRequest& request) {
    const auto before = session.project().items.size();
    std::size_t at = 0;
    while (at < before && session.project().items[at].id() != pieceId) ++at;
    if (auto r = session.execute(project::commands::replaceWorktop(pieceId, request)); !r) return r.error();
    // The new pieces stand where the old ones stood.
    const auto& items = session.project().items;
    if (session.project().findItem(pieceId) != nullptr) session.selectItem(pieceId);
    else if (!items.empty()) session.selectItem(items[std::min(at, items.size() - 1)].id());
    return {};
}

std::vector<KitchenUpdateRow> kitchenUpdateRows(const project::Project& project, const std::set<std::string>& extend) {
    const auto mm = [](double v) { return v > 0 ? tr("%1 mm").arg(len(v)) : QStringLiteral("—"); };
    std::vector<KitchenUpdateRow> rows;
    for (const project::KitchenBuildStatus& s : project::planKitchenUpdate(project, extend)) {
        KitchenUpdateRow row;
        row.key = s.key;
        row.name = qs(s.name);
        row.handEdits = handEditLines(s.handEdits);
        for (const auto& n : s.neighbours) row.neighbours << qs(n);
        QStringList cabinets;
        for (const auto& c : s.cabinets) cabinets << qs(c);
        const QString names = cabinets.join(QStringLiteral(", "));
        switch (s.problem) {
        case project::KitchenProblem::None:
            row.updatable = s.changed;
            row.state = !s.changed            ? tr("Up to date")
                        : s.handEdits.empty() ? tr("Will be updated")
                                              : tr("Edited by hand: updated only if you agree below");
            break;
        case project::KitchenProblem::NoStoredSettings:
            row.state = tr("Cannot be updated: no stored settings (made before they were saved, or by hand)");
            break;
        case project::KitchenProblem::Unreadable:
            row.state = tr("Cannot be updated: the stored settings cannot be read");
            break;
        case project::KitchenProblem::CabinetMissing:
            row.state = tr("Left unchanged: cabinet deleted: %1").arg(names);
            if (!s.adaptable) {
                if (!s.refusal.empty()) row.state += QStringLiteral(". ") + engineText(s.refusal);
                break;
            }
            row.updatable = true;
            if (s.replacements.empty()) {
                row.adapt = tr("Rebuild over the cabinets that are left");
            } else {
                QStringList now;
                for (const auto& n : s.replacements) now << qs(n);
                row.adapt = tr("Rebuild over the cabinets that are left and the ones now in that place: %1")
                                .arg(now.join(QStringLiteral(", ")));
            }
            if (s.lostCutouts > 0)
                row.adapt += QStringLiteral(". ") + tr("Cut-outs over the deleted cabinets left out: %1").arg(s.lostCutouts);
            break;
        case project::KitchenProblem::CabinetTurned:
            row.state = tr("Left unchanged: cabinet turned: %1").arg(names);
            break;
        case project::KitchenProblem::Refused:
            row.state = tr("Left unchanged: %1").arg(engineText(s.message));
            break;
        }
        for (const auto& piece : s.pieces)
            row.pieces.push_back({qs(piece.name), mm(piece.oldLength), mm(piece.newLength)});
        rows.push_back(std::move(row));
    }
    return rows;
}

std::vector<DiagnosticRow> kitchenDiagnosticRows(const project::Project& project) {
    std::vector<DiagnosticRow> rows;
    for (const project::KitchenBuildStatus& s : project::planKitchenUpdate(project)) {
        if (!s.handEdits.empty() || s.problem == project::KitchenProblem::NoStoredSettings) continue;
        if (!s.neighbours.empty()) {
            QStringList beside;
            for (const auto& n : s.neighbours) beside << qs(n);
            const QString note = tr("“%1” does not cover the cabinets beside it (%2). Edit ▸ Update worktops and plinths… "
                                    "can extend it.")
                                     .arg(qs(s.name), beside.join(QStringLiteral(", ")));
            rows.push_back({core::Severity::Info, DiagnosticSource::Generation, "app.kitchen.not_covered",
                            note.toStdString(), s.key, {}, s.key});
        }
        QStringList cabinets;
        for (const auto& c : s.cabinets) cabinets << qs(c);
        const QString names = cabinets.join(QStringLiteral(", "));
        QString text;
        switch (s.problem) {
        case project::KitchenProblem::None:
            if (!s.changed) continue;
            text = tr("“%1” no longer matches its cabinets. Use Edit ▸ Update worktops and plinths….").arg(qs(s.name));
            break;
        case project::KitchenProblem::CabinetMissing:
            text = tr("“%1” may no longer fit: a cabinet of its run was deleted (%2).").arg(qs(s.name), names);
            if (s.adaptable) text += QLatin1Char(' ') + tr("Edit ▸ Update worktops and plinths… can rebuild it.");
            break;
        case project::KitchenProblem::CabinetTurned:
            text = tr("“%1” may no longer fit: a cabinet of its run was turned (%2).").arg(qs(s.name), names);
            break;
        case project::KitchenProblem::Refused:
            text = tr("“%1” no longer fits its cabinets: %2").arg(qs(s.name), engineText(s.message));
            break;
        case project::KitchenProblem::NoStoredSettings:
        case project::KitchenProblem::Unreadable: continue;
        }
        rows.push_back({core::Severity::Warning, DiagnosticSource::Generation, "app.kitchen.outdated",
                        text.toStdString(), s.key, {}, s.key});
    }
    return rows;
}

core::Result<void> applyKitchenUpdate(Session& session, const std::set<std::string>& overwrite,
                                      const std::set<std::string>& extend, const std::set<std::string>& adapt) {
    if (auto r = session.execute(project::commands::updateKitchen(overwrite, extend, adapt)); !r) return r.error();
    return {};
}

} // namespace fos::app
