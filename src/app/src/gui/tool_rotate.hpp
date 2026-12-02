// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Rotate tool (R): X / Y / Z choose the axis (default Z); a click on the selection rotates it by
/// 90° (Shift+click: -90°) about its centre or the picked pivot; P then a click picks a pivot
/// (snapped point), C clears it; a typed angle + Enter rotates by that angle. ONE undo step per
/// rotation (fos::app::rotateItemsAboutCommand). Cabinets turn about Z only.
#include "tool_base.hpp"

#include "fos/app/tools3d_edit.hpp"

#include <optional>

namespace fos::app::gui {

class RotateTool : public ModelingTool {
    Q_OBJECT
public:
    using ModelingTool::ModelingTool;

    QString hint() const override;
    void reset() override;
    void activated(viewport::ToolContext& ctx) override;

    bool mousePress(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) override;
    bool mouseMove(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) override;
    bool keyPress(viewport::ToolContext& ctx, QKeyEvent& e) override;
    void paintOverlay(viewport::ToolContext& ctx, QPainter& p) override;

    /// Rotates the selection (also used by tests).
    void rotate(double degrees);

private:
    Axis axis_ = Axis::Z;
    std::optional<geometry::Vec3> pivot_;
    bool pickingPivot_ = false;
    std::optional<viewport::SnapPoint> hover_;
};

} // namespace fos::app::gui
