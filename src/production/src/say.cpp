// SPDX-License-Identifier: AGPL-3.0-only
#include "say.hpp"

#include "fos/production/html.hpp"

#include <algorithm>

namespace fos::production::detail {

std::string Say::fill(const std::string& text, std::initializer_list<std::string> values, bool escape) const {
    const std::string form = translate_ ? translate_(text) : text;
    const auto put = [&](const std::string& s) { return escape ? escapeXml(s) : s; };
    std::string out, fixed;
    for (std::size_t i = 0; i < form.size(); ++i) {
        const bool insert = form[i] == '{' && i + 2 < form.size() && form[i + 2] == '}' && form[i + 1] >= '0' &&
                            static_cast<std::size_t>(form[i + 1] - '0') < values.size();
        if (!insert) {
            fixed += form[i];
            continue;
        }
        out += put(fixed) + put(*(values.begin() + (form[i + 1] - '0')));
        fixed.clear();
        i += 2;
    }
    return out + put(fixed);
}

std::string Say::operator()(const std::string& text, std::initializer_list<std::string> values) const {
    return fill(text, values, true);
}

std::string Say::plain(const std::string& text, std::initializer_list<std::string> values) const {
    return fill(text, values, false);
}

std::size_t textLength(const std::string& utf8) {
    return static_cast<std::size_t>(std::count_if(utf8.begin(), utf8.end(), [](char c) {
        return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; // not a continuation byte
    }));
}

std::vector<std::string> wrapWords(const std::string& text, std::size_t maxChars) {
    std::vector<std::string> out;
    std::string line;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t end = text.find(' ', pos);
        if (end == std::string::npos) end = text.size();
        const std::string word = text.substr(pos, end - pos);
        if (!line.empty() && textLength(line) + 1 + textLength(word) > maxChars) {
            out.push_back(line);
            line.clear();
        }
        line += (line.empty() ? "" : " ") + word;
        pos = end + 1;
    }
    if (!line.empty()) out.push_back(line);
    return out;
}

} // namespace fos::production::detail
