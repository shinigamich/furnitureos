// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Push/pull tool (U): drag an end or edge face of a FREE panel along its normal (or click it,
/// then click the new position); the face snaps to other parts' face planes and the grid; a
/// typed value ("50" Enter, negative pushes in) gives the exact change. ONE undo step
/// (fos::app::pushPullCommand). Cabinets keep their resize handles (Select tool).
#include "tool_base.hpp"

#include "fos/app/tools3d_edit.hpp"

#include <optional>

namespace fos::app::gui {

class PushPullTool : public ModelingTool {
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

private:
    void commit(double distance);

    std::optional<PickedFace> hover_, face_;
    std::optional<PushPullTarget> target_;
    QString hoverProblem_;
    bool dragging_ = false;
    QPointF pressPos_;
    geometry::Vec3 base_;
    double distance_ = 0;
    MoveSnap snap_;
    std::vector<SnapBox> targets_;
};

} // namespace fos::app::gui
