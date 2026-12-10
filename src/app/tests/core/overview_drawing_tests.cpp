// SPDX-License-Identifier: AGPL-3.0-only
// Project overview drawing request of the Drawings workspace (kitchen sample) and its exports,
// and the project view kinds of Drawing Studio.
#include "fos/app/drawing_request.hpp"
#include "fos/app/drawing_studio.hpp"
#include "fos/app/samples.hpp"
#include "test_support.hpp"

#include <QDir>

#include <fstream>
#include <sstream>

namespace fos::app::test {
namespace {

std::string slurp(const std::filesystem::path& p) {
    std::ifstream in(p);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

struct Overview : ::testing::Test {
    Session s;
    void SetUp() override {
        const auto samples = sampleProjects();
        ASSERT_FALSE(samples.empty());
        const QByteArray text = sampleProjectText(samples[0]);
        ASSERT_TRUE(s.openUntitledCopy(std::string(text.constData(), static_cast<std::size_t>(text.size())), "kitchen").ok());
    }
};

TEST_F(Overview, KitchenSampleOverviewExportsDimensionsToSvgDxfAndPdf) {
    DrawingRequest r;
    r.kind = DrawingRequest::Kind::Overview;
    r.format = drawings::PaperFormat::A2;
    r.date = "2026-12-09";
    auto d = generateDrawing(s.project(), *s.resolved(), r);
    ASSERT_TRUE(d.ok()) << d.error().message;
    EXPECT_FALSE(d.value().sheets.empty());
    EXPECT_FALSE(d.value().views.empty());
    EXPECT_EQ(d.value().pictorials.size(), 1u);
    const QString dir = QDir::tempPath() + QStringLiteral("/fos_overview_test");
    QDir().mkpath(dir);
    const std::filesystem::path base = dir.toStdString();
    auto svg = exportDrawingSvg(d.value(), base / "o.svg");
    ASSERT_TRUE(svg.ok());
    // Optional: FOS_OVERVIEW_OUT=<dir> keeps the sheets for a visual check.
    if (const char* out = std::getenv("FOS_OVERVIEW_OUT")) (void)exportDrawingSvg(d.value(), std::filesystem::path(out) / "kitchen-overview.svg");
    // Chain value of the kitchen sample: the first base cabinet is 600 wide (x 0..600).
    EXPECT_NE(slurp(svg.value().front()).find(">600<"), std::string::npos);
    auto dxf = exportDrawingDxf(d.value(), base / "o.dxf");
    ASSERT_TRUE(dxf.ok());
    EXPECT_EQ(dxf.value().size(), d.value().views.size() + 1);
    for (const auto& f : dxf.value()) EXPECT_NE(slurp(f).find("EOF"), std::string::npos);
    EXPECT_TRUE(exportDrawingPdf(d.value(), base / "o.pdf", "Overview").ok());
}

TEST_F(Overview, StudioProjectViewsRoundTripAndRender) {
    drawings::DraftDocument doc;
    const std::size_t sheet = addSheet(doc, s.project(), "Overview", "2026-12-09");
    for (auto kind : {drawings::SheetViewKind::ProjectElevation, drawings::SheetViewKind::ProjectPlan}) {
        auto id = placeView(doc, sheet, s.resolved()->model, {}, kind, drawings::Scale{1, 20}, {200, 150});
        ASSERT_TRUE(id.ok()) << id.error().message;
        drawings::findView(doc.sheets[sheet], id.value())->autoDimensions = true;
    }
    const auto back = draftFromJson(draftToJson(doc));
    ASSERT_TRUE(back.ok()) << back.error().message;
    EXPECT_TRUE(back.value() == doc);
    auto render = renderStudioSheet(back.value(), sheet, s.resolved()->model);
    ASSERT_TRUE(render.ok());
    for (const auto& v : render.value().views) EXPECT_TRUE(v.ok) << v.problem;
}

} // namespace
} // namespace fos::app::test
