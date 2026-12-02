// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Collapsible section of the Properties panel: a header button (arrow + title) above the
/// content. The open state is remembered per `key` in QSettings ("inspector/sections/<key>"),
/// so a section the user closed stays closed when the selection changes or the app restarts.
#include <QString>

class QGroupBox;
class QWidget;

namespace fos::app::gui {

/// Wraps `box` in a collapsible section titled with the box's title (the box loses its own
/// title so it is not shown twice). The returned widget (object name "section:<key>") owns
/// `box`; add it to the layout in place of the box.
QWidget* collapsibleSection(QGroupBox* box, const QString& key, bool openByDefault = true);

/// Whether the section `key` is currently remembered as open.
bool sectionOpen(const QString& key, bool openByDefault = true);

} // namespace fos::app::gui
