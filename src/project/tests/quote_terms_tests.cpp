// SPDX-License-Identifier: AGPL-3.0-only
// The optional "settings.quote" key of the project file.
#include "fos/project/codec.hpp"
#include "fos/project/project.hpp"
#include "test_support.hpp"

#include <gtest/gtest.h>

namespace {

using namespace fos;

TEST(QuoteTermsFile, DefaultWritesNoKeyAndValuesRoundTrip) {
    project::Project p = project::newProject(project::test::meta());
    const std::string plain = project::projectToJson(p).dump();
    EXPECT_EQ(plain.find("\"quote\""), std::string::npos);

    production::QuoteTerms t;
    t.ownLines = {{"Доставка", 1, "", 30.0, false}, {"Sink", 2, "pc", std::nullopt, true}};
    t.discountKind = production::DiscountKind::Amount;
    t.discount = 12.5;
    t.materialWaste[domain::MaterialId("m1")] = 0;
    t.wholeSheets = true;
    t.rollLengthM[domain::EdgeBandId("e1")] = 50;
    t.rounding = 10;
    t.customer = {"Olena", "+380 50 000 00 00", "Kyiv", "17", "1.03.2027", "15.03.2027"};
    p.settings.quote = t;
    const formats::Json j = project::projectToJson(p);
    EXPECT_EQ(j.at("settings").at("quote").at("discountAmount"), 12.5);
    const auto back = project::projectFromJson(j);
    ASSERT_TRUE(back) << back.error().message;
    EXPECT_EQ(back.value().settings.quote, t);

    for (const auto& [key, value] : {std::pair<const char*, formats::Json>{"rounding", 7},
                                     {"discountPercent", 5}, // together with discountAmount
                                     {"surprise", 1}}) {
        formats::Json bad = j;
        bad["settings"]["quote"][key] = value;
        EXPECT_FALSE(project::projectFromJson(bad)) << key;
    }
}

} // namespace
