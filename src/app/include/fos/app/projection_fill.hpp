// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// bCAD's most used 2D operation, "panel into an opening" (widget-free): the furniture maker
/// clicks inside a gap between panels in a projection view and a panel (or n evenly spaced
/// panels) fills it exactly. Lengths mm in the PROJECT frame; see projection_edit.hpp for views.
///
/// THE OPENING. Around the click point the nearest EDGE-ON parts to the left, right, below and
/// above whose view rectangles overlap the point's row / column bound a view rectangle. Parts
/// seen face-on (backs, doors, a shelf in the top view) are backdrops: they never bound an
/// opening and may lie under the point. The DEPTH range of the opening is the overlap of the
/// four bounding parts' depth ranges (a shelf between two sides gets the sides' depth).
///
/// UNDO. fillOpeningCommand builds ONE command = ONE undo step. Nothing here mutates a project.
#include "fos/app/projection_edit.hpp"

#include <array>
#include <string>
#include <vector>

namespace fos::app {

/// A bounded gap between panels seen in a view.
struct Opening {
    ProjectionView view = ProjectionView::Front;
    geometry::Rect2 rect;                 ///< Clear view rectangle (u, v), mm.
    double depthMin = 0, depthMax = 0;    ///< View depth range common to the four bounding parts (larger = nearer).
    std::array<std::string, 4> partIds;   ///< Bounding part per ViewSide (Left, Right, Bottom, Top).
    std::array<std::string, 4> itemIds;   ///< Their items.
};

/// The opening around `point` (view mm). InvalidArgument: non-finite point; the point lies on an
/// edge-on part ("... is on part X"); the opening is open on the left / right / bottom / top
/// (no bounding part on that side); the bounding parts do not share any depth.
core::Result<Opening> openingAt(const Projection& projection, geometry::Vec2 point);

/// Clear size of the opening for a live hint, mm.
struct OpeningDimensions {
    double width = 0;   ///< Along u.
    double height = 0;  ///< Along v.
    double depth = 0;   ///< Common depth of the bounding parts.
};
core::Result<OpeningDimensions> openingDimensions(const Projection& projection, geometry::Vec2 point);

/// Direction of the new panels' FACES (their normal).
enum class FillOrientation {
    Horizontal,  ///< Shelf: thickness along Z.
    Vertical,    ///< Partition: thickness along X.
    Frontal,     ///< Back / front: thickness along Y (face-on to the Front / Back views).
};

struct FillOptions {
    FillOrientation orientation = FillOrientation::Horizontal;
    int count = 1;                  ///< n panels split the opening into n + 1 equal gaps (1 .. 200).
    std::string materialId;         ///< Empty: material of the first bounding part, else the first library material.
    double frontSetback = 0;        ///< Panel starts this far behind the opening's front (lowest Y), mm.
    double backSetback = 0;         ///< Panel ends this far before the opening's back (highest Y), mm.
    double sideClearance = 0;       ///< Shortens both ends of the panel along X / Z (not its thickness axis), mm.
};

/// The planned fill.
struct FillPlan {
    project::Command command;             ///< One undo step, "Fill opening with {0}".
    std::vector<std::string> newItemIds;  ///< The new free panels, in order along the thickness axis.
    std::string groupId;                  ///< Group the panels join (empty: none).
    Opening opening;
    double thickness = 0;                 ///< Panel thickness, mm.
    double gap = 0;                       ///< Equal gap between panels / bounds along the thickness axis, mm.
};

/// Free panels sized exactly to the opening of `view` at `point` (reusing planRectanglePanel and
/// makePanelItem of panel drawing). Front / back setbacks shorten the panel along Y, the side
/// clearance along X / Z. When all bounding parts' items belong to one group (after Convert to
/// panels) the panels join it. Errors (project unchanged): the openingAt errors; count < 1 or
/// > 200; a negative / non-finite option or point; unknown material (NotFound); count x thickness
/// larger than the opening along the thickness axis ("the opening is 10 mm, thinner than ...");
/// a panel side < 1 mm.
core::Result<FillPlan> fillOpeningCommand(const project::Project& project, const project::Resolved& resolved,
                                          ProjectionView view, geometry::Vec2 point, const FillOptions& options = {});

} // namespace fos::app
