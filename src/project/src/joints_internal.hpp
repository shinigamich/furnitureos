// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
// Private helpers of the joint sources (not installed).
#include "fos/domain/model.hpp"

namespace fos::project::detail {

/// Copy of `part` whose placement maps the part frame into the PROJECT frame.
domain::Part inProjectFrame(const domain::Assembly& assembly, const domain::Part& part);

} // namespace fos::project::detail
