// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// View-model of Edit > Add worktop… (project/worktop.hpp, project README section 4c): the
/// cabinet checklist, the material / front band choices, the live preview text from
/// project::planWorktop and the undoable apply (project::commands::addWorktop, one undo step).
/// All geometry, joints and cut-out rules are the project module's; nothing is computed here
/// beyond formatting. Lengths are mm.
#include "fos/app/cabinet_run_form.hpp"
#include "fos/app/diagnostics_rows.hpp"
#include "fos/project/kitchen_update.hpp"
#include "fos/project/worktop.hpp"

#include <QString>
#include <QStringList>

#include <set>
#include <string>
#include <vector>

namespace fos::app {

class Session;
struct Selection;

/// The cabinet checklist (cabinet_run_form.hpp, shared with Edit > Add plinth…).
using WorktopCabinetRow = CabinetRunRow;
inline std::vector<WorktopCabinetRow> worktopCabinetRows(const project::Project& project, const Selection& selection) {
    return cabinetRunRows(project, selection);
}

/// One entry of the material or band combo; `id` empty = the engine's automatic choice.
using WorktopChoice = FormChoice;
/// "Generic placeholder (38 mm)" (id empty, the engine adds kGenericWorktopMaterial unless
/// it is already in the library) followed by the library materials in library order,
/// "Name — 38 mm (id)". The generic material itself is listed once, as the first entry.
std::vector<WorktopChoice> worktopMaterialChoices(const project::Project& project);
/// "Automatic" (id empty: first library band covering the thickness, else a generic
/// placeholder) followed by the library bands, "Name — 2 × 45 mm (id)".
std::vector<WorktopChoice> worktopBandChoices(const project::Project& project);

/// Translated "Sink" / "Hob", and both kinds in display order.
QString worktopCutoutKindTitle(project::WorktopCutoutKind kind);
const std::vector<project::WorktopCutoutKind>& worktopCutoutKinds();

/// Unused worktop item id "worktop<n>" (n = 1, 2, ...): no item has that id or an id
/// starting with "worktop<n>." (the ids of the pieces of a split top).
std::string nextWorktopId(const project::Project& project);

/// Engine defaults (WorktopRequest{}) with a free id, a unique name ("Worktop", "Worktop 2",
/// ...) and `itemIds` (first = reference cabinet).
project::WorktopRequest defaultWorktopRequest(const project::Project& project, std::vector<std::string> itemIds);

/// Result of planning the current form values.
struct WorktopPreview {
    bool ok = false;
    QString text;  ///< Multi-line summary when ok; empty otherwise.
    QString error; ///< The engine's refusal message (English, from the core) when not ok.
    std::vector<std::string> pieceIds; ///< Item ids the command will add, left to right.
    double middleX = 0; ///< Middle of the worktop as a cut-out centre x (from the run start).
};
/// Runs project::planWorktop and formats total length / depth / thickness, the pieces with
/// their lengths, the joint positions (from the left end) and the engine notes with their
/// severity.
WorktopPreview worktopPreview(const project::Project& project, const project::WorktopRequest& request);

/// Executes project::commands::addWorktop (one undo step) and selects the first new piece.
/// Returns the new item ids, left to right; on error the project is unchanged.
core::Result<std::vector<std::string>> applyWorktop(Session& session, const project::WorktopRequest& request);

/// The dialog lists all checked cabinets in `request.itemIds`: those turned differently from
/// the first one are moved to `request.corner->itemIds` (the second run of an L-shaped top; the
/// engine checks the angle). One orientation only: `request.corner` is reset.
void splitWorktopRuns(const project::Project& project, project::WorktopRequest& request,
                      const project::WorktopCorner& cornerValues);

/// The worktop build of the selected item. Errors: nothing selected that is a worktop, no
/// stored settings (translated for the two cases a user meets).
core::Result<project::StoredKitchenBuild> selectedWorktop(const project::Project& project, const Selection& selection);

/// Translated "Changed by hand: <piece> (size, shape, ...)" lines.
QStringList handEditLines(const std::vector<project::KitchenHandEdit>& edits);

/// Executes project::commands::replaceWorktop (one undo step) and selects the first piece.
core::Result<void> applyWorktopEdit(Session& session, const std::string& pieceId, const project::WorktopRequest& request);

/// One worktop or plinth in Edit > Update worktops and plinths.
struct KitchenUpdateRow {
    struct Piece {
        QString name;
        QString before, after; ///< Lengths with unit, or a dash when the piece does not exist there.
    };
    std::string key;
    QString name;
    QString state;       ///< Translated: up to date, will be updated, or why it cannot be.
    bool updatable = false; ///< Differs from its cabinets and can be rebuilt.
    QStringList handEdits;  ///< Non-empty = rebuilt only when the user agrees.
    std::vector<Piece> pieces;
    /// A cabinet of the run was deleted and the rest can be covered: what rebuilding would do (the
    /// text of the box the user must tick). Empty = nothing to agree to.
    QString adapt;
    QStringList neighbours; ///< Cabinets beside the run it could also cover.
};
/// `extend`: keys of the builds planned over their neighbours too.
std::vector<KitchenUpdateRow> kitchenUpdateRows(const project::Project& project,
                                                const std::set<std::string>& extend = {});
/// Warnings for the Diagnostics panel: worktops and plinths that no longer match their cabinets, so
/// that a wrong size is noticed before it is cut, and a note about cabinets beside a run. Pieces changed by hand and pieces without stored
/// settings are not judged. Translated messages.
std::vector<DiagnosticRow> kitchenDiagnosticRows(const project::Project& project);

/// Executes project::commands::updateKitchen (one undo step).
core::Result<void> applyKitchenUpdate(Session& session, const std::set<std::string>& overwrite,
                                      const std::set<std::string>& extend = {}, const std::set<std::string>& adapt = {});

} // namespace fos::app
