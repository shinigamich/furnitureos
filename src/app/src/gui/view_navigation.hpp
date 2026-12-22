// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// View-menu and toolbar actions for 3D navigation and display (zoom extents / to selection,
/// animated standard views, hidden-line, X-ray, grid, view cube, ground shadow, hover
/// highlight, orbit pivot, hide / isolate / show all). Display state only: nothing here
/// changes the project. Preferences are stored in QSettings under "view/".
#include <QList>

#include <functional>

class QAction;
class QActionGroup;
class QMainWindow;
class QMenu;

namespace fos::viewport {
class ViewportWidget;
}

namespace fos::app {
class Session;
class ViewVisibility;
}

namespace fos::app::gui {

/// Applies the stored navigation/display preferences (default projection, orbit pivot,
/// toggles) to `viewport`. Call right after creating the viewport, before actions read its state.
void applyStoredViewSettings(viewport::ViewportWidget& viewport);

/// Adds the navigation/display actions (with icons; the main window puts some of them on the 3D
/// context toolbar by object name) to `viewMenu`;
/// `displayModes` is the exclusive group of the existing display-mode actions (the hidden-line
/// action joins it). New actions are appended to `allActions` (shortcuts dialog).
/// `visibilityChanged` is told every change of the hide / isolate state, so other views of the
/// model (the Projections tab) can show the same parts.
void installViewNavigation(QMainWindow& window, viewport::ViewportWidget& viewport, Session& session, QMenu& viewMenu,
                           QActionGroup* displayModes, QList<QAction*>& allActions,
                           const std::function<void(const ViewVisibility&)>& visibilityChanged = {});

} // namespace fos::app::gui
