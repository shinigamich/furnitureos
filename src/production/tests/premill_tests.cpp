// SPDX-License-Identifier: AGPL-3.0-only
/// Pre-milling allowance (ADR-0004) in the production documents. All expectations hand-computed.
#include "fos/production/csv.hpp"
#include "fos/production/cut_list.hpp"
#include "fos/production/edge_banding_jobs.hpp"
#include "fos/production/html.hpp"
#include "fos/production/job_pack.hpp"
#include "fos/production/labels.hpp"
#include "test_models.hpp"

#include <gtest/gtest.h>

using namespace fos;
using namespace fos::production;
using production::testing::panel;
using production::testing::smallModel;

namespace {
const domain::EdgeBandId kAbs2("eb2"), kAbs04("eb04");
using domain::EdgeSide;

bool contains(const std::string& h, const std::string& n) { return h.find(n) != std::string::npos; }

domain::EdgeBand band(const domain::EdgeBandId& id, const std::string& name, double t, double allowance) {
    domain::EdgeBand b;
    b.id = id;
    b.name = name;
    b.thickness = t;
    b.preMillAllowance = allowance;
    return b;
}

/// Part 1 door 600 x 400, ABS 2 all round; part 2 shelf 700 x 300, ABS 0.4 on L1 only; part 3
/// 500 x 200 raw; part 4 rounded 600 x 400 R 50, ABS 2 all round.
domain::Model model(double abs2Allowance, double abs04Allowance = 0) {
    domain::Model m = smallModel();
    m.edgeBands = {band(kAbs04, "ABS 0.4", 0.4, abs04Allowance), band(kAbs2, "ABS 2", 2, abs2Allowance)};
    domain::Part door = panel("door", "Door", 600, 400, 18, "m1");
    door.edges = {kAbs2, kAbs2, kAbs2, kAbs2};
    domain::Part shelf = panel("shelf", "Shelf", 700, 300, 18, "m1");
    shelf.edge(EdgeSide::L1) = kAbs04;
    domain::Part raw = panel("raw", "Raw", 500, 200, 18, "m1");
    domain::Part round = panel("round", "Round", 600, 400, 18, "m1");
    round.shape = domain::PartShape{geometry::roundedRectangleContour(600, 400, {50, 50, 50, 50}).value(),
                                    {},
                                    std::vector<std::optional<domain::EdgeBandId>>(8, kAbs2)};
    m.assemblies.front().parts = {door, shelf, raw, round};
    return m;
}

const PartRow& row(const PartList& l, const std::string& id) {
    for (const auto& r : l.rows)
        if (r.partId.str() == id) return r;
    throw std::runtime_error("no row " + id);
}
} // namespace

TEST(ProductionPreMill, CutSizesInPartListCutListAndLabels) {
    const auto m = model(0.5);
    const auto parts = partList(m);
    EXPECT_NEAR(row(parts, "door").cutLength, 597.0, 1e-9);
    EXPECT_NEAR(row(parts, "door").cutWidth, 397.0, 1e-9);
    EXPECT_NEAR(row(parts, "shelf").cutWidth, 299.6, 1e-9); // 0.4 band without allowance
    EXPECT_NEAR(row(parts, "raw").cutLength, 500.0, 1e-9);
    EXPECT_NEAR(row(parts, "round").cutLength, 597.0, 1e-9);
    // Blank area used by the by-area quote and the material report: 0.597 * 0.397 m2.
    EXPECT_NEAR(row(parts, "door").cutAreaM2(), 0.237009, 1e-9);
    for (const auto& l : labels(m).labels)
        if (l.partId.str() == "door") {
            EXPECT_NEAR(l.cutLength, 597.0, 1e-9);
            EXPECT_NEAR(l.cutWidth, 397.0, 1e-9);
            EXPECT_DOUBLE_EQ(l.edgeThickness[0], 2.0);
        }
}

TEST(ProductionPreMill, CutListColumnAndNote) {
    const auto cuts = cutList(model(0.5, 0.3));
    const Table t = cutListTable(cuts);
    ASSERT_EQ(t.header.back(), "Pre-milling (mm)");
    ASSERT_EQ(t.rows.size(), 4u); // sorted by cut length: shelf 700, door / round 597, raw 500
    EXPECT_EQ(t.rows[0].back(), "L1 0.3");
    EXPECT_EQ(t.rows[1].back(), "L1 0.5, L2 0.5, W1 0.5, W2 0.5");
    EXPECT_EQ(t.rows[2].back(), "0.5"); // shaped: one allowance along the outline
    EXPECT_EQ(t.rows[3].back(), "");
    for (const auto& r : t.rows) EXPECT_EQ(r.size(), t.header.size());
    EXPECT_EQ(preMillNote(cuts),
              "Cut sizes include the pre-milling allowance of the edgebander (cut size = finished size - band "
              "thickness + allowance on each banded edge): ABS 0.4 0.3 mm, ABS 2 0.5 mm.");
    Terms uk;
    uk.preMillNote = "X";
    EXPECT_EQ(preMillNote(cutList(model(0.5)), uk), "X: ABS 2 0.5 mm.");
    EXPECT_EQ(partListTable(partList(model(0.5))).header.back(), "Pre-milling (mm)");
}

