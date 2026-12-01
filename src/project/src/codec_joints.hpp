// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
// Codec of the payload key "joints" (README 2.x "Joints"; private, not installed).
#include "fos/project/joint.hpp"
#include "json_reader.hpp"

#include <vector>

namespace fos::project::detail {

/// Largest number of joints a file may hold.
inline constexpr std::size_t kMaxJoints = 20000;

/// Array of joint objects; optional connector keys are written only when not default.
Json jointsToJson(const std::vector<Joint>& joints);
/// Reads the optional "joints" array of the payload (closed objects, unique ids, validateJoint).
void readJoints(Reader& reader, std::vector<Joint>& joints);

} // namespace fos::project::detail
