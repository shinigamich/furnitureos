// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// "Convert to panels" (explode): turns a generated furniture item (cabinet, desk, corner
/// cabinet, ... = every project::Item holding a furniture::CabinetDefinition) into a GROUP
/// (group_types.hpp) of free panel items, one per generated part, so every part can be edited,
/// moved, resized or deleted by hand like a panel drawn from scratch.
///
/// EXACTNESS. Every new panel generates exactly the part it replaces: name, role, finished
/// length / width, thickness (= material), material, edge bands, grain, position and rotation
/// in the project frame, contour (as a Custom ContourSpec with numeric vertices and the original
/// rectangle / circle cut-outs), part custom data (glass-pane marker, ...) and every machining
/// operation (as user operations: holes, grooves and pockets; a groove or pocket that the
/// parametric user operations cannot reproduce bit for bit is kept as a free groove / pocket).
/// The conversion re-generates every new panel and compares it with the original part; any
/// difference refuses the whole conversion with a message naming the part and the field, so
/// production (cut list, edge banding, machining, labels) is unchanged by construction.
///
/// What becomes what:
///  * the cabinet item is removed; the panel items take its place in the project order; their
///    item ids are "<cabinet id>.<n>" (n = 1, 2, ... skipping used ids); their PART ids are the
///    original part ids (labels, drawings and joints keep referring to the same parts);
///  * the group takes the cabinet's id and name (so it keeps the cabinet's place in an
///    enclosing group and its assembly drawing edits); it has no parameters;
///  * hardware instances (hinges, handles, connectors, legs, ...) are carried by the first new
///    panel they name (PanelItem::hardware; the first panel when they name none), so the
///    hardware list stays the same; their holes are user operations of the panels;
///  * project joints (joint.hpp) on parts of the cabinet are re-pointed to the new panel items;
///  * bindings of enclosing groups that drove a cabinet parameter cannot drive free panels: they
///    are removed and listed in ExplodeResult::droppedBindings.
/// Units mm; frames as ARCHITECTURE.md (part frame, assembly frame = item placement).
#include "fos/project/commands.hpp"

#include <map>
#include <string>
#include <vector>

namespace fos::project {

/// A binding of an enclosing group that was removed because its target was the converted item.
struct DroppedBinding {
    std::string groupId;
    GroupBinding binding;
    bool operator==(const DroppedBinding&) const = default;
};

/// Outcome of a conversion.
struct ExplodeResult {
    std::string groupId;                         ///< = the converted item's id.
    std::vector<std::string> panelItemIds;       ///< New panel items, in the cabinet's part order.
    std::map<std::string, std::string> itemOfPart; ///< Part id -> new panel item id.
    std::vector<DroppedBinding> droppedBindings;
    int carriedHardware = 0;                     ///< Hardware instances now carried by panels.
    int convertedOperations = 0;                 ///< Machining operations turned into user operations.
};

/// True when `itemId` names a generated (cabinet-definition) item; free panels are already free.
bool canExplode(const Project& project, const std::string& itemId);

/// The free panel item reproducing `part` of an assembly placed at `assemblyPlacement`, with item
/// id `itemId` (the part id is kept). Errors (InvalidArgument naming the part): the material is
/// not in the library or its thickness differs from the part's, the contour cannot be expressed
/// (a cut-out that is neither a circle nor a rounded rectangle, more than four different edge
/// bands on the outline), or the re-generated panel differs from the part (field named).
core::Result<PanelItem> panelFromPart(const domain::Part& part, const geometry::Transform& assemblyPlacement,
                                      const furniture::Libraries& libraries, const std::string& itemId);

/// Converts item `itemId` in place (see the file comment). NotFound for an unknown item,
/// InvalidArgument for a free panel ("already a free panel"), the generator's error when the
/// item cannot be generated, and panelFromPart errors. On error `project` may be partly changed:
/// callers work on a copy (commands::explodeToPanels does).
core::Result<ExplodeResult> explodeItem(Project& project, const std::string& itemId);

namespace commands {

/// explodeItem as ONE undoable command. Label "Convert {0} to panels" ({0} = item id, as the other item commands).
/// Affected: the removed item and every new panel item.
Command explodeToPanels(std::string itemId);

} // namespace commands
} // namespace fos::project
