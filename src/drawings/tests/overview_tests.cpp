// SPDX-License-Identifier: AGPL-3.0-only
// Project overview drawing (overview.hpp): runs, dimension chains, stacking, isometric dimensions, export.
#include "fos/drawings/dxf.hpp"
#include "fos/drawings/overview.hpp"
#include "fos/drawings/svg.hpp"
#include "test_util.hpp"

#include <algorithm>
#include <cmath>
#include <map>

namespace fos::drawings {
namespace {

using testing::near;
using geometry::Transform;

domain::Assembly boxItem(const std::string& id, domain::PartRole role, double l, double w, double t, Vec3 at,
                         double yawDeg = 0) {
    domain::Part p;
    p.id = domain::PartId(id + "/box");
    p.name = id;
    p.role = role;
    p.length = l;
    p.width = w;
    p.thickness = t;
    domain::Assembly a;
    a.id = domain::AssemblyId(id);
    a.name = id;
    a.placement = Transform::translation(at) * Transform::rotationZ(yawDeg);
    a.parts.push_back(std::move(p));
    return a;
}

/// Run along X (hand-specified):
///   base A  x 0..800,    y 0..560, z 0..720        base B  x 850..1650    base C  x 1700..2500
///   wall W1 x 0..800,    y 240..560, z 1400..2120  wall W2 x 900..1700
///   worktop x 0..2500,   y -100..500, z 720..758   (back line 500, not 560: still joins the run)
/// Run frame: shifted by +100 in y, so floor items y 100..660, wall units 340..660, worktop 0..600.
domain::Model kitchen() {
    domain::Model m;
    using R = domain::PartRole;
    m.assemblies.push_back(boxItem("A", R::Generic, 800, 560, 720, {0, 0, 0}));
    m.assemblies.push_back(boxItem("B", R::Generic, 800, 560, 720, {850, 0, 0}));
    m.assemblies.push_back(boxItem("C", R::Generic, 800, 560, 720, {1700, 0, 0}));
    m.assemblies.push_back(boxItem("W1", R::Generic, 800, 320, 720, {0, 240, 1400}));
    m.assemblies.push_back(boxItem("W2", R::Generic, 800, 320, 720, {900, 240, 1400}));
    m.assemblies.push_back(boxItem("WT", R::Worktop, 2500, 600, 38, {0, -100, 720}));
    return m;
}

const Dimension* find(const std::vector<Dimension>& ds, const std::string& id) {
    for (const Dimension& d : ds)
        if (d.id == id) return &d;
    return nullptr;
}

double value(const std::vector<Dimension>& ds, const std::string& id) {
    const Dimension* d = find(ds, id);
    EXPECT_NE(d, nullptr) << id;
    return d ? measuredValue(*d) : -1;
}

struct Elevation {
    domain::Model model = kitchen();
    std::vector<drawings::Run> runs = detectRuns(model);
    View view;
    std::vector<Dimension> dims;
    explicit Elevation(double scale = 0.1) {
        const domain::Assembly a = runAssembly(model, runs.front());
        ViewOptions vo;
        vo.hiddenLines = HiddenLineMode::Omit;
        vo.id = "v";
        view = generateAssemblyView(a, ViewKind::Front, vo);
        dims = runElevationDimensions(runs.front(), view, scale, DimensionStyle{});
    }
};

TEST(OverviewRuns, OneRunWithWorktopAttachedAndClassesFromHeights) {
    const domain::Model m = kitchen();
    const std::vector<drawings::Run> runs = detectRuns(m);
    ASSERT_EQ(runs.size(), 1u);
    const drawings::Run& run = runs.front();
    ASSERT_EQ(run.items.size(), 6u);
    std::map<std::string, RunItemClass> cls;
    for (const RunItem& i : run.items) cls[i.assemblyId] = i.cls;
    EXPECT_EQ(cls["A"], RunItemClass::Base);
    EXPECT_EQ(cls["W1"], RunItemClass::Wall);  // bottom 1400 > 300
    EXPECT_EQ(cls["WT"], RunItemClass::Worktop);
    // Run frame: shifted by +100 in y.
    EXPECT_TRUE(near(run.bounds.min.y, 0) && near(run.bounds.max.y, 660));
    EXPECT_TRUE(near(run.bounds.max.x, 2500) && near(run.bounds.max.z, 2120));
}

TEST(OverviewRuns, OppositeWallAndRotationMakeSeparateRuns) {
    domain::Model m = kitchen();
    // A run on another wall: rotated by 90 degrees (item x axis along room +Y), same depth.
    m.assemblies.push_back(boxItem("L1", domain::PartRole::Generic, 600, 560, 720, {3000, 0, 0}, 90));
    m.assemblies.push_back(boxItem("L2", domain::PartRole::Generic, 600, 560, 720, {3000, 650, 0}, 90));
    // Same direction as the kitchen but with its back 1500 mm further away (island).
    m.assemblies.push_back(boxItem("I1", domain::PartRole::Generic, 800, 560, 720, {0, 1500, 0}));
    const std::vector<drawings::Run> runs = detectRuns(m);
    ASSERT_EQ(runs.size(), 3u);
    EXPECT_EQ(runs[0].items.size(), 6u);
    EXPECT_TRUE(near(runs[1].yawDeg, 90));
    ASSERT_EQ(runs[1].items.size(), 2u);
    // The rotated run is measured along its own axis: L1 600 wide, gap = 650 - 600 = 50.
    EXPECT_TRUE(near(runs[1].items[0].x1 - runs[1].items[0].x0, 600));
    EXPECT_TRUE(near(runs[1].items[1].x0 - runs[1].items[0].x1, 50));
    EXPECT_EQ(runs[2].items.size(), 1u);
}

TEST(OverviewElevation, ChainValuesOfThreeCabinetsWithGaps) {
    const Elevation e;
    // Floor chain: 800, gap 50, 800, gap 50, 800 = 2500 overall length.
    EXPECT_TRUE(near(value(e.dims, "v/dim.width[A]"), 800));
    EXPECT_TRUE(near(value(e.dims, "v/dim.gap[A..B]"), 50));
    EXPECT_TRUE(near(value(e.dims, "v/dim.width[B]"), 800));
    EXPECT_TRUE(near(value(e.dims, "v/dim.gap[B..C]"), 50));
    EXPECT_TRUE(near(value(e.dims, "v/dim.width[C]"), 800));
    EXPECT_TRUE(near(value(e.dims, "v/dim.length"), 2500));
    // Wall units: 800, gap 900 - 800 = 100, 800.
    EXPECT_TRUE(near(value(e.dims, "v/dim.wall.width[W1]"), 800));
    EXPECT_TRUE(near(value(e.dims, "v/dim.wall.gap[W1..W2]"), 100));
    EXPECT_TRUE(near(value(e.dims, "v/dim.wall.width[W2]"), 800));
    // The widths and gaps of the floor chain add up to the overall length.
    double sum = 0;
    for (const Dimension& d : e.dims)
        if (d.id.find("/dim.width[") != std::string::npos || d.id.find("/dim.gap[") != std::string::npos) sum += measuredValue(d);
    EXPECT_TRUE(near(sum, 2500));
}

TEST(OverviewElevation, HeightChainsAndWorktopHeight) {
    const Elevation e;
    EXPECT_TRUE(near(value(e.dims, "v/dim.height[carcass]"), 720));
    EXPECT_TRUE(near(value(e.dims, "v/dim.height[worktop]"), 38));       // 758 - 720
    EXPECT_TRUE(near(value(e.dims, "v/dim.height[gap]"), 642));          // 1400 - 758
    EXPECT_TRUE(near(value(e.dims, "v/dim.height[wall]"), 720));         // 2120 - 1400
    EXPECT_TRUE(near(value(e.dims, "v/dim.height.overall"), 2120));
    EXPECT_TRUE(near(value(e.dims, "v/dim.height.worktop"), 758));       // floor to worktop top
    EXPECT_TRUE(near(value(e.dims, "v/dim.height.wall.bottom"), 1400));
    EXPECT_EQ(find(e.dims, "v/dim.height[plinth]"), nullptr);            // no plinth in this model
}

TEST(OverviewElevation, SingleItemChainIsOmittedBecauseItRepeatsTheOverallDimension) {
    domain::Model m;
    m.assemblies.push_back(boxItem("A", domain::PartRole::Generic, 800, 560, 720, {0, 0, 0}));
    const std::vector<drawings::Run> runs = detectRuns(m);
    ASSERT_EQ(runs.size(), 1u);
    View v = generateAssemblyView(runAssembly(m, runs.front()), ViewKind::Front, {});
    const auto dims = runElevationDimensions(runs.front(), v, 0.1, DimensionStyle{});
    EXPECT_EQ(find(dims, v.id + "/dim.width[A]"), nullptr);
    EXPECT_TRUE(near(value(dims, v.id + "/dim.length"), 800));
}

TEST(OverviewElevation, PlinthLevelComesFromPlinthItems) {
    domain::Model m = kitchen();
    m.assemblies.push_back(boxItem("PL", domain::PartRole::Plinth, 2500, 20, 100, {0, 20, 0}));
    const auto runs = detectRuns(m);
    ASSERT_EQ(runs.size(), 1u);
    View v = generateAssemblyView(runAssembly(m, runs.front()), ViewKind::Front, {});
    const auto dims = runElevationDimensions(runs.front(), v, 0.1, DimensionStyle{});
    EXPECT_TRUE(near(value(dims, v.id + "/dim.height[plinth]"), 100));
    EXPECT_TRUE(near(value(dims, v.id + "/dim.height[carcass]"), 620)); // 720 - 100
}

TEST(OverviewStacking, DimensionLevelsNeverOverlapEachOtherOrTheDrawing) {
    const double scale = 0.1;
    const Elevation e(scale);
    const ViewPlacement pl{{0, 0}, scale};
    const DimensionStyle style;
    const Rect2 drawing{e.view.bounds.min * scale, e.view.bounds.max * scale};
    std::vector<std::pair<std::string, Rect2>> texts;
    std::vector<std::pair<std::string, Segment2>> lines;
    for (const Dimension& d : e.dims) {
        const DimensionGeometry g = layoutDimension(d, pl, style);
        texts.emplace_back(d.id, g.textBounds);
        lines.emplace_back(d.id, g.line);
        // No dimension text or line runs through the drawn geometry.
        EXPECT_FALSE(intersects(g.textBounds, drawing)) << d.id;
        const Rect2 lineBox = Rect2::fromCorners(g.line.a, g.line.b);
        EXPECT_FALSE(intersects(Rect2{lineBox.min - Vec2{0.1, 0.1}, lineBox.max + Vec2{0.1, 0.1}}, drawing)) << d.id;
    }
    for (std::size_t i = 0; i < texts.size(); ++i)
        for (std::size_t j = i + 1; j < texts.size(); ++j)
            EXPECT_FALSE(intersects(texts[i].second, texts[j].second)) << texts[i].first << " vs " << texts[j].first;
    // Dimension LINES of different levels on the same side are at different distances: parallel
    // lines that overlap along their length are at least stackGap + one text row apart.
    for (std::size_t i = 0; i < lines.size(); ++i)
        for (std::size_t j = i + 1; j < lines.size(); ++j) {
            const Segment2 a = lines[i].second, b = lines[j].second;
            const bool horizontalA = near(a.a.y, a.b.y), horizontalB = near(b.a.y, b.b.y);
            if (horizontalA != horizontalB) continue;
            const double alongLo = std::max(horizontalA ? std::min(a.a.x, a.b.x) : std::min(a.a.y, a.b.y),
                                            horizontalB ? std::min(b.a.x, b.b.x) : std::min(b.a.y, b.b.y));
            const double alongHi = std::min(horizontalA ? std::max(a.a.x, a.b.x) : std::max(a.a.y, a.b.y),
                                            horizontalB ? std::max(b.a.x, b.b.x) : std::max(b.a.y, b.b.y));
            if (alongHi - alongLo <= 1e-6) continue; // do not share a stretch
            const double distance = std::fabs(horizontalA ? a.a.y - b.a.y : a.a.x - b.a.x);
            EXPECT_GE(distance, style.stackGap - 1e-9) << lines[i].first << " vs " << lines[j].first;
        }
}

TEST(OverviewStacking, NarrowChainTextsGoToHigherRows) {
    // A 20 mm gap at 1:10 is 2 mm on paper: its text "20" (3 mm) collides with the neighbours' texts only
    // when they are close; two adjacent narrow segments must not share a text row.
    domain::Model m;
    m.assemblies.push_back(boxItem("A", domain::PartRole::Generic, 30, 560, 720, {0, 0, 0}));
    m.assemblies.push_back(boxItem("B", domain::PartRole::Generic, 30, 560, 720, {50, 0, 0}));
    m.assemblies.push_back(boxItem("C", domain::PartRole::Generic, 30, 560, 720, {100, 0, 0}));
    const auto runs = detectRuns(m);
    View v = generateAssemblyView(runAssembly(m, runs.front()), ViewKind::Front, {});
    const auto dims = runElevationDimensions(runs.front(), v, 0.1, DimensionStyle{});
    int maxRow = 0;
    for (const Dimension& d : dims) maxRow = std::max(maxRow, d.textRow);
    EXPECT_GE(maxRow, 1);
    const DimensionStyle style;
    std::vector<Rect2> boxes;
    for (const Dimension& d : dims) boxes.push_back(layoutDimension(d, {{0, 0}, 0.1}, style).textBounds);
    for (std::size_t i = 0; i < boxes.size(); ++i)
        for (std::size_t j = i + 1; j < boxes.size(); ++j) EXPECT_FALSE(intersects(boxes[i], boxes[j]));
}

TEST(OverviewPlan, DepthChainAndOverallDepth) {
    const domain::Model m = kitchen();
    const auto runs = detectRuns(m);
    ViewOptions vo;
    vo.hiddenLines = HiddenLineMode::Omit;
    vo.id = "p";
    const View v = generateAssemblyView(runAssembly(m, runs.front()), ViewKind::Top, vo);
    const auto dims = runPlanDimensions(runs.front(), v, 0.1, DimensionStyle{});
    // Boundaries (run frame): worktop front 0, floor front 100, wall front 340, worktop back 600, back 660.
    EXPECT_TRUE(near(value(dims, "p/dim.depth.overall"), 660));
    EXPECT_TRUE(near(value(dims, "p/dim.depth[0..100]"), 100));
    EXPECT_TRUE(near(value(dims, "p/dim.depth[100..340]"), 240));
    EXPECT_TRUE(near(value(dims, "p/dim.depth[340..600]"), 260));
    EXPECT_TRUE(near(value(dims, "p/dim.depth[600..660]"), 60));
    EXPECT_TRUE(near(value(dims, "p/dim.length"), 2500));
}

TEST(OverviewIso, OverallDimensionsAlignedWithTheAxes) {
    const geometry::Aabb box{{0, 0, 0}, {2500, 660, 2120}};
    const DimensionStyle style;
    const auto dims = isoOverallDimensions(box, IsoDirection::FrontLeft, nullptr, 0.1, style, "iso");
    ASSERT_EQ(dims.size(), 3u);
    std::map<std::string, const IsoDimension*> by;
    for (const IsoDimension& d : dims) by[d.id] = &d;
    EXPECT_TRUE(near(measuredValue(*by.at("iso/dim.iso.length")), 2500));
    EXPECT_TRUE(near(measuredValue(*by.at("iso/dim.iso.depth")), 660));
    EXPECT_TRUE(near(measuredValue(*by.at("iso/dim.iso.height")), 2120));
    // Rendered with true length along each axis: dimension line paper length = value * scale and the
    // angle is that of the axis (X +30, Y 150 -> text 150 - 180, Z 90).
    const std::map<std::string, double> expectedAngle{{"iso/dim.iso.length", 30.0}, {"iso/dim.iso.depth", 150.0},
                                                      {"iso/dim.iso.height", 90.0}};
    const std::map<std::string, double> expectedLength{{"iso/dim.iso.length", 250.0}, {"iso/dim.iso.depth", 66.0},
                                                       {"iso/dim.iso.height", 212.0}};
    for (const auto& [id, angle] : expectedAngle) {
        std::vector<Primitive> out;
        renderIsoDimension(*by.at(id), IsoDirection::FrontLeft, {{0, 0}, 0.1}, 0.1, style, out);
        const Line* longest = nullptr;
        for (const Primitive& p : out)
            if (const Line* l = std::get_if<Line>(&p))
                if (longest == nullptr || length(l->b - l->a) > length(longest->b - longest->a)) longest = l;
        ASSERT_NE(longest, nullptr) << id;
        EXPECT_TRUE(near(length(longest->b - longest->a), expectedLength.at(id), 1e-6)) << id;
        double a = core::radToDeg(std::atan2(longest->b.y - longest->a.y, longest->b.x - longest->a.x));
        if (a < 0) a += 360;
        double diff = std::fabs(std::fmod(a - angle + 360.0, 180.0));
        EXPECT_TRUE(diff < 1e-6 || near(diff, 180.0, 1e-6)) << id << " angle " << a;
        bool hasText = false;
        for (const Primitive& p : out)
            if (const Text* t = std::get_if<Text>(&p)) hasText = t->text == core::formatLength(measuredValue(*by.at(id)));
        EXPECT_TRUE(hasText) << id;
    }
}

TEST(OverviewIso, ChainOfFloorItemsForASingleRunIsStackedInsideTheOverallLength) {
    const domain::Model m = kitchen();
    const auto runs = detectRuns(m);
    const auto dims = isoOverallDimensions(runs.front().bounds, IsoDirection::FrontLeft, &runs.front(), 0.1,
                                           DimensionStyle{}, "iso");
    std::map<std::string, double> offset;
    for (const IsoDimension& d : dims) offset[d.id] = d.offset;
    ASSERT_TRUE(offset.contains("iso/dim.iso.width[A]"));
    ASSERT_TRUE(offset.contains("iso/dim.iso.gap[A..B]"));
    EXPECT_LT(offset["iso/dim.iso.width[A]"], offset["iso/dim.iso.length"]);
}

TEST(OverviewDrawing, KitchenOnOneSheetWithDimensionsInSvgAndDxf) {
    const domain::Model m = kitchen();
    OverviewOptions options;
    options.sheet.title.project = "Kitchen";
    options.sheet.format = PaperFormat::A1; // everything fits on one sheet
    auto r = generateOverviewDrawing(m, options);
    ASSERT_TRUE(r.ok()) << r.error().message;
    const DrawingResult& d = r.value();
    ASSERT_EQ(d.sheets.size(), 1u);
    ASSERT_EQ(d.views.size(), 2u); // elevation + plan
    ASSERT_EQ(d.pictorials.size(), 1u);
    EXPECT_EQ(d.views[0].view.id, "overview/run.1/elevation");
    EXPECT_EQ(d.views[1].view.id, "overview/run.1/plan");
    EXPECT_EQ(d.pictorials[0].view.id, "overview/iso");
    EXPECT_EQ(d.sheets[0].views.size(), 3u);
    const std::string svg = toSvg(d.sheets[0]);
    for (const char* text : {">800<", ">50<", ">100<", ">2500<", ">2120<", ">758<", ">1400<", ">660<", ">240<"})
        EXPECT_NE(svg.find(text), std::string::npos) << text;
    // Elevation DXF (model space) carries the chain values.
    const std::string dxf = viewToDxf(d.views[0].view, d.views[0].annotations, {}, 1.0 / d.sheets[0].scale.factor());
    for (const char* text : {"2500", "1400", "2120"}) EXPECT_NE(dxf.find(text), std::string::npos) << text;
    // Isometric DXF: the three overall values and aligned (non-orthogonal) dimension lines.
    const std::string isoDxf = toDxf(d.pictorials[0].modelSpace, DxfOptions{.linetypeScale = d.pictorials[0].annotationScale});
    for (const char* text : {"2500", "660", "2120"}) EXPECT_NE(isoDxf.find(text), std::string::npos) << text;
    // Visible lines thick, dimensions thin.
    bool visible = false, dimension = false;
    for (const Primitive& p : d.sheets[0].primitives)
        if (const Line* l = std::get_if<Line>(&p)) {
            if (l->style == LineStyle::Visible) visible = visible || l->weight >= 0.5;
            if (l->style == LineStyle::Dimension) dimension = dimension || l->weight <= 0.18;
        }
    EXPECT_TRUE(visible && dimension);
}

TEST(OverviewDrawing, ElevationAndPlanShareTheUAxisOnTheSheet) {
    OverviewOptions options;
    options.sheet.format = PaperFormat::A1;
    auto r = generateOverviewDrawing(kitchen(), options);
    ASSERT_TRUE(r.ok());
    const PlacedView *elevation = nullptr, *plan = nullptr;
    for (const PlacedView& v : r.value().sheets[0].views) {
        if (v.viewId == "overview/run.1/elevation") elevation = &v;
        if (v.viewId == "overview/run.1/plan") plan = &v;
    }
    ASSERT_TRUE(elevation && plan);
    EXPECT_TRUE(near(elevation->placement.origin.x, plan->placement.origin.x));
    EXPECT_GT(elevation->placement.origin.y, plan->placement.origin.y); // plan below the elevation
}

TEST(OverviewDrawing, TwoRunsGetTheirOwnViewsAndAProjectIsometric) {
    domain::Model m = kitchen();
    m.assemblies.push_back(boxItem("L1", domain::PartRole::Generic, 600, 560, 720, {3000, 0, 0}, 90));
    auto r = generateOverviewDrawing(m, {});
    ASSERT_TRUE(r.ok()) << r.error().message;
    EXPECT_EQ(r.value().views.size(), 4u);
    EXPECT_EQ(r.value().pictorials.size(), 1u);
    bool run2 = false;
    for (const auto& v : r.value().views) run2 = run2 || v.view.id == "overview/run.2/elevation";
    EXPECT_TRUE(run2);
}

TEST(OverviewDrawing, FailuresNameTheProblem) {
    OverviewOptions none;
    none.elevations = none.plans = none.isometric = false;
    auto a = generateOverviewDrawing(kitchen(), none);
    ASSERT_FALSE(a.ok());
    EXPECT_EQ(a.error().code, core::ErrorCode::InvalidArgument);

    OverviewOptions missing;
    missing.assemblyIds = {"nope"};
    auto b = generateOverviewDrawing(kitchen(), missing);
    ASSERT_FALSE(b.ok());
    EXPECT_EQ(b.error().code, core::ErrorCode::NotFound);
    EXPECT_NE(b.error().message.find("'nope'"), std::string::npos);

    auto c = generateOverviewDrawing(domain::Model{}, {});
    ASSERT_FALSE(c.ok());
    EXPECT_EQ(c.error().code, core::ErrorCode::NotFound);

    OverviewOptions oneToOne;
    oneToOne.sheet.scale = ScaleRequest::explicitScale(1, 1);
    auto d = generateOverviewDrawing(kitchen(), oneToOne);
    ASSERT_FALSE(d.ok());
    EXPECT_EQ(d.error().code, core::ErrorCode::ConstraintViolation);
    EXPECT_NE(d.error().message.find("1:1"), std::string::npos);
}

TEST(OverviewDrawing, TooLargeForOneSheetSplitsIntoSeveralSheets) {
    // A4 portrait: elevation, plan and isometric of a 2.5 m run cannot share a sheet at a useful scale.
    OverviewOptions options;
    options.sheet.format = PaperFormat::A4;
    options.sheet.orientation = PaperOrientation::Portrait;
    options.sheet.scale = ScaleRequest::explicitScale(1, 20);
    auto r = generateOverviewDrawing(kitchen(), options);
    ASSERT_TRUE(r.ok()) << r.error().message;
    EXPECT_GE(r.value().sheets.size(), 2u);
    for (const Sheet& s : r.value().sheets) EXPECT_TRUE(near(s.scale.factor(), 0.05));
    EXPECT_EQ(r.value().views.size(), 2u);
    EXPECT_EQ(r.value().pictorials.size(), 1u);
}

TEST(OverviewDrawing, RotatedRunGivesTheSameDimensionsAsTheAlignedOne) {
    // The kitchen rotated by 90 degrees about Z in the room: every item placement turned.
    domain::Model m = kitchen();
    const Transform turn = Transform::rotationZ(90);
    for (domain::Assembly& a : m.assemblies) a.placement = turn * a.placement;
    const auto runs = detectRuns(m);
    ASSERT_EQ(runs.size(), 1u);
    EXPECT_TRUE(near(runs.front().yawDeg, 90, 1e-9));
    const View v = generateAssemblyView(runAssembly(m, runs.front()), ViewKind::Front, {});
    const auto dims = runElevationDimensions(runs.front(), v, 0.1, DimensionStyle{});
    EXPECT_TRUE(near(value(dims, v.id + "/dim.length"), 2500));
    EXPECT_TRUE(near(value(dims, v.id + "/dim.gap[A..B]"), 50));
    EXPECT_TRUE(near(value(dims, v.id + "/dim.wall.gap[W1..W2]"), 100));
}

} // namespace
} // namespace fos::drawings
