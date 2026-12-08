// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/window_title.hpp"

namespace fos::app {

QString windowTitle(const QString& projectName, bool dirty, const QString& version) {
    QString title = QStringLiteral("%1%2 — FurnitureOS").arg(projectName, dirty ? QStringLiteral("*") : QString());
    if (!version.isEmpty()) title += QLatin1Char(' ') + version;
    return title;
}

} // namespace fos::app
