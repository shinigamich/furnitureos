// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Widget-free logic of the right-click context menus of the 3D view and the project browser:
/// which actions a selection offers (planContextMenu), what a right click selects
/// (contextSelection) and the few commands that have no menu action of their own elsewhere
/// (material / edge bands of the clicked panel, add shelf / divider, paste at a point).
///
/// Every command returned here is ONE project::Command (one undo step) built from the existing
/// project / app commands (setPanelProperties, setPartOverride, setShelfCount, splitSection,
/// mergeItems); nothing here changes the project by itself except pasteItemsAt(), which executes
/// its command on the session. Lengths are mm in the project frame.
#include "fos/app/session.hpp"
#include "fos/core/result.hpp"
#include "fos/geometry/vec.hpp"
#include "fos/project/commands.hpp"
#include "fos/project/edge_banding.hpp"

#include <optional>
#include <string>
#include <vector>

namespace fos::app {

/// One entry of a context menu. The GUI maps each to an existing action or dialog.
enum class ContextAction {
    Properties,        ///< Show and focus the Properties panel.
    EditSize,          ///< Focus the size field in the Properties panel (panel length / cabinet width).
    Rename,            ///< Inline rename (F2).
    Move,              ///< Move / rotate… dialog.
    Rotate90,          ///< Rotate 90° about Z.
    Copy,
    Cut,
    Paste,             ///< Paste (in the 3D view: at the clicked point on the floor).
    Duplicate,
    MirrorCopy,        ///< Submenu: mirror across X / Y / Z.
    Array,             ///< Array… dialog.
    Delete,
    Material,          ///< Submenu: project materials (panel or cabinet part).
    EdgeBands,         ///< Submenu: all / none / per side (panel or cabinet part).
    CloseEdges,        ///< Submenu: band the open edges (visible / all) of the selection with a band.
    Machining,         ///< Panel machining dialog (free panels only).
    ConnectNeighbours, ///< Connect panels… dialog.
    Group,
    Ungroup,
    Hide,
    Isolate,
    ShowAll,           ///< Only offered while something is hidden or isolated.
    Interior,          ///< Interior tab of the cabinet inspector.
    AddShelf,          ///< One more adjustable shelf in an undivided cabinet interior.
    AddDivider,        ///< Divides an undivided cabinet interior into two columns.
    PanelsBetween,     ///< "Shelves / partitions between…" for two free panels with a gap (distribute_panels.hpp).
    ConvertToPanels,   ///< "Convert to panels": the generated item becomes a group of free panels.
    SaveAsComponent,
    DrawPanelHere,     ///< Starts the Draw panel tool.
    AddFromTemplate,   ///< Submenu: cabinet templates.
    ZoomExtents,
    SelectAll,
};

/// What was right-clicked, after contextSelection() was applied.
enum class ContextTargetKind {
    Empty,       ///< Nothing selected (empty space).
    Panel,       ///< One free panel item.
    CabinetPart, ///< One part of a cabinet (the cabinet is the item the item actions act on).
    Cabinet,     ///< One cabinet item (no single part).
    Items,       ///< Several items (or several parts).
};

/// Inputs of planContextMenu().
struct ContextQuery {
    bool clipboardHasItems = false; ///< The system clipboard holds FurnitureOS items.
    bool viewHasHidden = false;     ///< ViewVisibility::active() of the 3D view.
};

/// Ordered menu content. `separators` holds indices into `actions` before which a separator goes.
struct ContextMenuPlan {
    ContextTargetKind kind = ContextTargetKind::Empty;
    std::string itemId; ///< Primary item (empty for Empty).
    std::string partId; ///< CabinetPart / Panel: the part the material / edge actions change.
    std::string slot;   ///< CabinetPart: slot of the part in the cabinet ("side.left").
    std::vector<ContextAction> actions;
    std::vector<std::size_t> separators;
    bool has(ContextAction a) const;
};

/// The menu for the current session selection. Availability rules:
///  * always: SelectAll when the project has items, Paste when the clipboard has items,
///    ShowAll while something is hidden;
///  * Empty: DrawPanelHere, AddFromTemplate, ZoomExtents;
///  * any selected item: Properties, Move, Rotate90, Copy, Cut, Duplicate, MirrorCopy, Array,
///    Delete, Group, Hide, Isolate, ConnectNeighbours; Ungroup when contextGroup() exists;
///  * exactly one item: Rename, EditSize, SaveAsComponent (cabinets and panels);
///  * Panel / CabinetPart: Material (project has materials), EdgeBands (always: "none" works
///    without bands); Machining only for a free panel;
///  * any selected item: CloseEdges when the project has edge bands;
///  * exactly two free panel items with a gap between them: PanelsBetween;
///  * Cabinet / CabinetPart of an ordinary cabinet (not a desk or appliance gap): Interior;
///    AddShelf / AddDivider when the interior root is an undivided section without a hanging
///    rail or inner drawers; ConvertToPanels when exactly one item is selected.
ContextMenuPlan planContextMenu(const Session& session, const ContextQuery& query);

/// Selection established by a right click on `partId` (empty = empty space): a click on a selected
/// part, or on an item of a multi-selection, keeps the selection (so it can be acted on as a
/// whole); otherwise a click on a part of a cabinet selects that part (its cabinet becomes the
/// item the item actions act on), a click on a free panel selects the panel item, and empty space
/// clears the selection.
Selection contextSelection(const Session& session, const std::string& partId);

/// Edge-band change of the context menu.
struct EdgeBandChange {
    enum class Scope { All, One };
    Scope scope = Scope::All;
    domain::EdgeSide side = domain::EdgeSide::L1; ///< Scope::One only.
    std::optional<std::string> bandId;            ///< nullopt = raw edge (no band).
};

/// Material of the plan's panel: setPanelProperties for a free panel, setPartOverride (material
/// override, edges kept) for a cabinet part. NotFound for an unknown material or item;
/// InvalidArgument when the plan has no panel target.
core::Result<project::Command> contextMaterialCommand(const project::Project& project, const ContextMenuPlan& plan,
                                                      const std::string& materialId);
/// Edge bands of the plan's panel (as contextMaterialCommand; a cabinet part gets explicit edge
/// overrides, so "raw" stays raw even where the cabinet rule would band). NotFound for an unknown band.
core::Result<project::Command> contextEdgeBandCommand(const project::Project& project, const ContextMenuPlan& plan,
                                                      const EdgeBandChange& change);
/// Targets of "Close with edge band" for the session selection: the selected parts (each with its
/// item) when parts are selected, otherwise every selected item as a whole.
std::vector<project::EdgeTarget> edgeTargets(const Session& session);
/// commands::bandOpenEdges(edgeTargets(session), bandId, filter).
core::Result<project::Command> closeEdgesCommand(const Session& session, const std::string& bandId,
                                                 project::EdgeFilter filter);

/// setShelfCount(root, shelfCount + 1) of cabinet `itemId`. InvalidArgument when the interior
/// root is divided or holds a hanging rail / inner drawers (the shelf would have no defined place).
core::Result<project::Command> addShelfCommand(const project::Project& project, const std::string& itemId);
/// splitSection(root, Vertical, two equal columns) of cabinet `itemId`; same preconditions.
core::Result<project::Command> addDividerCommand(const project::Project& project, const std::string& itemId);

/// Pastes clipboard text (item_clipboard.hpp) as ONE undo step so that the minimum corner of the
/// pasted items' union box lands at (point.x, point.y) with its height unchanged, and selects the
/// pasted items. Returns their ids.
core::Result<std::vector<std::string>> pasteItemsAt(Session& session, const std::string& text, geometry::Vec3 point);

} // namespace fos::app
