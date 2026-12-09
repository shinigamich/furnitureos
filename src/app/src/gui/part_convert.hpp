// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// "Convert to panels" in the GUI (fos::app::convertToPanels, part_editing.hpp): the Edit menu /
/// context menu action and the offer shown when the user tries to edit a part of a template
/// cabinet that the parametric engine cannot edit (move, push/pull, delete a single part).

#include <string>

#include <QList>

class QAction;
class QMenu;
class QWidget;

namespace fos::app {
class Session;
}

namespace fos::app::gui {

/// Converts `itemId` (one undo step); the result or the refusal goes to the status bar of the
/// nearest main window of `parent` (a refusal also in a message box). True on success.
bool runConvertToPanels(QWidget* parent, Session& session, const std::string& itemId);

/// Asks "This part belongs to a template cabinet — convert to panels to edit it freely?" (Yes / No,
/// object name "convertToPanelsOffer") and converts on Yes. True when the item was converted.
bool offerConvertToPanels(QWidget* parent, Session& session, const std::string& itemId);

/// The window action "actionConvertToPanels" ("Convert to panels", enabled while the selection
/// holds one generated item or parts of it), added to `menu` and `allActions`.
QAction* addConvertToPanelsAction(QMenu* menu, Session& session, QWidget* window, QList<QAction*>& allActions);

} // namespace fos::app::gui
