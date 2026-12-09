// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// The tool of the "Edges" selection mode (Select: Items | Parts | Edges): hovering highlights the
/// face or narrow edge of the part under the cursor and shows its dimensions; a click selects that
/// part; dragging (or clicking, then typing a value and Enter) edits that ONE panel, also inside a
/// group: a narrow edge face is pushed / pulled (resize along its normal), a board face moves the
/// panel along its normal (Shift: an edge face moves too). A face of a template cabinet part asks
/// to convert the cabinet to panels first (convertRequested). ONE undo step per edit
/// (fos::app::faceEditCommand).
#include "tool_base.hpp"

#include "fos/app/part_editing.hpp"

#include <optional>

namespace fos::app::gui {

class FaceEditTool : public ModelingTool {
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

    /// Face under the cursor (hover) and the face being edited (for tests).
    const std::optional<PickedFace>& hoverFace() const noexcept { return hover_; }
    const std::optional<FaceEdit>& edit() const noexcept { return edit_; }

signals:
    /// A face of a part of generated item `itemId` was clicked: offer "Convert to panels".
    void convertRequested(const QString& itemId);

private:
    void commit(double distance);

    std::optional<PickedFace> hover_, face_;
    std::optional<FaceEdit> edit_;
    QString hoverText_;
    bool dragging_ = false;
    QPointF pressPos_;
    geometry::Vec3 base_;
    double distance_ = 0;
    MoveSnap snap_;
    std::vector<SnapBox> targets_;
};

} // namespace fos::app::gui
