// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
// Internals shared by the drafting sources (not installed).
#include "fos/drawings/drafting_render.hpp"

#include <vector>

namespace fos::drawings::detail {

/// A placed view after generation, with its paper primitives and snap geometry.
struct GeneratedSheetView {
    RenderedSheetView view;
    std::vector<Primitive> primitives;
    std::vector<SnapSegment> segments;
    std::vector<SnapCircle> circles;
    core::Diagnostics diagnostics;
};

/// Generates one placed view (never fails: problems go to view.problem and diagnostics).
GeneratedSheetView generateSheetView(const SheetView& spec, const domain::Model& model,
                                     const DraftRenderOptions& options);

/// Renders the user entities of `sheet` into `render` (primitives, layers, snap geometry,
/// states, diagnostics). `render.views` must be complete.
void renderEntities(const DraftDocument& doc, const DraftSheet& sheet, const DraftRenderOptions& options,
                    DraftSheetRender& render);

double angleDegOf(Vec2 d) noexcept;
Vec2 unitAt(double deg) noexcept;

} // namespace fos::drawings::detail
