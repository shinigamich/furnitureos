// SPDX-License-Identifier: AGPL-3.0-only
// Bent parts (ADR-0009) go to the panel saw as their flat blank, with one Info note.
#include "test_support.hpp"

#include "fos/cutting/from_model.hpp"
#include "fos/domain/fixtures.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace fos::cutting;
namespace domain = fos::domain;

TEST(FromModelBend, BentPartIsCutAsItsFlatBlank) {
    domain::Model model = domain::fixtures::basicCabinet();
    domain::Part p;
    p.id = domain::PartId("bent");
    p.name = "Radius door";
    p.thickness = 18;
    p.width = 400;
    p.material = domain::MaterialId("mat.pb18");
    domain::PartBend b;
    b.radius = 300;
    b.angle = 90;
    b.straightBefore = 100;
    p.bend = b;
    p.length = 150 + std::numbers::pi / 2 * 309; // developed on the neutral layer: 635.38
    domain::Assembly a;
    a.id = domain::AssemblyId("radius");
    a.parts = {p};
    model.assemblies.push_back(a);

    fos::core::Diagnostics ds;
    const ModelCutting split = cuttingFromModel(model, Settings{}, ds);
    EXPECT_TRUE(split.routedParts.empty());
    ASSERT_EQ(ds.size(), 1u);
    EXPECT_EQ(ds[0].severity, fos::core::Severity::Info);
    EXPECT_EQ(ds[0].code, "cutting.adapter.bent");
    EXPECT_NE(ds[0].message.find("1 bent part(s) are cut as flat blanks"), std::string::npos);
    const Piece* piece = nullptr;
    for (const Job& j : split.jobs)
        for (const Piece& pc : j.pieces)
            for (const auto& id : pc.sourceIds)
                if (id == "bent") piece = &pc;
    ASSERT_NE(piece, nullptr);
    const double developed = 150 + std::numbers::pi / 2 * 309;
    // Flat blank: the developed length and the width, in either orientation.
    EXPECT_NEAR(std::max(piece->length, piece->width), developed, 1e-9);
    EXPECT_NEAR(std::min(piece->length, piece->width), 400, 1e-9);
}
