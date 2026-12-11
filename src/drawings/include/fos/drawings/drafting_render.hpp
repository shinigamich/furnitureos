// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/drawings/drafting.hpp"
#include "fos/drawings/render.hpp"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

/// Rendering of a DraftSheet (drafting.hpp) into a Sheet of paper-space primitives: frame and
/// title block (makeSheet), the placed model views regenerated from the model, view labels,
/// notes and the user entities. The result also carries what an editor needs: view placements
/// and projections (to resolve anchors), snap geometry and per-entity state (stale anchors,
/// measured dimension values).
namespace fos::drawings {

struct DraftRenderOptions {
    DrawingStyle style;           ///< Sizes of generated annotations (auto dimensions).
    TitleBlockLabels labels;      ///< Title-block captions.
    CalibrationOptions calibration{CalibrationKind::None};
    Margins margins;
    std::string notesLabel = "Notes"; ///< Heading of the notes block (empty = no heading).
    /// Appended to the text of a dimension whose anchors could not all be resolved ("764 ?").
    std::string staleMarker = " ?";
    double viewLabelHeight = 3.5; ///< Paper mm.
    int dimensionDecimals = core::kDisplayDecimals;
    EskdTitleLabels eskdLabels;  ///< Captions of TitleBlockStyle::Eskd sheets.
    PartDrawingLabels partLabels; ///< Notes of Part views.
    /// Mass (kg) of one part for the ESKD mass column of a single-part sheet; nullopt (or no
    /// function) = unknown, the column stays empty. The drawings module never estimates a mass.
    std::function<std::optional<double>(const domain::Part&)> partMassKg;
};

/// Part of a placed view, as needed to resolve DraftAnchor points.
struct DraftPartFrame {
    Vec3 size;                     ///< L, W, T (mm).
    geometry::Transform toViewFrame; ///< Part frame -> frame of the view's subject (explode offset included).
};

/// A placed view after generation.
struct RenderedSheetView {
    std::string id;
    SheetViewKind kind = SheetViewKind::Front;
    ViewPlacement placement;
    Rect2 paperBounds;    ///< Geometry, generated annotations and label, paper mm (empty when failed).
    bool ok = false;      ///< False: the view could not be generated (`problem` says why).
    std::string problem;
    ViewBasis basis;      ///< Orthographic kinds.
    IsoDirection direction = IsoDirection::FrontLeft; ///< Pictorial kinds.
    std::map<std::string, DraftPartFrame> parts; ///< By part id.

    /// View coordinates (model mm) of a point of the subject frame.
    Vec2 project(Vec3 p) const noexcept;
};

/// Snap geometry in paper mm. View geometry has viewId + partId (partId may be empty);
/// user geometry has entityId and, for exact end points, the anchors of those points.
struct SnapSegment {
    Vec2 a, b;
    std::string viewId, partId, entityId;
    std::optional<DraftAnchor> anchorA, anchorB;
};
struct SnapCircle {
    Vec2 center;
    double radius = 0;
    bool full = true;            ///< Circle; false = arc from startDeg to endDeg (ccw).
    double startDeg = 0, endDeg = 360;
    std::string viewId, partId, entityId;
    std::optional<DraftAnchor> centerAnchor;
};

/// Value of a dimension as drawn.
struct DimensionMeasure {
    double value = 0;       ///< Model mm (linear, radius, diameter) or degrees (angular).
    bool angle = false;
    bool stale = false;     ///< At least one anchor could not be resolved: last known points used.
    /// Pictorial view and not an aligned dimension between two anchored points: the value is
    /// the picture distance / scale, NOT a true model length (reported by the renderer).
    bool notTrueLength = false;
    std::string problem;    ///< Why stale / not true length (English).
};

/// State of one user entity after rendering.
struct DraftEntityState {
    std::string id;
    bool visible = true;   ///< Its layer is visible.
    bool stale = false;    ///< An anchored point could not be resolved.
    std::string problem;
    std::optional<DimensionMeasure> measure; ///< Dimensions only.
    Rect2 bounds;          ///< Paper box of its primitives.
};

struct DraftSheetRender {
    Sheet sheet;
    /// Parallel to sheet.primitives: layer id of the user entity a primitive belongs to, empty
    /// for sheet furniture and model views.
    std::vector<std::string> primitiveLayers;
    std::vector<RenderedSheetView> views;     ///< Order of DraftSheet::views.
    std::vector<SnapSegment> segments;
    std::vector<SnapCircle> circles;
    std::vector<DraftEntityState> entities;   ///< Order of DraftSheet::entities.
    /// Generator diagnostics of the views, then "drawings.drafting.view_failed",
    /// "drawings.drafting.stale_anchor", "drawings.drafting.not_true_length",
    /// "drawings.drafting.view_missing" (dimension refers to a removed view).
    core::Diagnostics diagnostics;

