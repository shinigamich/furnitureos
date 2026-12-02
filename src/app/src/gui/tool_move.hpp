// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Move tool (M / G): drag the selected items in 3D along the plane of the face under the
/// cursor, or along an axis (X / Y / Z keys or the axis gizmo arrows), snapping to other parts'
/// faces, edges, corners, midpoints and to the grid (Alt = no snapping). A drag or two clicks
/// (base point, destination); typing a distance ("450" Enter) moves exactly that far in the
/// drag direction; Tab moves to ΔX / ΔY / ΔZ fields for exact components. Ctrl at the end = copy. ONE undo step (fos::app::applyMoveOrCopy).
#include "tool_base.hpp"

#include "fos/app/tools3d_edit.hpp"

#include <optional>

namespace fos::app::gui {

class MoveTool : public ModelingTool {
    Q_OBJECT
public:
    using ModelingTool::ModelingTool;

    QString hint() const override;
    void reset() override;

    bool mousePress(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) override;
    bool mouseMove(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) override;
    bool mouseRelease(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) override;
    bool keyPress(viewport::ToolContext& ctx, QKeyEvent& e) override;
    void paintOverlay(viewport::ToolContext& ctx, QPainter& p) override;
    QCursor cursor() const override { return QCursor(Qt::SizeAllCursor); }

    /// Current axis lock (tests / toolbar).
    std::optional<Axis> axisLock() const noexcept { return lock_; }

private:
    void begin(viewport::ToolContext& ctx, geometry::Vec3 base, Axis planeNormal, std::optional<Axis> lock);
    void update(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e);
    void commit(geometry::Vec3 delta, bool copy);
    /// Move vector from the value box fields (Distance, ΔX, ΔY, ΔZ).
    core::Result<geometry::Vec3> typedDelta(const std::vector<std::optional<double>>& typed) const;
    std::optional<Axis> gizmoAxisAt(viewport::ToolContext& ctx, QPointF pos) const;

    bool active_ = false;   ///< A base point is set.
    bool dragging_ = false; ///< Mouse button held since the base point.
    QPointF pressPos_;
    std::vector<std::string> items_;
    geometry::Aabb box_;
    geometry::Vec3 base_;
    Axis plane_ = Axis::Z;
    std::optional<Axis> lock_;
    geometry::Vec3 rawDelta_, delta_;
    MoveSnap snap_;
    std::vector<SnapBox> targets_;
    bool copy_ = false;
};

} // namespace fos::app::gui
