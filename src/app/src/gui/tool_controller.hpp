// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// The "3D tools" of the main window (bCAD-style modelling in the 3D view): Select (Q, default;
/// click / Ctrl+click / box select: drag left-to-right = window, right-to-left = crossing,
/// starting on empty space), Move (M, G), Rotate (R), Draw panel (P), Panel between (B),
/// Push/pull (U), Horizontal / Vertical / Frontal panel (Ctrl+Shift+H / V / F), and the selection
/// mode "Select: Items | Parts | Edges" (Tab). Move / Rotate / Push/pull on a part of a template
/// cabinet offer "Convert to panels" first (part_convert.hpp). Owns the actions (exclusive, toolbar "3D tools" with the material and grid of
/// new panels), shows each tool's hint in the status bar and keeps the measure tool and the
/// modelling tools mutually exclusive (the viewport runs one at a time).
#include "tool_base.hpp"

#include "fos/app/part_editing.hpp"
#include "fos/viewport/viewport_widget.hpp"

#include <QList>
#include <QPointer>
#include <QObject>

class QAction;
class QActionGroup;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QMenu;
class QRubberBand;
class QStatusBar;
class QToolBar;
class QWidget;

namespace fos::app::gui {

class MoveTool;
class RotateTool;
class DrawPanelTool;
class PanelBetweenTool;
class PushPullTool;
class FaceEditTool;
class DimensionEditController;

class Tools3dController : public QObject {
    Q_OBJECT
public:
    /// Creates the actions (appended to `allActions` for the shortcut list), the toolbar (added
    /// by the caller) and installs the viewport event filter. `measure` is the window's
    /// checkable measure action (turned off while a modelling tool runs).
    Tools3dController(Session& session, viewport::ViewportWidget* viewport, QStatusBar* statusBar, QAction* measure,
                      QWidget* window, QList<QAction*>& allActions);
    ~Tools3dController() override;

    QToolBar* toolBar() const noexcept { return toolBar_; }
    /// Adds the tool actions to a menu.
    void populateMenu(QMenu* menu);
    QList<QAction*> actions() const;
    /// Activates a tool by index (0 Select, 1 Move, 2 Rotate, 3 Draw panel, 4 Panel between,
    /// 5 Push/pull, 6 Horizontal, 7 Vertical, 8 Frontal panel); also used by tests.
    void activate(int index);
    ModelingTool* tool(int index) const;
    ToolSettings& settings() noexcept { return settings_; }
    /// Typed handle values and gap dimensions (dimension_edit.hpp).
    DimensionEditController* dimensions() const noexcept { return dimensions_; }

    /// "Select: Items | Parts | Edges" (part_editing.hpp; toolbar switch, Tab cycles it while the
    /// Select tool runs). Parts is the default. Edges runs the face tool (tool_face_edit.hpp).
    SelectMode selectMode() const noexcept { return selectMode_; }
    void setSelectMode(SelectMode mode);
    FaceEditTool* faceTool() const noexcept { return faceTool_; }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void refreshMaterials();
    void showHint();
    void syncActions();
    bool boxSelectEvent(QEvent* event);
    void finishBoxSelect(QPointF from, QPointF to, bool additive);
    void syncSelectMode();

    Session& session_;
    QPointer<viewport::ViewportWidget> viewport_;
    QStatusBar* statusBar_;
    QAction* measure_;
    ToolSettings settings_;
    QList<QAction*> actions_;
    QActionGroup* group_ = nullptr;
    std::vector<ModelingTool*> tools_; ///< Index 1..8 of actions_ (owned via QObject parent).
    DimensionEditController* dimensions_ = nullptr;
    QWidget* window_ = nullptr;
    SelectMode selectMode_ = SelectMode::Parts;
    FaceEditTool* faceTool_ = nullptr;
    QList<QAction*> modeActions_; ///< Items, Parts, Edges.
    QToolBar* toolBar_ = nullptr;
    QComboBox* material_ = nullptr;
    QDoubleSpinBox* grid_ = nullptr;
    QLabel* hint_ = nullptr;
    QRubberBand* band_ = nullptr;
    bool bandPressed_ = false;
    QPointF bandStart_;
};

} // namespace fos::app::gui
