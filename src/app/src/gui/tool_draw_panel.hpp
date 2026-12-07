// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Panel drawing tools.
/// * DrawPanelTool (P): click a face of a part (or the floor) and drag a rectangle (or click two
///   corners); a free panel of the current material grows away from the face. Tab turns the plane
///   (floor / front / side) through the point under the cursor, Space flips the thickness side.
///   Corners snap to part corners, midpoints, edges (of parts away from the plane too) and the
///   grid; narrow edge faces are picked within 6 px; "600x400" Enter gives exact sizes. ONE undo
///   step ("Draw panel").
/// * PanelBetweenTool (B): click two facing parallel faces of two items; a panel fills the gap
///   (panel_tools FillGap), its thickness centred on the second click. Tab cycles orientation.
#include "tool_base.hpp"

#include "fos/app/tools3d_edit.hpp"

#include <optional>
#include <string>

namespace fos::app::gui {

class DrawPanelTool : public ModelingTool {
    Q_OBJECT
public:
    using ModelingTool::ModelingTool;

    QString hint() const override;
    void reset() override;
    /// Starts each use on the plane of the surface under the cursor, thickness not flipped.
    void activated(viewport::ToolContext& ctx) override;

    bool mousePress(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) override;
    bool mouseMove(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) override;
    bool mouseRelease(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) override;
    void hoverLeft(viewport::ToolContext&) override {
        hover_.reset();
        hoverTrack_.reset();
    }
    bool keyPress(viewport::ToolContext& ctx, QKeyEvent& e) override;
    void paintOverlay(viewport::ToolContext& ctx, QPainter& p) override;

    /// "Draw panel here" (right-click menu): anchors the first corner where `ray` meets part
    /// `partId` (its face plane) or, with an empty id, the floor (drawStartFromRay); the next
    /// click or a typed size sets the opposite corner. False when there is no such point.
    bool beginAt(const geometry::Ray3& ray, const std::string& partId);
    /// True while the first corner is set.
    bool anchored() const noexcept { return anchored_; }
    /// Before the first corner: the face highlighted under the cursor (nullopt: floor / none).
    std::optional<PickedFace> hoverFace() const { return hoverTrack_ ? hoverTrack_->face : std::nullopt; }
    /// Before the first corner: the plane a click would draw on.
    std::optional<DrawPlane> hoverPlane() const {
        return hoverTrack_ ? std::optional<DrawPlane>(hoverTrack_->plane) : std::nullopt;
    }
    /// Plane of the panel being drawn (valid while anchored()).
    const DrawPlane& plane() const noexcept { return plane_; }

private:
    /// Plane and snapped point under the cursor (the anchor plane while drawing) and the face
    /// under it (before the first corner).
    struct Track {
        DrawPlane plane;
        PointSnap snap;
        std::optional<PickedFace> face;
        Axis base = Axis::Z; ///< Normal of the surface under the cursor (face or floor).
    };
    std::optional<Track> track(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) const;
    void anchor(const DrawPlane& plane, geometry::Vec3 point);
    void commit(geometry::Vec3 corner);
    void paintPlaneMarker(viewport::ToolContext& ctx, QPainter& p, const Track& t) const;

    std::optional<Axis> planeOverride_; ///< Plane normal chosen with Tab (nullopt: the surface's).
    bool flip_ = false;                 ///< Space: thickness to the other side.
    Axis hoverBase_ = Axis::Z;
    bool anchored_ = false, dragging_ = false;
    QPointF pressPos_;
    DrawPlane plane_;
    geometry::Vec3 anchor_, current_;
    std::optional<PointSnap> hover_;
    std::optional<Track> hoverTrack_;
};

class PanelBetweenTool : public ModelingTool {
    Q_OBJECT
public:
    using ModelingTool::ModelingTool;

    QString hint() const override;
    void reset() override;

    bool mousePress(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) override;
    bool mouseMove(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) override;
    bool keyPress(viewport::ToolContext& ctx, QKeyEvent& e) override;
    void paintOverlay(viewport::ToolContext& ctx, QPainter& p) override;

private:
    /// Face for a click / hover at `pos` (see the definition: big faces before nearby edges).
    std::optional<FacePick> facingPick(viewport::ToolContext& ctx, QPointF pos) const;
    std::optional<PickedFace> first_, hover_;
    std::optional<furniture::PanelOrientation> orientation_; ///< nullopt = automatic.
};

/// Corners of a face rectangle (for outlines).
std::vector<geometry::Vec3> faceCorners(const PickedFace& face);

} // namespace fos::app::gui
