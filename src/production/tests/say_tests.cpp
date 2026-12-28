// SPDX-License-Identifier: AGPL-3.0-only
// Fixed texts of the document writers: translation, inserts, escaping and wrapping of UTF-8.
#include "../src/say.hpp"

#include <gtest/gtest.h>

namespace fos::production::detail {
namespace {

TEST(ProductionSay, TranslatesThenInsertsAndEscapes) {
    const Say say([](const std::string& t) { return t == "{0} of {1}" ? std::string("<{1}: {0}>") : t; });
    EXPECT_EQ(say.plain("{0} of {1}", {"a & b", "{0}"}), "<{0}: a & b>"); // a value is never filled again
    EXPECT_EQ(say("{0} of {1}", {"a & b", "c"}), "&lt;c: a &amp; b&gt;");
    EXPECT_EQ(say.plain("{0} {5} {x} {", {"1"}), "1 {5} {x} {");
    EXPECT_EQ(Say({}).plain("unchanged"), "unchanged");
}

TEST(ProductionSay, WrapsByCharactersNotBytes) {
    EXPECT_EQ(textLength("полиця"), 6u);
    EXPECT_EQ(wrapWords("дно і кришка", 5), (std::vector<std::string>{"дно і", "кришка"}));
    EXPECT_EQ(wrapWords("bottom and top", 10), (std::vector<std::string>{"bottom and", "top"}));
    EXPECT_TRUE(wrapWords("", 10).empty());
}

} // namespace
} // namespace fos::production::detail
