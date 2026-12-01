// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
// Private codec of the per-panel user data (PanelItem::grain, PanelItem::operations; not installed).
// Keys are written only when set: "grain" (formats token of domain::GrainDirection) and
// "userOperations" (array of tagged objects "hole" | "hole_row" | "groove" | "pocket").
#include "codec_common.hpp"

namespace fos::project::detail {

/// Adds "grain" / "userOperations" to the panel item object when set.
void writePanelUserData(Json& object, const PanelItem& item);
/// Reads "grain" / "userOperations" (both optional) and checks the operations
/// (checkPanelOperations, reported at the array path).
void readPanelUserData(Reader& reader, PanelItem& item);

} // namespace fos::project::detail