    const RenderedSheetView* findView(std::string_view viewId) const noexcept;
    const DraftEntityState* findEntity(std::string_view entityId) const noexcept;
};

/// Renders sheet `sheetIndex` of `doc` (sheet n of N in the title block = index + 1 of
/// doc.sheets.size()). Views are generated from `model` (assembly ids = project item ids).
/// A view that cannot be generated (missing assembly, nothing drawable, bad explode factor)
/// is skipped with an Error diagnostic; anchors to it become stale. Entities on hidden layers
/// produce no primitives and no snap geometry. Fails (InvalidArgument) for a bad sheet index
/// or paper (makeSheet), never because of the model.
core::Result<DraftSheetRender> renderDraftSheet(const DraftDocument& doc, std::size_t sheetIndex,
                                                const domain::Model& model, const DraftRenderOptions& options = {});

/// Paper position of an anchor (nullopt + `problem` when its view or part is gone).
std::optional<Vec2> resolveAnchor(const DraftAnchor& anchor, const DraftSheetRender& render,
                                  std::string* problem = nullptr);
/// The resolved paper position of a point: its anchor when resolvable, otherwise `paper`.
Vec2 resolvedPoint(const DraftPoint& point, const DraftSheetRender& render) noexcept;
/// Anchor of the paper point `paper` on part `partId` of rendered view `view`: the fractions
/// f of the part box whose projection is `paper` and that are nearest to the box centre
/// (minimum-norm solution of the 2 x 3 projection; components within 1e-6 of 0, 0.5 or 1 are
/// snapped to it). nullopt when the part is not in the view or degenerate in the view plane.
std::optional<DraftAnchor> anchorAt(const RenderedSheetView& view, const std::string& partId, Vec2 paper);
/// Measures a dimension against the rendered sheet (see DraftDimension).
DimensionMeasure measureDimension(const DraftDimension& dim, const DraftSheetRender& render);
/// Text of a dimension: override, or formatted value ("764", "R 25", "Ø 50", "90°", ordinate
/// "350", level formatLevel()), plus `staleMarker` when stale.
std::string dimensionLabel(const DraftDimension& dim, const DimensionMeasure& m, const DraftRenderOptions& options);
/// Signed level value `mm` (model mm above the base) as written on an ESKD level mark: always
/// with a sign, "±" for zero after rounding. Metres: 3 decimals and a decimal comma ("+0,720",
/// "-1,050", "±0,000"); millimetres: the sign and formatLength(|mm|, decimals), like the other
/// dimensions ("+720", "-350.5", "±0").
std::string formatLevel(double mm, DraftLevelUnit unit, int decimals = core::kDisplayDecimals);

/// Updates the stored `paper` position of every anchored point of the sheet that resolves,
/// so that a later stale render shows the last valid positions. Returns the number changed.
std::size_t refreshAnchorPositions(DraftSheet& sheet, const DraftSheetRender& render);
/// Moves an entity by `delta` paper mm. Anchored points are detached (anchor cleared) at their
/// resolved position + delta.
void translateEntity(DraftEntity& entity, Vec2 delta, const DraftSheetRender& render);

/// Model-free sheet export helper: all primitives of the render (paper mm, 1:1) as DXF via
/// toDxf(); the sheet layout at paper scale, so model lengths are paper lengths / view scale.
std::string draftSheetToDxf(const DraftSheetRender& render);

} // namespace fos::drawings
