// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Plain ASCII text for devices that cannot show anything else (comments in CNC programs, names of
/// files carried to a machine).
#include <string>
#include <string_view>

namespace fos::core {

/// `utf8` in printable ASCII. Ukrainian letters are transliterated by the official Ukrainian table
/// (Cabinet of Ministers resolution 55 of 2010: "Полиця" -> "Polytsia"), other Cyrillic letters by
/// their usual equivalents; typographic signs become their plain form ("×" -> "x"). Anything else,
/// and every byte of invalid UTF-8, becomes '?'. Control characters are kept.
std::string toAscii(std::string_view utf8);

} // namespace fos::core
