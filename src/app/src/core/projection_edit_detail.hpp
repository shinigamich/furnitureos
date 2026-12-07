// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
// Internal helpers shared by the projection_edit*.cpp files.
#include "fos/app/projection_edit.hpp"

#include <optional>
#include <string>

namespace fos::app::projection_detail {

/// "18", "12.5" (rounded to 0.1 mm, trailing ".0" dropped).
std::string mmText(double v);
/// Current value of parameter `name` of the item (cabinet or panel graph); nullopt when absent.
std::optional<double> itemParameter(const project::Item& item, const std::string& name);
/// Unit vector of an assembly axis.
geometry::Vec3 resizeUnit(ResizeAxis axis) noexcept;
/// "left" / "right" / "bottom" / "top".
const char* sideName(ViewSide side) noexcept;
/// Outward normal of a view side in the project frame (unit).
geometry::Vec3 outwardNormal(ProjectionView view, ViewSide side) noexcept;
/// Edge of `rect` on `side` (mapping left ReadOnly).
ProjectionEdge rectEdge(ProjectionView view, const geometry::Rect2& rect, ViewSide side, const std::string& itemId,
                        const std::string& partId);
core::Error invalid(std::string message, std::string context = {});

} // namespace fos::app::projection_detail
