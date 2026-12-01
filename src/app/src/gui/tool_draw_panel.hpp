// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Panel drawing tools.
/// * DrawPanelTool (P): click a face of a part (or the grid plane, Tab cycles floor / front /
///   side plane through the origin) and drag a rectangle (or click two corners); a free panel of
///   the current material grows away from the face. Corners snap to part corners, midpoints,
///   edges and the grid; "600x400" Enter gives exact sizes. ONE undo step ("Draw panel").
/// * PanelBetweenTool (B): click two facing parallel faces of two items; a panel fills the gap
///   (panel_tools FillGap), its thickness centred on the second click. Tab cycles orientation.
#include "tool_base.hpp"

#include "fos/app/tools3d_edit.hpp"

#include <optional>

namespace fos::app::gui {

class DrawPanelTool : public ModelingTool {
    Q_OBJECT
public:
    using ModelingTool::ModelingTool;

    QString hint() const override;
    void reset() override;

    bool mousePress(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) override;
    bool mouseMove(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) override;
    bool mouseRelease(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) override;
    void hoverLeft(viewport::ToolContext&) override { hover_.reset(); }
    bool keyPress(viewport::ToolContext& ctx, QKeyEvent& e) override;
    void paintOverlay(viewport::ToolContext& ctx, QPainter& p) override;

private:
    /// Plane and snapped point under the cursor (anchor plane while drawing).
    std::optional<std::pair<DrawPlane, PointSnap>> track(viewport::ToolContext& ctx,
                                                          const viewport::ToolMouseEvent& e) const;
    void commit(geometry::Vec3 corner);

    Axis gridPlane_ = Axis::Z;
    bool anchored_ = false, dragging_ = false;
    QPointF pressPos_;
    DrawPlane plane_;
    geometry::Vec3 anchor_, current_;
    std::optional<PointSnap> hover_;
    std::optional<PickedFace> hoverFace_;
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
    std::optional<PickedFace> first_, hover_;
    std::optional<furniture::PanelOrientation> orientation_; ///< nullopt = automatic.
};

/// Corners of a face rectangle (for outlines).
std::vector<geometry::Vec3> faceCorners(const PickedFace& face);

} // namespace fos::app::gui
