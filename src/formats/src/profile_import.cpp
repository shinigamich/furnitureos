// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/formats/profile_import.hpp"

#include "fos/formats/dxf_import.hpp"

namespace fos::formats {

core::Result<ProfileOutlineImport> importProfileOutline(const std::vector<geometry::Contour>& loops) {
    auto shape = importPanelShape(loops);
    if (!shape) return shape.error();
    ProfileOutlineImport out;
    out.outline.outer = std::move(shape.value().shape.outer);
    out.outline.holes = std::move(shape.value().shape.cutouts);
    out.diagnostics = std::move(shape.value().diagnostics);
    if (auto check = domain::validateProfileOutline(out.outline); !check)
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "The imported outline is not a usable profile section: " + check.error().message);
    return out;
}

} // namespace fos::formats
