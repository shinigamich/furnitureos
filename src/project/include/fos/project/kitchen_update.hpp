// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Following later cabinet edits: worktops and plinths REMEMBER the request they were built
/// with, so they can be rebuilt over their cabinets ("Update worktops and plinths") or changed
/// ("Edit worktop"). All lengths are mm.
///
/// STORED RECORD. addWorktop / addPlinth write it into every generated item under the optional
/// item key "kitchenBuild" (Item::extra). Programs that do not know the key keep it, like any
/// unknown item key; no file version change. It holds the request (with the material and band
/// ids that were actually used), the ids and names of the pieces, fingerprints of the pieces as
/// generated (to notice later hand edits) and the orientation of every cabinet. A piece whose id
/// is not listed in its own record (a copy made by hand) is ignored.
///
/// CUT-OUTS follow the cabinet their centre lies over (same distance from its middle), so a sink
/// stays over the sink cabinet when cabinets are added, resized or swapped. A cut-out over a joint
/// or a gap keeps its distance from the left end of the run.
///
/// CABINETS BESIDE THE RUN are reported (`neighbours`) and covered only when the caller names the
/// build in `extend`: same direction, touching the run, not covered by another worktop / plinth,
/// and accepted by the builder (e.g. the same height for a worktop).
///
/// DELETED CABINETS. A build that lost a cabinet is only rebuilt when the caller names it in
/// `adapt`: over the remaining cabinets and over the cabinets now standing in the place of the
/// deleted ones (`replacements`: under the old pieces, same direction and row, not covered by
/// another build). A cut-out over a deleted cabinet moves to its replacement, or is left out
/// (`lostCutouts`).
///
/// NOT UPDATABLE (never guessed): items without a record (made before this feature), a run (or a
/// side of an L) without any cabinet left, a cabinet that was turned since, or a request the
/// builder now refuses. The top or plinth is then left exactly as it is.
///
/// HAND EDITS. A piece whose size / position parameters, shape, machining, material or edges,
/// or placement differ from what was generated (or that was deleted) is only overwritten when
/// the caller names it. Renamed pieces keep their names and are not hand edits. Moving a piece
/// together with its cabinets is not a hand edit either.
#include "fos/project/commands.hpp"
#include "fos/project/plinth.hpp"
#include "fos/project/worktop.hpp"

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace fos::project {

inline constexpr const char* kKitchenBuildKey = "kitchenBuild";

enum class KitchenKind { Worktop, Plinth };

/// What was changed by hand on one piece.
struct KitchenHandEdit {
    std::string itemId;
    std::string name;
    bool deleted = false;
    bool size = false;      ///< Size or position parameters.
    bool shape = false;     ///< Contour, cut-outs or bend.
    bool machining = false; ///< Drilling / milling operations or fittings.
    bool other = false;     ///< Material, edge banding, grain.
    bool moved = false;     ///< Placed somewhere else than it was built (and not with the cabinets).
};

enum class KitchenProblem {
    None,
    NoStoredSettings, ///< Made before the settings were stored (or made by hand).
    Unreadable,       ///< The stored record cannot be read.
    CabinetMissing,   ///< `cabinets` names the deleted ones.
    CabinetTurned,    ///< `cabinets` names the turned ones.
    Refused,          ///< The builder refuses now; `message` says why.
};

/// One piece before and after; a length of 0 = the piece does not exist on that side.
struct KitchenPieceChange {
    std::string itemId;
    std::string name;
    double oldLength = 0, newLength = 0;
    double oldDepth = 0, newDepth = 0; ///< Part width (worktop depth, plinth height).
};

struct KitchenBuildStatus {
    std::string key; ///< Id of the first existing piece; names the build in updateKitchen.
    KitchenKind kind = KitchenKind::Worktop;
    std::vector<std::string> pieceIds; ///< Existing pieces.
    std::string name;                  ///< Name of the request.
    KitchenProblem problem = KitchenProblem::None;
    std::vector<std::string> cabinets; ///< Names (CabinetMissing: ids) for the problem.
    std::string message;               ///< English text of the problem.
    bool adaptable = false; ///< CabinetMissing: `pieces` shows what `adapt` in updateKitchen would build.
    std::vector<std::string> replacements; ///< "Name (id)" of cabinets in the place of deleted ones.
    int lostCutouts = 0; ///< Cut-outs over deleted cabinets that `adapt` leaves out.
    std::string refusal; ///< CabinetMissing and not adaptable: why the rest cannot be covered (may be empty).
    std::vector<std::string> neighbours; ///< "Name (id)" of cabinets beside the run it could also cover.
    bool changed = false;              ///< Rebuilding would change the pieces.
    std::vector<KitchenPieceChange> pieces; ///< Old and new pieces (problem == None or adaptable).
    std::vector<KitchenHandEdit> handEdits;
    core::Diagnostics notes; ///< Notes of the rebuilt plan.
};

/// Every worktop and plinth of the project, in item order: the builds with a record, and one
/// entry (NoStoredSettings) per worktop / plinth panel without one. Builds whose key is in `extend`
/// are planned over their `neighbours` too.
std::vector<KitchenBuildStatus> planKitchenUpdate(const Project& project, const std::set<std::string>& extend = {});

/// The stored request of the build `itemId` belongs to; deleted cabinets are left out or replaced
/// as described above when some of the run is left.
struct StoredKitchenBuild {
    KitchenKind kind = KitchenKind::Worktop;
    std::string key;
    std::vector<std::string> pieceIds; ///< Existing pieces.
    std::optional<WorktopRequest> worktop;
    std::optional<PlinthRequest> plinth;
    std::vector<KitchenHandEdit> handEdits;
};
/// Errors (NotFound / InvalidArgument): no such item, no stored settings, an unreadable record.
core::Result<StoredKitchenBuild> storedKitchenBuild(const Project& project, const std::string& itemId);

/// The project without the listed items (to plan a replacement under the same ids).
Project withoutItems(const Project& project, const std::vector<std::string>& itemIds);

namespace commands {
/// One undo step: rebuilds every build that is updatable and changed. Builds with hand edits
/// are only rebuilt when their key is in `overwrite` (then also if the cabinets are unchanged).
/// Builds in `extend` also cover their neighbours; builds that lost a cabinet are only rebuilt when
/// their key is in `adapt`. Error when there is nothing to rebuild; the project is unchanged on any error.
Command updateKitchen(std::set<std::string> overwrite = {}, std::set<std::string> extend = {},
                      std::set<std::string> adapt = {});
/// One undo step: replaces the pieces of the build `itemId` belongs to by those of `request`
/// (hand edits are replaced too; ask first, see storedKitchenBuild).
Command replaceWorktop(std::string itemId, WorktopRequest request);
} // namespace commands

namespace detail {
/// Writes the record into the items of a fresh plan.
void stampWorktop(const Project& project, const WorktopRequest& request, const WorktopPlan& plan,
                  std::vector<Item>& items);
void stampPlinth(const Project& project, const PlinthRequest& request, const PlinthPlan& plan,
                 std::vector<Item>& items);
} // namespace detail

} // namespace fos::project
