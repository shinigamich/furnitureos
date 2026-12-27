// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Translation of the fixed texts of printed documents.
#include <functional>
#include <string>

namespace fos::production {

/// Gets a fixed English text, with "{0}", "{1}" where values go, and returns the text to print.
/// Names from the model are never passed. Empty = English.
using Translate = std::function<std::string(const std::string&)>;

} // namespace fos::production
