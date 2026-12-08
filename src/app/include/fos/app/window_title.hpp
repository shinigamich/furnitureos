// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Main-window title text.
#include <QString>

namespace fos::app {

/// "<project>* — FurnitureOS <version>": `projectName` (projectDisplayName() of
/// project_name.hpp), "*" when `dirty`, then the application name and `version` (omitted with
/// its space when empty).
/// Example: windowTitle("kitchen", true, "0.1.0") == "kitchen* — FurnitureOS 0.1.0".
QString windowTitle(const QString& projectName, bool dirty, const QString& version = {});

} // namespace fos::app
