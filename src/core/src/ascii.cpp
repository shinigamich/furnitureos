// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/core/ascii.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

namespace fos::core {
namespace {

struct Letter {
    char32_t code;    ///< Lower case.
    const char* text; ///< Inside a word.
    const char* start = nullptr; ///< At the start of a word, when different.
};

constexpr std::array<Letter, 37> kLetters{{
    {U'а', "a"},  {U'б', "b"},  {U'в', "v"},  {U'г', "h"},  {U'ґ', "g"},        {U'д', "d"},   {U'е', "e"},
    {U'є', "ie", "ye"}, {U'ж', "zh"}, {U'з', "z"},  {U'и', "y"},  {U'і', "i"},  {U'ї', "i", "yi"}, {U'й', "i", "y"},
    {U'к', "k"},  {U'л', "l"},  {U'м', "m"},  {U'н', "n"},  {U'о', "o"},        {U'п', "p"},   {U'р', "r"},
    {U'с', "s"},  {U'т', "t"},  {U'у', "u"},  {U'ф', "f"},  {U'х', "kh"},       {U'ц', "ts"},  {U'ч', "ch"},
    {U'ш', "sh"}, {U'щ', "shch"}, {U'ь', ""}, {U'ю', "iu", "yu"}, {U'я', "ia", "ya"}, {U'ы', "y"}, {U'э', "e"},
    {U'ё', "io", "yo"}, {U'ъ', ""},
}};

struct Sign {
    char32_t code;
    const char* text;
};

constexpr std::array<Sign, 18> kSigns{{
    {0x00A0, " "}, {0x00AB, "\""}, {0x00B0, "deg"}, {0x00B1, "+-"}, {0x00B2, "2"}, {0x00B3, "3"}, {0x00B7, "."},
    {0x00BB, "\""}, {0x00D7, "x"}, {0x00D8, "D"}, {0x00F8, "d"}, {0x2013, "-"}, {0x2014, "-"}, {0x2019, "'"},
    {0x201C, "\""}, {0x201D, "\""}, {0x2026, "..."}, {0x2116, "No."},
}};

char32_t lower(char32_t c) {
    if (c >= 0x0410 && c <= 0x042F) return c + 0x20; // А..Я
    if (c >= 0x0400 && c <= 0x040F) return c + 0x50; // Ѐ..Џ (Є, І, Ї, Ё)
    if (c == 0x0490) return 0x0491;                  // Ґ
    return c;
}

const Letter* letter(char32_t c) {
    const auto it = std::find_if(kLetters.begin(), kLetters.end(), [&](const Letter& l) { return l.code == lower(c); });
    return it == kLetters.end() ? nullptr : &*it;
}

bool isApostrophe(char32_t c) { return c == U'\'' || c == 0x2019 || c == 0x02BC; }

/// Reads one character and advances `i`; 0xFFFD (one byte consumed) for invalid UTF-8.
char32_t next(std::string_view s, std::size_t& i) {
    const auto byte = [&](std::size_t k) { return static_cast<std::uint8_t>(s[k]); };
    const std::uint8_t b = byte(i++);
    if (b < 0x80) return b;
    const int more = b >= 0xF0 && b < 0xF5 ? 3 : b >= 0xE0 && b < 0xF0 ? 2 : b >= 0xC2 && b < 0xE0 ? 1 : 0;
    if (more == 0 || i + static_cast<std::size_t>(more) > s.size()) return 0xFFFD;
    char32_t c = b & (0x3F >> more);
    for (int k = 0; k < more; ++k) {
        if ((byte(i + static_cast<std::size_t>(k)) & 0xC0) != 0x80) return 0xFFFD;
        c = (c << 6) | (byte(i + static_cast<std::size_t>(k)) & 0x3F);
    }
    i += static_cast<std::size_t>(more);
    return c;
}

} // namespace

std::string toAscii(std::string_view utf8) {
    std::string out;
    bool inWord = false;
    char32_t previous = 0;
    for (std::size_t i = 0; i < utf8.size();) {
        const char32_t c = next(utf8, i);
        std::size_t ahead = i;
        const char32_t following = ahead < utf8.size() ? next(utf8, ahead) : 0;
        if (const Letter* l = letter(c)) {
            std::string text = !inWord && l->start != nullptr ? l->start : l->text;
            if (l->code == U'г' && lower(previous) == U'з') text = "gh"; // "зг" is "zgh", not "zh" (ж)
            if (c != l->code && !text.empty()) {
                // "Щ" is "Shch" in a word and "SHCH" among capitals.
                const bool capitals = letter(following) != nullptr ? lower(following) != following
                                                                   : letter(previous) != nullptr && lower(previous) != previous;
                for (std::size_t k = 0; k < (capitals ? text.size() : 1); ++k) text[k] = static_cast<char>(text[k] - 'a' + 'A');
            }
            out += text;
            inWord = true;
        } else if (isApostrophe(c) && letter(previous) != nullptr && letter(following) != nullptr) {
            continue; // "дерев'яний": the apostrophe is not written
        } else {
            const auto sign = std::find_if(kSigns.begin(), kSigns.end(), [&](const Sign& s) { return s.code == c; });
            if (c < 0x7F) out += static_cast<char>(c);
            else if (sign != kSigns.end()) out += sign->text;
            else out += '?';
            inWord = false;
        }
        previous = c;
    }
    return out;
}

} // namespace fos::core