TEST(ProductionPreMill, HtmlSheetAndJobPackStateTheAllowance) {
    const auto m = model(0.5);
    const auto sheet = productionSheetHtml(m, m.assemblies.front().id);
    ASSERT_TRUE(sheet.ok());
    EXPECT_TRUE(contains(sheet.value(), "<h2>Cut list</h2>\n<p>Cut sizes include the pre-milling allowance"));
    const auto pack = jobPackHtml(m, {});
    ASSERT_TRUE(pack.ok()) << pack.error().message;
    EXPECT_TRUE(contains(pack.value(), "<p class=\"note\">Cut sizes include the pre-milling allowance"));
    EXPECT_TRUE(contains(pack.value(), "Pre-milling 0.5 mm per edge"));
}

TEST(ProductionPreMill, EdgeBandingJobsUseTheLargerBlank) {
    const auto jobs = edgeBandingJobs(model(0.5));
    ASSERT_EQ(jobs.groups.size(), 2u);
    EXPECT_EQ(jobs.groups[0].preMill, 0.0); // ABS 0.4
    EXPECT_DOUBLE_EQ(jobs.groups[1].preMill, 0.5);
    const auto& door = jobs.groups[1].parts.at(0);
    EXPECT_NEAR(door.cutLength, 597.0, 1e-9);
    EXPECT_NEAR(door.cutWidth, 397.0, 1e-9);
    EXPECT_NEAR(door.edges.at(0).cutEdgeLength, 597.0, 1e-9); // L1 off the saw
    EXPECT_NEAR(door.edges.at(0).edgeLength, 600.0, 1e-9);    // finished edge: unchanged
    EXPECT_NEAR(jobs.contour.at(0).cutLength, 597.0, 1e-9);
    const std::string text = edgeBandingJobsText(jobs);
    EXPECT_TRUE(contains(text, preMillJobNote(0.5)));
    EXPECT_EQ(preMillJobNote(0.5),
              "Pre-milling 0.5 mm per edge: set the edgebander to it; the cut sizes include this allowance.");
    const Table t = edgeBandingJobsTable(jobs);
    EXPECT_EQ(t.header.back(), "Pre-milling");
    EXPECT_EQ(t.rows.front().back(), ""); // shelf, ABS 0.4
    EXPECT_EQ(t.rows.back().back(), "0.5"); // rounded panel, ABS 2
    EXPECT_TRUE(contains(edgeBandingJobsJson(jobs), "\"preMillAllowance\": 0.5"));
    int stated = 0;
    for (const auto& s : edgeBandingJobSheetsSvg(jobs))
        for (const auto& p : s.pages) stated += contains(p, preMillJobNote(0.5));
    EXPECT_EQ(stated, 1); // only the ABS 2 sheet
}

TEST(ProductionPreMill, NoAllowanceLeavesEveryDocumentUnchanged) {
    const auto m = model(0);
    const auto cuts = cutList(m);
    EXPECT_NEAR(row(partList(m), "door").cutLength, 596.0, 1e-9); // 600 - 2 - 2
    EXPECT_EQ(preMillNote(cuts), "");
    EXPECT_EQ(preMillJobNote(0), "");
    const auto jobs = edgeBandingJobs(m);
    std::string all = toCsv(cutListTable(cuts)) + toCsv(partListTable(partList(m))) + edgeBandingJobsText(jobs) +
                      toCsv(edgeBandingJobsTable(jobs)) + edgeBandingJobsJson(jobs) + jobPackHtml(m, {}).value() +
                      productionSheetHtml(m, m.assemblies.front().id).value();
    for (const auto& s : edgeBandingJobSheetsSvg(jobs))
        for (const auto& p : s.pages) all += p;
    EXPECT_FALSE(contains(all, "re-milling"));
    EXPECT_FALSE(contains(all, "preMill"));
    // An allowance on a band no part uses changes nothing either.
    auto unused = m;
    unused.edgeBands.push_back(band(domain::EdgeBandId("other"), "Other", 1, 0.5));
    EXPECT_EQ(toCsv(cutListTable(cutList(unused))), toCsv(cutListTable(cuts)));
}
