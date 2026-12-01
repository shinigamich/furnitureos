// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Per-panel control of free panel items (project::PanelItem): properties (name, role, material,
/// edge bands, grain) and USER MACHINING OPERATIONS (panel_operation.hpp): expansion into
/// domain operations, structural checks, validation through machining::validateOperations,
/// copying to panels of the same size, mirroring across the panel centre, and the undoable
/// commands of all of these.
///
/// Units mm; positions in face coordinates of the finished part (fos/domain/operation.hpp).
#include "fos/core/diagnostic.hpp"
#include "fos/project/commands.hpp"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace fos::project {

/// Extent of `face` of a finished part of length x width x thickness: (u extent, v extent) =
/// A/B (L, W), L1/L2 (L, T), W1/W2 (W, T), mm.
geometry::Vec2 panelFaceExtent(domain::Face face, double length, double width, double thickness) noexcept;

/// Structural check of user operations, independent of the panel size: ids non-empty and unique,
/// at most kMaxPanelOperations entries, every number finite, sizes / diameters / pitch > 0, blind
/// depths > 0, hole-row count in 1 ..= kMaxHoleRowCount, groove start != end (when not full
/// length), pocket corner radius in [0, min(sizeU, sizeV) / 2]. InvalidArgument naming the
/// operation id and the value. Geometric fit (out of bounds, too deep, collisions) is NOT checked
/// here: that is machining::validateOperations on the generated part (panelOperationDiagnostics).
core::Result<void> checkPanelOperations(const std::vector<PanelOperation>& operations);

/// Domain operations of `operations` for a finished part of the given size, in list order (a hole
/// row expands into its holes in row order). Ids "<partId>/op.user.<id>" (hole rows:
/// "<partId>/op.user.<id>.<k>", k = 1..count), source "user", note = PanelOperation::note.
/// Pockets get the counter-clockwise rectangle (u, v), (u + sizeU, v), (u + sizeU, v + sizeV),
/// (u, v + sizeV). Errors: checkPanelOperations.
core::Result<std::vector<domain::Operation>> expandPanelOperations(const std::vector<PanelOperation>& operations,
                                                                   const domain::PartId& partId, double length,
                                                                   double width, double thickness);

/// Applies the grain override and appends the expanded user operations to `part` (the part
/// generated for `item`; resolve() calls this). Errors: expandPanelOperations.
core::Result<void> applyPanelUserData(const PanelItem& item, domain::Part& part);

/// The generated part of panel item `itemId` with the user data applied (only this item is
/// generated). NotFound / InvalidArgument when the item is missing or is not a panel; generation
/// errors are returned unchanged.
core::Result<domain::Part> panelPart(const Project& project, const std::string& itemId);

/// machining::validateOperations of the panel's part generated with `operations` in place of its
/// stored user operations (all operations of the part are checked, so conflicts with generated
/// operations are reported too). Errors: as panelPart, and checkPanelOperations.
core::Result<core::Diagnostics> panelOperationDiagnostics(const Project& project, const std::string& itemId,
                                                          const std::vector<PanelOperation>& operations);

/// Mirror plane through the panel centre: Length = the plane x = L/2 (u along the length flips,
/// faces W1 and W2 swap); Width = the plane y = W/2 (faces L1 and L2 swap).
enum class MirrorPlane { Length, Width };

/// The operations mirrored across `plane` for a part of the given finished size. Ids and notes are
/// kept. Hole rows keep their pitch and count (the first hole becomes the mirrored image of the
/// last one when the row runs across the plane); grooves measured from an edge measure from the
/// opposite edge; pockets keep their size.
std::vector<PanelOperation> mirrorPanelOperations(const std::vector<PanelOperation>& operations, MirrorPlane plane,
                                                  double length, double width, double thickness);

/// First free id "u<N>" (N = 1, 2, ...) not used by `operations`.
std::string nextPanelOperationId(const std::vector<PanelOperation>& operations);

/// Editable properties of a panel item. `edges` indexed by domain::EdgeSide (nullopt = raw edge);
/// `grain` nullopt = automatic (PanelItem::grain).
struct PanelProperties {
    std::string name;
    domain::PartRole role = domain::PartRole::Generic;
    domain::MaterialId material;
    std::array<std::optional<domain::EdgeBandId>, 4> edges{};
    std::optional<domain::GrainDirection> grain;
    bool operator==(const PanelProperties&) const = default;
};

/// Current properties of a panel item.
PanelProperties panelProperties(const PanelItem& item);

/// How copyPanelOperations treats the target's own user operations.
enum class CopyMode { Replace, Append };

namespace commands {

/// Sets name, role, material, edge bands and grain of panel item `itemId`. The panel is generated
/// with the new properties first: an unknown material, an unknown edge band id or an empty name
/// fails and changes nothing. mergeKey empty.
Command setPanelProperties(std::string itemId, PanelProperties properties);

/// Replaces the user operations of panel item `itemId` (checkPanelOperations; geometric conflicts
/// are reported by validation, not refused).
Command setPanelOperations(std::string itemId, std::vector<PanelOperation> operations);

/// Copies the user operations of panel `sourceItemId` to every target panel. Every target must be a
/// panel item whose finished length, width and thickness equal the source's within
/// core::kLengthEps (InvalidArgument naming the target and both sizes otherwise). Append renames
/// clashing ids with nextPanelOperationId. One undoable step for all targets.
Command copyPanelOperations(std::string sourceItemId, std::vector<std::string> targetItemIds, CopyMode mode);

/// Mirrors the user operations of panel `itemId` across `plane` (mirrorPanelOperations with the
/// panel's generated finished size).
Command mirrorPanelOperations(std::string itemId, MirrorPlane plane);

} // namespace commands
} // namespace fos::project
