// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Horizontal / Vertical / Frontal panel tools (Bazis-style orientation-first panels): point
/// into the free space between panels; a preview panel of the current material fills that
/// cavity (tools3d_gaps.hpp cavityAt) on its two in-plane axes. Along its thickness axis it
/// follows the cursor from a base (Space cycles bottom / centre / top, left / centre / right or
/// front / centre / back); the value box takes the offset from that base and, after Tab, the
/// thickness (a library material of that thickness is used). Click or Enter adds the panel:
/// ONE undo step ("Add panel").
#include "tool_base.hpp"

#include "fos/app/tools3d_gaps.hpp"

#include <optional>

namespace fos::app::gui {

class OrientedPanelTool : public ModelingTool {
    Q_OBJECT
public:
    OrientedPanelTool(Session& session, ToolSettings& settings, furniture::PanelOrientation orientation,
                      QObject* parent = nullptr);

    QString hint() const override;
    void reset() override;

    bool mousePress(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) override;
    bool mouseMove(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) override;
    void hoverLeft(viewport::ToolContext& ctx) override;
    bool keyPress(viewport::ToolContext& ctx, QKeyEvent& e) override;
    void paintOverlay(viewport::ToolContext& ctx, QPainter& p) override;

    furniture::PanelOrientation orientation() const noexcept { return orientation_; }
    PanelBase base() const noexcept { return base_; }
    /// The cavity under the cursor (nullopt when none).
    const std::optional<geometry::Aabb>& cavity() const noexcept { return cavity_; }

private:
    /// Tool name for hint and value box ("Horizontal panel").
    QString title() const;
    /// Material and thickness for the current values (typed thickness -> library material).
    core::Result<std::pair<std::string, double>> material() const;
    /// Recomputes the live offset and the preview from the cavity and cursor.
    void updatePreview();
    void commit(viewport::ToolContext& ctx);

    furniture::PanelOrientation orientation_;
    PanelBase base_ = PanelBase::Min;
    std::optional<geometry::Aabb> cavity_;
    double cursorAlong_ = 0;           ///< Cursor coordinate along the thickness axis, mm.
    Qt::KeyboardModifiers mods_{};
    std::optional<RectanglePanel> preview_;
    QString problem_;                  ///< Why there is no preview (shown next to the cursor).
};

} // namespace fos::app::gui
