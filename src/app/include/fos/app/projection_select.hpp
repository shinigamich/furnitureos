// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Box selection and STRETCH in a projection view (widget-free core), bCAD / AutoCAD style.
///
/// WINDOW (box dragged left to right): only parts whose view rectangle lies completely inside the
/// box. CROSSING (right to left): parts whose rectangle touches or lies inside the box.
///
/// STRETCH (bCAD "Растянуть"): the user crosses some geometry with a box and gives a move vector.
/// * A free panel completely inside the box MOVES by the vector (moveInViewCommand).
/// * A free panel crossed by the box has each of its edges that lies inside the box moved by the
///   vector (moveEdgeByCommand): a panel whose right end is in the box gets longer / shorter.
///   When both edges of one direction are inside, the panel is moved along it instead.
/// * A cabinet is judged by its OUTLINE: completely inside -> the cabinet moves; crossed -> each
///   outline edge inside the box is moved (the cabinet's width / height / depth changes). The
///   cabinet's generated parts are not stretched individually.
/// Everything is ONE command = ONE undo step.
#include "fos/app/projection_edit.hpp"

#include <string>
#include <vector>

namespace fos::app {

/// Items and parts hit by a selection box, in a deterministic order: parts far to near
/// (Projection::parts order), then cabinet outlines in project order; no duplicates.
struct ProjectionBoxHits {
    std::vector<std::string> itemIds;  ///< Hit items (a cabinet whose outline or a part is hit).
    std::vector<std::string> partIds;  ///< Hit parts (cabinet outlines have no part id).
};

/// Parts / outlines selected by `box` (view mm; any corner order is normalised). `crossing` false =
/// window (completely inside), true = crossing (touching or inside). A cabinet outline counts as
/// its item. An empty or non-finite box selects nothing.
ProjectionBoxHits selectInWindow(const Projection& projection, geometry::Rect2 box, bool crossing);

/// What a stretch changes.
struct StretchPlan {
    project::Command command;                   ///< ONE command, label "Stretch {0}" / "Stretch {0} items".
    std::vector<std::string> movedItemIds;      ///< Items completely inside the box (or moved along an axis).
    std::vector<std::string> stretchedItemIds;  ///< Items with at least one edge moved (resized).
};

/// Stretches the geometry of `view` crossed by `box` by `delta` (view mm), see the file comment.
/// Errors (project unchanged): InvalidArgument for a zero or non-finite delta, an empty or
/// non-finite box, nothing inside the box to move or stretch, and for any affected edge that
/// refuses (read-only edge, resulting size < 1 mm, no material of a new thickness, ...): the
/// message is the edge's own reason and nothing is changed at all.
core::Result<StretchPlan> stretchInViewCommand(const project::Project& project, const project::Resolved& resolved,
                                               ProjectionView view, geometry::Rect2 box, geometry::Vec2 delta);

} // namespace fos::app
