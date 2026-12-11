// SPDX-License-Identifier: AGPL-3.0-only
// ESKD / DSTU sheet format: frame (GOST 2.301) and main title block form 1 (GOST 2.104).
// Every expected coordinate below is worked out by hand from the form: 185 x 55 mm block in the
// bottom-right corner of a frame 20 mm from the left paper edge and 5 mm from the others.
#include "fos/drawings/drafting_render.hpp"
#include "fos/drawings/svg.hpp"
#include "test_util.hpp"

#include <algorithm>

namespace fos::drawings {
namespace {

using testing::near;
using testing::samePoint;

const Text* findText(const Sheet& s, const std::string& elementId) {
    for (const Primitive& p : s.primitives)
        if (const Text* t = std::get_if<Text>(&p); t && t->elementId == elementId) return t;
    return nullptr;
}

bool hasLine(const Sheet& s, Vec2 a, Vec2 b, LineStyle style) {
    for (const Primitive& p : s.primitives)
        if (const Line* l = std::get_if<Line>(&p); l && l->elementId == "sheet/titleblock" && l->style == style &&
                                                   ((samePoint(l->a, a) && samePoint(l->b, b)) ||
                                                    (samePoint(l->a, b) && samePoint(l->b, a))))
            return true;
    return false;
}

std::size_t countElement(const Sheet& s, const std::string& elementId) {
    return static_cast<std::size_t>(std::count_if(s.primitives.begin(), s.primitives.end(),
                                                  [&](const Primitive& p) { return elementIdOf(p) == elementId; }));
}

SheetOptions eskdOptions(PaperFormat f, PaperOrientation o) {
    SheetOptions opt;
    opt.format = f;
    opt.orientation = o;
    opt.titleStyle = TitleBlockStyle::Eskd;
    opt.title = {"Kitchen Smith", "Side panel", "Petrenko", "2026-12-10", 2, 5};
    opt.eskd.material = "PB 18";
    opt.eskd.mass = "12.5";
    opt.eskd.letter = "О";
    opt.eskd.organisation = "Workshop";
    opt.eskd.checker = {"Koval", "11.12.26"};
    return opt;
}

} // namespace

TEST(EskdSheet, FrameAndTitleBlockOnA3Landscape) {
    const auto r = makeSheet(eskdOptions(PaperFormat::A3, PaperOrientation::Landscape), Scale{1, 5});
    ASSERT_TRUE(r.ok()) << r.error().message;
    const Sheet& s = r.value();
    // Frame: 20 mm left, 5 mm right / top / bottom on 420 x 297 (margins of SheetOptions ignored).
    EXPECT_TRUE(samePoint(s.frame.min, {20, 5}));
    EXPECT_TRUE(samePoint(s.frame.max, {415, 292}));
    // Title block: x 415 - 185 = 230 .. 415, y 5 .. 60.
    EXPECT_TRUE(samePoint(s.titleBlock.min, {230, 5}));
    EXPECT_TRUE(samePoint(s.titleBlock.max, {415, 60}));
    // Calibration fits beside (395 - 185 = 210 >= 115): strip = 55; column 26 takes 14 mm at the top.
    EXPECT_TRUE(samePoint(s.drawingArea.min, {20, 60}));
    EXPECT_TRUE(samePoint(s.drawingArea.max, {415, 278}));

    // Thick main lines (left part columns, change-table header, designation and name boxes).
    for (const double x : {17.0, 40.0, 55.0, 65.0}) EXPECT_TRUE(hasLine(s, {230 + x, 5}, {230 + x, 60}, LineStyle::Visible)) << x;
    EXPECT_TRUE(hasLine(s, {237, 35}, {237, 60}, LineStyle::Visible));   // Зм. | Арк. only above the signature rows
    EXPECT_TRUE(hasLine(s, {230, 35}, {295, 35}, LineStyle::Visible));   // under the change-table header
    EXPECT_TRUE(hasLine(s, {230, 40}, {295, 40}, LineStyle::Visible));   // above the header
    EXPECT_TRUE(hasLine(s, {295, 45}, {415, 45}, LineStyle::Visible));   // under the designation (y 40)
    EXPECT_TRUE(hasLine(s, {295, 20}, {415, 20}, LineStyle::Visible));   // over material / organisation (y 15)
    EXPECT_TRUE(hasLine(s, {365, 5}, {365, 45}, LineStyle::Visible));    // x 135
    EXPECT_TRUE(hasLine(s, {380, 25}, {380, 45}, LineStyle::Visible));   // Літ. | Маса (x 150)
    EXPECT_TRUE(hasLine(s, {397, 25}, {397, 45}, LineStyle::Visible));   // Маса | Масштаб (x 167)
    // Thin lines: rows of the left part, letter cells, sheet | sheets.
    for (const double y : {5.0, 10.0, 15.0, 20.0, 25.0, 40.0, 45.0, 50.0})
        EXPECT_TRUE(hasLine(s, {230, 5 + y}, {295, 5 + y}, LineStyle::Thin)) << y;
    EXPECT_TRUE(hasLine(s, {370, 25}, {370, 40}, LineStyle::Thin));
    EXPECT_TRUE(hasLine(s, {375, 25}, {375, 40}, LineStyle::Thin));
    EXPECT_TRUE(hasLine(s, {385, 20}, {385, 25}, LineStyle::Thin));
    // Outline (closed polyline) + 25 lines.
    EXPECT_EQ(countElement(s, "sheet/titleblock"), 26u);

    // Texts at the middle of their cells.
    const struct {
        const char* id;
        Vec2 at;
        const char* text;
    } texts[] = {
        {"sheet/title.change.rev.label", {233.5, 37.5}, "Rev."},
        {"sheet/title.change.document.label", {258.5, 37.5}, "Doc. No."},
        {"sheet/title.change.date.label", {290, 37.5}, "Date"},
        {"sheet/title.developer.label", {231, 32.5}, "Drawn"},
        {"sheet/title.developer", {248, 32.5}, "Petrenko"},       // author
        {"sheet/title.developer.date", {290, 32.5}, "2026-12-10"}, // date
        {"sheet/title.checker", {248, 27.5}, "Koval"},
        {"sheet/title.checker.date", {290, 27.5}, "11.12.26"},
        {"sheet/title.techControl.label", {231, 22.5}, "Tech."},
        {"sheet/title.normControl.label", {231, 12.5}, "Std."},
        {"sheet/title.approver.label", {231, 7.5}, "Appr."},
        {"sheet/title.title", {330, 32.5}, "Side panel"},
        {"sheet/title.material", {330, 12.5}, "PB 18"},
        {"sheet/title.designation", {355, 52.5}, "Kitchen Smith"}, // empty designation -> project
        {"sheet/title.letter.label", {372.5, 42.5}, "Lit."},
        {"sheet/title.mass.label", {388.5, 42.5}, "Mass"},
        {"sheet/title.scale.label", {406, 42.5}, "Scale"},
        {"sheet/title.letter", {367.5, 32.5}, "О"},
        {"sheet/title.mass", {388.5, 32.5}, "12.5"},
        {"sheet/title.scale", {406, 32.5}, "1:5"},
        {"sheet/title.sheet.label", {366, 22.5}, "Sheet"},
        {"sheet/title.sheet", {384, 22.5}, "2"},
        {"sheet/title.sheets.label", {386, 22.5}, "Sheets"},
        {"sheet/title.sheets", {414, 22.5}, "5"},
        {"sheet/title.organisation", {390, 12.5}, "Workshop"},
    };
    for (const auto& e : texts) {
        const Text* t = findText(s, e.id);
        ASSERT_NE(t, nullptr) << e.id;
        EXPECT_TRUE(samePoint(t->position, e.at)) << e.id << " at " << t->position.x << ", " << t->position.y;
        EXPECT_EQ(t->text, e.text) << e.id;
        EXPECT_EQ(t->vAlign, VAlign::Middle) << e.id;
    }
    // The 10-character date is scaled down to stay inside its 10 mm cell.
    const Text* date = findText(s, "sheet/title.developer.date");
    EXPECT_LE(estimateTextWidth(date->text, date->height), 9.4 + 1e-9);
    // Signature column 12 stays empty; no simple-block field is drawn.
    EXPECT_EQ(findText(s, "sheet/title.project"), nullptr);
    EXPECT_EQ(findText(s, "sheet/title.author"), nullptr);

    // Column 26: 70 x 14 at the top-left frame corner, designation turned by 180 degrees.
    bool box = false;
    for (const Primitive& p : s.primitives)
        if (const Polyline* pl = std::get_if<Polyline>(&p); pl && pl->elementId == "sheet/column26")
            box = pl->closed && samePoint(pl->points[0], {20, 278}) && samePoint(pl->points[2], {90, 292});
    EXPECT_TRUE(box);
    const Text* d26 = findText(s, "sheet/title.designation26");
    ASSERT_NE(d26, nullptr);
    EXPECT_TRUE(samePoint(d26->position, {55, 285}));
    EXPECT_TRUE(near(d26->rotationDeg, 180));
}

TEST(EskdSheet, A4PortraitPutsTheCalibrationAboveTheTitleBlock) {
    SheetOptions opt = eskdOptions(PaperFormat::A4, PaperOrientation::Portrait);
    opt.eskd.designation = "АБВГ.123456.001";
    const auto r = makeSheet(opt, Scale{1, 2});
    ASSERT_TRUE(r.ok()) << r.error().message;
    const Sheet& s = r.value();
    // 210 x 297: frame 20..205 x 5..292 is exactly 185 wide -> title block 20..205 x 5..60.
    EXPECT_TRUE(samePoint(s.frame.min, {20, 5}));
    EXPECT_TRUE(samePoint(s.frame.max, {205, 292}));
    EXPECT_TRUE(samePoint(s.titleBlock.min, {20, 5}));
    // Calibration (two note lines): 2 x 3.5 + 2 + 3.5 + 1 + 2.5 = 16 high, 4 mm padding:
    // strip = 55 + 16 + 8 = 79 -> drawing area from y 84; the mark's line at y 60 + 4 + 7 + 2 = 73.
    EXPECT_TRUE(near(s.drawingArea.min.y, 84));
    EXPECT_TRUE(near(s.drawingArea.max.y, 278));
    for (const Primitive& p : s.primitives)
        if (const Line* l = std::get_if<Line>(&p); l && l->elementId == "sheet/calibration.line") {
            EXPECT_TRUE(samePoint(l->a, {24, 73}));
            EXPECT_TRUE(near(l->b.x - l->a.x, 100));
        }
    EXPECT_EQ(findText(s, "sheet/title.designation")->text, "АБВГ.123456.001");
    EXPECT_EQ(findText(s, "sheet/title.designation26")->text, "АБВГ.123456.001");
    EXPECT_EQ(findText(s, "sheet/title.scale")->text, "1:2");
}

TEST(EskdSheet, TooNarrowPaperAndStyleNames) {
    SheetOptions opt = eskdOptions(PaperFormat::Custom, PaperOrientation::Portrait);
    opt.custom = {200, 300}; // frame 175 mm wide < 185
    const auto r = makeSheet(opt, Scale{1, 1});
    ASSERT_FALSE(r.ok());
    EXPECT_EQ(r.error().code, core::ErrorCode::InvalidArgument);
    EXPECT_NE(r.error().message.find("185"), std::string::npos);
    EXPECT_STREQ(toString(TitleBlockStyle::Simple), "simple");
    EXPECT_STREQ(toString(TitleBlockStyle::Eskd), "eskd");
}

TEST(EskdSheet, SimpleStyleIsUnchangedAndRecordsTheTitleBlockBox) {
    SheetOptions opt;
    const auto plain = makeSheet(opt, Scale{1, 10});
    opt.eskd.organisation = "ignored unless ESKD";
    const auto withData = makeSheet(opt, Scale{1, 10});
    ASSERT_TRUE(plain.ok() && withData.ok());
    EXPECT_EQ(toSvg(plain.value()), toSvg(withData.value()));
    // A3 landscape, margins 20/10/10/10: title block 180 x 28 at the bottom-right of the frame.
    EXPECT_TRUE(samePoint(plain.value().titleBlock.min, {410 - 180, 10}));
    EXPECT_TRUE(samePoint(plain.value().titleBlock.max, {410, 38}));
}

TEST(EskdSheet, PartDrawingFillsTheMaterialColumn) {
    const domain::Model m = domain::fixtures::basicCabinet();
    PartDrawingOptions opt;
    opt.sheet.titleStyle = TitleBlockStyle::Eskd;
    opt.sheet.format = PaperFormat::A3;
    auto r = generatePartDrawing(m, domain::PartId("cab1/side.left"), opt);
    ASSERT_TRUE(r.ok()) << r.error().message;
    const Text* mat = findText(r.value().sheets.front(), "sheet/title.material");
    ASSERT_NE(mat, nullptr);
    EXPECT_EQ(mat->text, "Particleboard 18 mm");
    EXPECT_EQ(findText(r.value().sheets.front(), "sheet/title.title")->text, "Left side");
    EXPECT_EQ(findText(r.value().sheets.front(), "sheet/title.mass"), nullptr); // never estimated
}

} // namespace fos::drawings
