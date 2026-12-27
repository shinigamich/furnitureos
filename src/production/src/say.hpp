// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
// Internal: fixed texts of the document writers, translated and filled with values.
#include "fos/production/translate.hpp"

#include <cstddef>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace fos::production::detail {

/// Translates, then replaces "{0}".."{9}" by the values.
class Say {
public:
    explicit Say(Translate translate) : translate_(std::move(translate)) {}
    /// Escaped for HTML / SVG (text and values).
    std::string operator()(const std::string& text, std::initializer_list<std::string> values = {}) const;
    /// Not escaped (tables, plain text).
    std::string plain(const std::string& text, std::initializer_list<std::string> values = {}) const;

private:
    std::string fill(const std::string& text, std::initializer_list<std::string> values, bool escape) const;
    Translate translate_;
};

/// Characters (code points) of UTF-8 text.
std::size_t textLength(const std::string& utf8);

/// Greedy word wrap at `maxChars` characters (no font metrics are available; the limits used
/// leave room for wide glyphs at the chosen font sizes).
std::vector<std::string> wrapWords(const std::string& text, std::size_t maxChars);

} // namespace fos::production::detail
