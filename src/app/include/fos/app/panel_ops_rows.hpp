// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// View-model of the panel properties and panel machining editors (project/panel_ops.hpp):
/// operation rows and summaries, new / moved operations, the 2D face preview, size facts and
/// copy targets. Widget-free and testable.
///
/// Frame and units: face coordinates (u, v) of fos/domain/operation.hpp on the finished part,
/// mm. The preview looks at face A or B with u to the right and v up (A and B share (u, v)).
#include "fos/project/panel_ops.hpp"
#include "fos/project/resolve.hpp"

#include <QString>

#include <optional>
#include <string>
#include <vector>

namespace fos::app {

enum class PanelOpKind { Hole, HoleRow, Groove, Pocket };

PanelOpKind panelOpKind(const project::PanelOperation& op) noexcept;
/// Translated kind ("Hole", "Hole row", "Groove", "Pocket" / "Cut-out" for a through pocket).
QString panelOpKindText(const project::PanelOperation& op);
/// Translated face caption: "A (top)", "B (bottom)", "L1 (edge y = 0)", ...
QString panelFaceText(domain::Face face);
/// Translated one-line description with the numbers in mm, e.g. "Ø5 × 13 at (37, 37)",
/// "3 × Ø5 × 13, pitch 32 along u from (37, 37)", "6 × 3, full length along u, 150 from the near edge",
/// "100 × 50, 5 deep, r 6 at (50, 50)".
QString panelOpSummary(const project::PanelOperation& op);

struct PanelOpRow {
    std::string id;
    QString kind, face, summary, note;
};
std::vector<PanelOpRow> panelOpRows(const std::vector<project::PanelOperation>& operations);

domain::Face panelOpFace(const project::PanelOperation& op) noexcept;
/// Reference point of the operation in face coordinates: hole centre, first hole of a row, the
/// pocket's minimum corner; grooves: (start along the axis, centre line across it) in face
/// coordinates (start = 0 for full-length grooves). `faceExtent` = project::panelFaceExtent.
geometry::Vec2 panelOpAnchor(const project::PanelOperation& op, geometry::Vec2 faceExtent) noexcept;
/// Moves the operation so that panelOpAnchor() becomes `at` (a partial groove keeps its length; a
/// full-length groove only moves across; the groove offset is re-measured from its reference edge).
void movePanelOp(project::PanelOperation& op, geometry::Vec2 at, geometry::Vec2 faceExtent) noexcept;

/// New operation with typical values (hole Ø5 × 13; row of 5 holes pitch 32; groove 4 × 8 full
/// length along u; pocket 100 × 50 × 5) on `face`, anchored at `at`, id nextPanelOperationId.
project::PanelOperation newPanelOp(PanelOpKind kind, const std::vector<project::PanelOperation>& existing,
                                   domain::Face face, geometry::Vec2 at, geometry::Vec2 faceExtent);

/// Snaps a face position to the nearest multiple of `grid` mm (grid <= 0: unchanged), clamped
/// to [0, extent].
geometry::Vec2 snapToGrid(geometry::Vec2 at, double grid, geometry::Vec2 faceExtent) noexcept;

// --------------------------------------------------------------------------- preview

struct PreviewCircle {
    geometry::Vec2 centre;
    double radius = 0;
    bool user = false;    ///< From a user operation (source "user").
    bool hidden = false;  ///< Blind hole on the opposite face (drawn dashed).
    bool through = false;
    std::string operationId;
};
struct PreviewPolygon {
    std::vector<geometry::Vec2> points; ///< Closed polygon in face (u, v) of the viewed face.
    bool user = false, hidden = false, through = false;
    std::string operationId;
};
/// Operation on an edge face, drawn as a short bar along that edge of the face view: from / to
/// along the edge (the face's u), `depth` into the panel.
struct PreviewEdgeMark {
    domain::Face face = domain::Face::L1;
    double from = 0, to = 0, depth = 0;
    bool user = false;
    std::string operationId;
};
struct PanelPreview {
    double length = 0, width = 0;          ///< Finished size, mm.
    std::vector<geometry::Vec2> outline;   ///< Finished outline (tessellated contour or rectangle), CCW.
    std::vector<std::vector<geometry::Vec2>> cutouts; ///< Through openings of a contoured panel.
    std::vector<PreviewCircle> circles;
    std::vector<PreviewPolygon> polygons;  ///< Grooves (slot rectangles) and pockets.
    std::vector<PreviewEdgeMark> edgeMarks;
};

/// Everything visible on face `viewFace` (A or B; anything else is treated as A) of `part`:
/// generated and user operations, operations of the opposite face as hidden (through ones
/// visible), edge-face operations as edge marks. Operations of the part only; deterministic order.
PanelPreview panelPreview(const domain::Part& part, domain::Face viewFace);

/// Uniform fit of a panel into a view rectangle: scale (pixels per mm) and offset so that the
/// panel is centred with `margin` pixels free on every side. toView flips v (screen y grows down).
struct PreviewMapping {
    double scale = 1;
    double offsetX = 0, offsetY = 0; ///< Screen position of the face point (0, 0).
    geometry::Vec2 toView(geometry::Vec2 uv) const noexcept;
    geometry::Vec2 toFace(geometry::Vec2 screen) const noexcept;
};
PreviewMapping fitPreview(double length, double width, double viewWidth, double viewHeight, double margin) noexcept;

// --------------------------------------------------------------------- properties

/// Size facts of a generated panel part: finished length × width × thickness and the cut (saw) size
/// (domain::cutSize, minus edge banding), mm; `thicknessFromMaterial` = the material's thickness.
struct PanelSizeFacts {
    double length = 0, width = 0, thickness = 0;
    double cutLength = 0, cutWidth = 0;
    QString finishedText, cutText; ///< "600 × 300 × 18 mm", "596 × 300 mm".
};
PanelSizeFacts panelSizeFacts(const domain::Part& part, const domain::Model& model);

/// Panel items other than `itemId` whose generated part has the same finished size (copy
/// targets of commands::copyPanelOperations), project order.
std::vector<std::string> sameSizePanels(const project::Project& project, const project::Resolved& resolved,
                                        const std::string& itemId);

/// The generated part of a panel item in `resolved` (nullptr when it did not generate).
const domain::Part* panelItemPart(const project::Project& project, const project::Resolved& resolved,
                                  const std::string& itemId);

} // namespace fos::app
