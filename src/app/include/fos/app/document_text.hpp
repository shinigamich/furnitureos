// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Fixed texts of the printed and exported production documents in the language of the program.
#include <string>
#include <vector>

namespace fos::app {

/// The production::Translate of the application. Unknown texts (findings) go through engineText().
std::string documentText(const std::string& english);
/// Every text documentText() knows, in English.
std::vector<std::string> documentTexts();

} // namespace fos::app
