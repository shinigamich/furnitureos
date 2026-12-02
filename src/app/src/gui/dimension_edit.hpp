// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Typed values on the 3D view's handles and gap dimensions (bCAD / Bazis: "shelf 320 from the
/// bottom"). While one free panel is selected the viewport shows its gap dimensions to the
/// nearest neighbouring parts (tools3d_gaps.hpp). Clicking a resize handle or a gap label opens
/// the on-canvas value box (ValueEditTool) with the current value; Enter (or a click) applies
/// the typed value as ONE undo step (resize: applyResize; gap: gapMoveCommand), Esc cancels.
#include "tool_base.hpp"

#include "fos/app/tools3d_gaps.hpp"
#include "fos/viewport/manipulator.hpp"

#include <QPointer>

#include <functional>
#include <optional>
#include <utility>
#include <vector>

class QStatusBar;

namespace fos::viewport {
class ViewportWidget;
}

namespace fos::app::gui {

/// A temporary tool holding one typed value (the value box next to the clicked handle / label).
class ValueEditTool : public ModelingTool {
    Q_OBJECT
public:
    using Apply = std::function<core::Result<void>(double)>;
    using ModelingTool::ModelingTool;

    /// Prepares the edit: caption and field label of the value box, the current value (mm, shown
    /// greyed until something is typed), its pixel anchor, an optional world line to highlight,
    /// and what Enter does with the value.
    void start(const QString& caption, const QString& label, double current, QPointF anchor,
               std::optional<std::pair<geometry::Vec3, geometry::Vec3>> line, Apply apply);
    /// True while apply runs (the project changes under it).
    bool applying() const noexcept { return applying_; }

    QString hint() const override;
    void reset() override;
    bool mousePress(viewport::ToolContext& ctx, const viewport::ToolMouseEvent& e) override;
    bool mouseMove(viewport::ToolContext&, const viewport::ToolMouseEvent&) override { return true; }
    bool keyPress(viewport::ToolContext& ctx, QKeyEvent& e) override;
    void paintOverlay(viewport::ToolContext& ctx, QPainter& p) override;

signals:
    /// The value was applied, or the edit was dismissed: the owner deactivates the tool.
    void finished();

private:
    void commit();

    QString caption_;
    Apply apply_;
    std::optional<std::pair<geometry::Vec3, geometry::Vec3>> line_;
    bool applying_ = false;
};

/// Wires the viewport's handle / dimension clicks to ValueEditTool and keeps the gap dimensions
/// of the selected free panel up to date.
class DimensionEditController : public QObject {
    Q_OBJECT
public:
    DimensionEditController(Session& session, viewport::ViewportWidget* viewport, ToolSettings& settings,
                            QStatusBar* statusBar, QObject* parent);

    ValueEditTool* tool() const noexcept { return edit_; }
    /// Gap dimensions currently shown (same order as the viewport's dimension lines).
    const std::vector<GapDimension>& gaps() const noexcept { return gaps_; }
    /// Opens the value box for gap `index` / for a handle (also used by tests).
    void editGap(int index);
    void editHandle(const QString& itemId, viewport::HandleAxis axis, bool negative, double value);

private:
    void refreshGaps();
    void open(const QString& caption, const QString& label, double current, geometry::Vec3 anchor,
              std::optional<std::pair<geometry::Vec3, geometry::Vec3>> line, ValueEditTool::Apply apply);

    Session& session_;
    QPointer<viewport::ViewportWidget> viewport_;
    QStatusBar* statusBar_;
    ValueEditTool* edit_ = nullptr;
    std::vector<GapDimension> gaps_;
};

} // namespace fos::app::gui
