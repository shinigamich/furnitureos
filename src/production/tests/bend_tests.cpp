// SPDX-License-Identifier: AGPL-3.0-only
/// Bent parts (ADR-0009) in the production reports: the flat blank is listed with its bend so
/// the workshop knows the part is bent after machining. All expectations hand-computed.
#include "fos/production/production.hpp"
#include "fos/production/tables.hpp"
#include "test_models.hpp"

#include <gtest/gtest.h>

#include <cmath>

using namespace fos;
using namespace fos::production;
using production::testing::panel;
using production::testing::smallModel;

namespace {
constexpr double kHalfPi = 3.14159265358979323846 / 2;

/// Quarter bend R 300 inner on 18 mm board, lead-in 100, lead-out 50: developed length
/// 150 + pi/2 * 309 = 635.4 mm (neutral layer), 700 wide.
domain::Part bent(const std::string& id, double innerRadius = 300) {
    domain::Part p = panel(id, "Radius door", 150 + kHalfPi * (innerRadius + 9), 700, 18, "m1");
    domain::PartBend b;
    b.radius = innerRadius;
    b.angle = 90;
    b.straightBefore = 100;
    p.bend = b;
    return p;
}

domain::Model model(std::vector<domain::Part> parts) {
    domain::Model m = smallModel();
    m.assemblies.front().parts = std::move(parts);
    return m;
}
} // namespace

TEST(BentProduction, PartListCarriesTheBendAndTheFlatBlank) {
    const auto list = partList(model({bent("d1")}));
    ASSERT_EQ(list.rows.size(), 1u);
    const PartRow& r = list.rows[0];
    ASSERT_TRUE(r.bend.has_value());
    EXPECT_DOUBLE_EQ(r.bend->radius, 300);
    EXPECT_NEAR(r.bendStraightAfter, 50, 1e-9);
    EXPECT_NEAR(r.length, 150 + kHalfPi * 309, 1e-9);
    EXPECT_NEAR(r.cutLength, 150 + kHalfPi * 309, 1e-9); // unbanded: cut = developed length
    // Area counts the flat blank.
    EXPECT_NEAR(r.finishedAreaM2(), (150 + kHalfPi * 309) * 700 / 1e6, 1e-12);
}

TEST(BentProduction, TableColumnsOnlyWithBentParts) {
    const Table flat = partListTable(partList(model({panel("p", "Shelf", 500, 300, 18, "m1")})));
    EXPECT_EQ(flat.header.back(), "Operations");
    const Table t = partListTable(partList(model({panel("p", "Shelf", 500, 300, 18, "m1"), bent("d1")})));
    ASSERT_EQ(t.header.back(), "Bend");
    ASSERT_EQ(t.rows.size(), 2u);
    EXPECT_EQ(t.rows[0].back(), "");
    EXPECT_EQ(t.rows[1].back(), "bent R300 inner, 90\xC2\xB0, inside face A, straights 100 / 50, developed on neutral");
    // The developed length 635.37... is the length column.
    EXPECT_EQ(t.rows[1][6], "635.4");
}

TEST(BentProduction, CutListKeepsBentAndFlatApart) {
    domain::Part flat = bent("f");
    flat.bend.reset(); // same blank, not bent
    const auto cl = cutList(model({bent("d1"), bent("d2"), flat, bent("d3", 400)}));
    // d1 + d2 merge; the flat twin and the R 400 door (another blank length) stay apart.
    ASSERT_EQ(cl.rows.size(), 3u);
    int withBend = 0;
    for (const auto& row : cl.rows) {
        if (row.quantity == 2) {
            ASSERT_TRUE(row.bend.has_value());
            EXPECT_NEAR(row.bendStraightAfter, 50, 1e-9);
        }
        if (row.bend) ++withBend;
    }
    EXPECT_EQ(withBend, 2);
    const Table t = cutListTable(cl);
    EXPECT_EQ(t.header.back(), "Bend");
    // Same blank but another bend (direction) does not merge either.
    domain::Part other = bent("d4");
    other.bend->direction = domain::BendDirection::TowardB;
    EXPECT_EQ(cutList(model({bent("d1"), other})).rows.size(), 2u);
}

TEST(BentProduction, LabelsMarkBentParts) {
    const auto set = labels(model({bent("d1"), panel("p", "Shelf", 500, 300, 18, "m1")}));
    ASSERT_EQ(set.labels.size(), 2u);
    ASSERT_TRUE(set.labels[0].bend.has_value());
    EXPECT_FALSE(set.labels[1].bend.has_value());
    auto pages = renderLabelSheetsSvg(set.labels);
    ASSERT_TRUE(pages.ok());
    ASSERT_EQ(pages.value().size(), 1u);
    EXPECT_NE(pages.value()[0].find(">Bent R300 90\xC2\xB0<"), std::string::npos);
    const Table t = labelTable(set);
    EXPECT_EQ(t.rows[0][11], "0000 bent R300 inner, 90\xC2\xB0, inside face A, straights 100 / 50, developed on neutral");
    EXPECT_EQ(t.rows[1][11], "0000");
}

TEST(BentProduction, InvalidBendIsListedFlat) {
    domain::Part p = bent("d1");
    p.length = 200; // lead-in + arc do not fit: validation reports it, production lists a flat part
    const auto list = partList(model({p}));
    EXPECT_FALSE(list.rows[0].bend.has_value());
}
