// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// The "Projections" workspace: a bCAD-style 2D projection editor. One large view with a view
/// switcher (Front / Back / Left / Right / Top / Bottom, Ctrl+1..6) or a 3-view layout laid out
/// like a technical drawing (top above front, right side view to the right of the front, one
/// shared scale and aligned axes; Ctrl+0 toggles). Tools: Select (S), Draw panel (R), Mirror
/// (M), Scale (K), Stretch (E), Fill opening (I), Move (V), Copy (C), Array between points
/// (Shift+A); actions on the selection: Array (A), Rotate 90° (Shift+R / Ctrl+Shift+R), Align,
/// Distribute, Delete; object snaps (F3) and their menu. Shape tools (Round corner W, Chamfer
/// Shift+W, Notch N, Opening rectangle Shift+N, Opening circle), machining tools (Hole D, Hole row
/// Shift+D, Groove J, Pocket Shift+J) and Measure (L). Related tools share a drop-down button that
/// remembers the last one used. Hide / Isolate / Show all (H, Shift+H, Alt+H) are the 3D view's
/// actions and act on both. A hint line under the views says what
/// the active tool expects next. Every edit is a core command of fos/app/projection_edit.hpp (one
/// undo step); the selection is the session's, shared with every other view of the application.
#include "fos/app/projection_edit.hpp"

#include <QPoint>
#include <QString>
#include <QWidget>

#include <functional>
#include <string>
#include <vector>

class QAction;
class QEvent;
class QActionGroup;
class QGridLayout;
class QLabel;
class QToolBar;
class QToolButton;

namespace fos::app {
class Session;
}

namespace fos::app::gui {

class ProjectionCanvas;
class ProjectionController;
class ProjectionFillOptionsBar;
class ProjectionMachiningOptionsBar;
enum class ProjectionTool;

class ProjectionWorkspace : public QWidget {
    Q_OBJECT
public:
    explicit ProjectionWorkspace(Session& session, QWidget* parent = nullptr);

    ProjectionController& controller() noexcept { return *controller_; }
    /// The workspace's context toolbar (the main window adds it and shows it with this tab).
    QToolBar* toolBar() const noexcept { return toolBar_; }

    /// The single large view (its view is the switcher's choice).
    ProjectionCanvas* mainCanvas() const noexcept { return main_; }
    /// The canvases of the 3-view layout: front, top, right.
    ProjectionCanvas* frontCanvas() const noexcept { return front_; }
    ProjectionCanvas* topCanvas() const noexcept { return top_; }
    ProjectionCanvas* sideCanvas() const noexcept { return side_; }
    /// The canvases now shown.
    std::vector<ProjectionCanvas*> visibleCanvases() const;
    /// The view the selection actions (array, rotate, align, distribute) work in: the single
    /// view, or the last focused view of the 3-view layout.
    ProjectionCanvas* activeCanvas() const;
    /// Options bar of the Fill opening tool (shown in the toolbar while that tool is active).
    ProjectionFillOptionsBar* fillOptionsBar() const noexcept { return fillBar_; }
    /// Options bar of the machining tools and Opening rectangle.
    ProjectionMachiningOptionsBar* machiningOptionsBar() const noexcept { return machiningBar_; }

    /// Hide / isolate state of the 3D view (part ids, view_visibility.hpp): the same parts are
    /// hidden here.
    void setVisibility(const std::vector<std::string>& hidden, const std::vector<std::string>& isolated);
    /// The application's Hide / Isolate / Show all actions, offered in the toolbar too.
    void setVisibilityActions(const std::vector<QAction*>& actions);

    ProjectionView currentView() const;
    /// Shows `view` in the single large view (leaves the 3-view layout).
    void setView(ProjectionView view);
    bool threeViews() const noexcept { return threeViews_; }
    void setThreeViews(bool on);
    /// Fits the model into the shown views (Home).
    void fit();

    /// Material of new drawn panels (the 3D tools' choice) and the application's right-click menu.
    void setMaterialProvider(std::function<std::string()> provider);
    void setContextMenuProvider(std::function<void(QWidget*, const QPoint&, const std::string&)> provider);

signals:
    /// Status-bar text: a refused command (error) or a hint; empty = clear.
    void statusMessage(const QString& text, bool error);

protected:
    void showEvent(QShowEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void buildToolBar();
    void syncActions();
    void syncFeatureActions();
    /// A drop-down button of related tools; its face is the last one used (kept in the settings).
    QToolButton* addToolGroup(const char* name, const QString& title, const std::vector<ProjectionTool>& tools);

    Session& session_;
    ProjectionController* controller_ = nullptr;
    QToolBar* toolBar_ = nullptr;
    QGridLayout* grid_ = nullptr;
    ProjectionCanvas* main_ = nullptr;
    ProjectionCanvas* front_ = nullptr;
    ProjectionCanvas* top_ = nullptr;
    ProjectionCanvas* side_ = nullptr;
    QLabel* legend_ = nullptr;
    bool threeViews_ = false;
    bool fitPending_ = true;
    bool fitted_ = false; ///< A fit succeeded since the document was opened.
    std::vector<QAction*> viewActions_;
    std::vector<QAction*> toolActions_;
    QAction* threeAction_ = nullptr;
    QAction* fillBarAction_ = nullptr;
    ProjectionFillOptionsBar* fillBar_ = nullptr;
    QAction* machiningBarAction_ = nullptr;
    ProjectionMachiningOptionsBar* machiningBar_ = nullptr;
    QAction* showMachining_ = nullptr;
    /// Mirror across the panel, and the buttons shown in the toolbar while a feature is selected.
    std::vector<QAction*> featureActions_;
    QAction* featureBarAction_ = nullptr;
    QToolButton* viewButton_ = nullptr;
    QToolButton* visibilityButton_ = nullptr;
    QAction* visibilityAction_ = nullptr;
    struct ToolGroup {
        QToolButton* button = nullptr;
        std::vector<ProjectionTool> tools;
    };
    std::vector<ToolGroup> groups_;
    QLabel* stepHint_ = nullptr;
    ProjectionCanvas* lastActive_ = nullptr;
};

} // namespace fos::app::gui
