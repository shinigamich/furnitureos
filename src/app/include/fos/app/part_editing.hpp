// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Hand editing of single parts (widget-free): the 3D selection modes "Select: Items | Parts |
/// Edges", what a click or a rubber band selects in each mode, "Convert to panels" of a
/// generated item (project/explode.hpp) on the session, and the face edits of Edges mode
/// (push/pull of a narrow edge face = resize, drag of a board face = move the panel along its
/// normal), all ONE undo step each. Units mm, project frame.
#include "fos/app/session.hpp"
#include "fos/app/tools3d_edit.hpp"
#include "fos/project/explode.hpp"

#include <QString>

#include <optional>
#include <string>
#include <vector>

namespace fos::app {

/// What a click in the 3D view picks.
enum class SelectMode {
    Items, ///< Whole items; an item inside a group selects every item of its outermost group.
    Parts, ///< The part under the cursor: a free panel (also inside a group) or one part of a cabinet.
    Edges, ///< Faces / edges of parts: hover highlight, push/pull and move of single panels.
};

/// Items -> Parts -> Edges -> Items (the Tab key of the Select tool).
SelectMode nextSelectMode(SelectMode mode) noexcept;
/// Translated name ("Items", "Parts", "Edges").
QString selectModeText(SelectMode mode);

/// `itemIds` with every item replaced by all items of its outermost group (order kept, no
/// duplicates). Ungrouped items stay as they are.
std::vector<std::string> withWholeGroups(const project::Project& project, const std::vector<std::string>& itemIds);

/// Selection after a left click on part `partId` (empty = empty space) in `mode` (Ctrl = `additive`):
///  * empty space: cleared (kept when additive);
///  * Items: the item, or its whole outermost group; additive toggles them in the multi-selection;
///  * Parts / Edges: the part and its item (a free panel inside a group is selected alone);
///    additive toggles the part within the same cabinet, otherwise the item in the multi-selection.
Selection clickSelection(const Session& session, SelectMode mode, const std::string& partId, bool additive);

/// Screen-space box (logical pixels) of one generated part, by part id.
struct ScreenPart {
    std::string partId;
    geometry::Vec2 min, max;
};
/// Parts selected by a rubber band from `from` to `to` (pixels): window mode (dragged left to
/// right) = the whole part inside, crossing mode = touching; in the order of `parts`.
std::vector<std::string> boxSelectParts(const std::vector<ScreenPart>& parts, geometry::Vec2 from, geometry::Vec2 to);
/// Selection for the parts hit by a rubber band in `mode`: Items = their items with whole groups;
/// Parts / Edges = free panels as items, the parts of ONE cabinet as its part selection (parts of
/// further cabinets select those cabinets as items). Additive adds the current items first.
Selection boxSelection(const Session& session, SelectMode mode, const std::vector<std::string>& partIds,
                       bool additive);

/// The template part the user is trying to edit: the selection is part(s) of one generated item
/// (cabinet, desk, ...) and nothing else. nullopt otherwise.
struct TemplatePart {
    std::string itemId;
    std::string partId; ///< The first selected part.
};
std::optional<TemplatePart> selectedTemplatePart(const Session& session);

/// Item "Convert to panels" applies to: the selected generated item (also through one of its parts);
/// empty when the selection has no such item.
std::string convertibleSelection(const Session& session);

/// Executes project::commands::explodeToPanels(itemId) (one undo step) and keeps the selection on
/// the same parts: selected parts of the item become their panel items; a selected whole item
/// becomes all its panels. Returns what the conversion produced (computed on a copy first).
core::Result<project::ExplodeResult> convertToPanels(Session& session, const std::string& itemId);
/// Status text of a conversion: "Converted to 9 panels (24 operations, 5 fittings kept)", plus the
/// removed bindings of enclosing groups.
QString convertReport(const project::ExplodeResult& result);

// --- Edges mode -----------------------------------------------------------------------------

/// What dragging a face of a free panel does.
enum class FaceEditKind {
    Resize, ///< A narrow edge face: push/pull (pushPullTarget / pushPullCommand).
    Move,   ///< A board face (or any face with `forceMove`): moves the panel along the face normal.
};

struct FaceEdit {
    FaceEditKind kind = FaceEditKind::Move;
    std::string itemId;
    std::string partId;
    geometry::Vec3 normal;              ///< Outward normal, project frame (unit, axis-aligned).
    std::optional<PushPullTarget> resize; ///< Resize only.
    /// Resize: current length / width; Move: the coordinate of the face plane along its axis.
    double value = 0;
    double thickness = 0;               ///< Part extent along the normal, mm.
};

/// Face edit for a picked face. InvalidArgument naming the item for a part of a generated item
/// ("convert to panels to edit it freely") and the pushPullTarget errors of edge faces.
core::Result<FaceEdit> faceEditTarget(const project::Project& project, const PickedFace& face, bool forceMove);
/// ONE command: Resize = pushPullCommand(distance); Move = translate the panel by normal * distance
/// (group membership and the other panels stay). InvalidArgument for a zero / non-finite distance.
core::Result<project::Command> faceEditCommand(const project::Project& project, const FaceEdit& edit,
                                               double distance);
/// Hover / selection label of a face: "<part>: 720 × 560 × 18 mm · face 560 × 18" for an edge
/// face, "… · board face, x = 0" for a board face.
QString faceDescription(const project::Resolved& resolved, const PickedFace& face);

} // namespace fos::app
