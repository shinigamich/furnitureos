// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Profile section outline from imported loops (DXF / SVG readers), ADR-0010.
#include "fos/core/diagnostic.hpp"
#include "fos/core/result.hpp"
#include "fos/domain/profile.hpp"

#include <vector>

namespace fos::formats {

struct ProfileOutlineImport {
    domain::ProfileOutline outline; ///< Section frame, bounding-box minimum at (0, 0).
    core::Diagnostics diagnostics;  ///< Loops that were not used ("formats.dxf.loop_ignored").
};

/// Same loop rules as importPanelShape(): the largest-area loop is the outer contour, loops
/// strictly inside it are holes, everything is translated so the outer contour's bounding box
/// starts at (0, 0). The result is checked with domain::validateProfileOutline. Errors: no
/// loop, or an outline the check refuses (InvalidArgument).
core::Result<ProfileOutlineImport> importProfileOutline(const std::vector<geometry::Contour>& loops);

} // namespace fos::formats
