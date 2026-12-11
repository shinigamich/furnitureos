// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/drawings/sheet.hpp"

#include <algorithm>
#include <cmath>

namespace fos::drawings {

core::Result<PaperSize> paperSize(PaperFormat format, PaperOrientation orientation, PaperSize custom) {
    PaperSize p;
    switch (format) {
    case PaperFormat::A4: p = {210, 297}; break;
    case PaperFormat::A3: p = {297, 420}; break;
    case PaperFormat::A2: p = {420, 594}; break;
    case PaperFormat::A1: p = {594, 841}; break;
    case PaperFormat::Custom:
        if (!(custom.width > 0 && custom.height > 0) || !std::isfinite(custom.width) || !std::isfinite(custom.height))
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "Custom paper size " + core::formatLength(custom.width) + " x " +
                                       core::formatLength(custom.height) + " mm is not valid; both sides must be positive.");
        p = custom;
        break;
    }
    const bool portrait = orientation == PaperOrientation::Portrait;
    if ((portrait && p.width > p.height) || (!portrait && p.width < p.height)) std::swap(p.width, p.height);
    return p;
}

const char* toString(PaperFormat f) noexcept {
    switch (f) {
    case PaperFormat::A4: return "A4";
    case PaperFormat::A3: return "A3";
    case PaperFormat::A2: return "A2";
    case PaperFormat::A1: return "A1";
    case PaperFormat::Custom: return "custom";
    }
    return "?";
}

const char* toString(TitleBlockStyle s) noexcept {
    switch (s) {
    case TitleBlockStyle::Simple: return "simple";
    case TitleBlockStyle::Eskd: return "eskd";
    }
    return "?";
}

std::string Scale::text() const {
    return core::formatLength(numerator, 3) + ":" + core::formatLength(denominator, 3);
}

const std::vector<Scale>& standardScales() {
    static const std::vector<Scale> scales = {{1, 1}, {1, 2}, {1, 5}, {1, 10}, {1, 20}, {1, 50}, {1, 100}};
    return scales;
}

namespace {

Line line(Vec2 a, Vec2 b, LineStyle style, double weight, const char* element) {
    return Line{a, b, style, weight, {}, element};
}

Text text(Vec2 pos, double height, std::string value, std::string element, HAlign h = HAlign::Left,
          VAlign v = VAlign::Baseline) {
    Text t;
    t.position = pos;
    t.height = height;
    t.hAlign = h;
    t.vAlign = v;
    t.text = std::move(value);
    t.elementId = std::move(element);
    return t;
}

void addRect(std::vector<Primitive>& out, const Rect2& r, LineStyle style, double weight, const char* element) {
    Polyline p;
    p.points = {r.min, {r.max.x, r.min.y}, r.max, {r.min.x, r.max.y}};
    p.closed = true;
    p.style = style;
    p.weight = weight;
    p.elementId = element;
    out.emplace_back(std::move(p));
}

constexpr double kTitleWidth = 180.0, kTitleHeight = 28.0, kNoteHeight = 2.5, kNoteStep = 3.5, kPad = 4.0;

double calibrationHeight(const CalibrationOptions& c) {
    const double notes = static_cast<double>(c.noteLines.size()) * kNoteStep;
    switch (c.kind) {
    case CalibrationKind::None: return 0.0;
    case CalibrationKind::Line100: return notes + 2.0 + 3.5 + 1.0 + kNoteHeight; // ticks 3.5, gap, label
    case CalibrationKind::Rectangle10050: return notes + 2.0 + 50.0;
    }
    return 0.0;
}

/// Draws the calibration block with its bottom-left corner at `c`.
void addCalibration(std::vector<Primitive>& out, const CalibrationOptions& opt, Vec2 c) {
    const std::size_t n = opt.noteLines.size();
    for (std::size_t i = 0; i < n; ++i)
        out.emplace_back(text({c.x, c.y + static_cast<double>(n - 1 - i) * kNoteStep + 0.6}, kNoteHeight,
                              opt.noteLines[i], "sheet/calibration.note"));
    const double y = c.y + static_cast<double>(n) * kNoteStep + 2.0;
    const std::string unit = opt.unit.empty() ? std::string() : " " + opt.unit;
    if (opt.kind == CalibrationKind::Line100) {
        out.emplace_back(line({c.x, y}, {c.x + 100.0, y}, LineStyle::Visible, 0.35, "sheet/calibration.line"));
        for (int i = 0; i <= 10; ++i) {
            const double x = c.x + 10.0 * i;
            const double h = (i % 5 == 0) ? 3.5 : 2.0;
            out.emplace_back(line({x, y}, {x, y + h}, LineStyle::Thin, 0.18, "sheet/calibration.tick"));
        }
        out.emplace_back(text({c.x + 50.0, y + 4.5}, kNoteHeight, core::formatLength(100.0) + unit,
                              "sheet/calibration.label", HAlign::Center));
    } else if (opt.kind == CalibrationKind::Rectangle10050) {
        addRect(out, {{c.x, y}, {c.x + 100.0, y + 50.0}}, LineStyle::Visible, 0.35, "sheet/calibration.rect");
        out.emplace_back(text({c.x + 50.0, y + 25.0}, kNoteHeight,
                              core::formatLength(100.0) + " \xC3\x97 " + core::formatLength(50.0) + unit,
                              "sheet/calibration.label", HAlign::Center, VAlign::Middle));
    }
}

void addTitleBlock(std::vector<Primitive>& out, const SheetOptions& opt, const Scale& scale, const Rect2& tb) {
    const double f = tb.width() / kTitleWidth;
    const double x0 = tb.min.x, y0 = tb.min.y, yMid = y0 + kTitleHeight * 0.5, y1 = tb.max.y;
    addRect(out, tb, LineStyle::Visible, 0.5, "sheet/titleblock");
    const auto thin = [&](Vec2 a, Vec2 b) { out.emplace_back(line(a, b, LineStyle::Thin, 0.25, "sheet/titleblock")); };
    thin({x0, yMid}, {tb.max.x, yMid});
    thin({x0 + 90 * f, yMid}, {x0 + 90 * f, y1});
    for (const double x : {50.0, 90.0, 135.0}) thin({x0 + x * f, y0}, {x0 + x * f, yMid});
    const auto cell = [&](double x, double yBottom, double yTop, const std::string& label, const std::string& value,
                          const char* key, double valueHeight) {
        const std::string id = std::string("sheet/title.") + key;
        out.emplace_back(text({x0 + x * f + 1.5, yTop - 1.2}, 1.8, label, id + ".label", HAlign::Left, VAlign::Top));
        out.emplace_back(text({x0 + x * f + 1.5, yBottom + 3.0}, valueHeight, value, id));
    };
    const TitleBlockData& d = opt.title;
    cell(0, yMid, y1, opt.labels.project, d.project, "project", 4.0);
    cell(90, yMid, y1, opt.labels.title, d.title, "title", 4.0);
    cell(0, y0, yMid, opt.labels.author, d.author, "author", 3.5);
    cell(50, y0, yMid, opt.labels.date, d.date, "date", 3.5);
    cell(90, y0, yMid, opt.labels.scale, scale.text(), "scale", 3.5);
    cell(135, y0, yMid, opt.labels.sheet, std::to_string(d.sheetNumber) + "/" + std::to_string(d.sheetCount), "sheet",
         3.5);
}

// --- ESKD (GOST 2.104 form 1) ---------------------------------------------------------------
constexpr double kEskdWidth = 185.0, kEskdHeight = 55.0, kEskdLeft = 20.0, kEskdOther = 5.0;
constexpr double kColumn26Width = 70.0, kColumn26Height = 14.0;
constexpr double kEskdThick = 0.5, kEskdThin = 0.25;

/// Text height that keeps `value` within `width` (estimateTextWidth), at most `height`.
double fitHeight(const std::string& value, double width, double height) {
    const double w = estimateTextWidth(value, height);
    return w > width && w > 0 ? height * width / w : height;
}

/// The code points of a UTF-8 string, one string each.
std::vector<std::string> codePoints(const std::string& s) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        std::size_t n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 1;
        if (i + n > s.size()) n = 1;
        out.push_back(s.substr(i, n));
        i += n;
    }
    return out;
}

void addEskdTitleBlock(std::vector<Primitive>& out, const SheetOptions& opt, const Scale& scale, Vec2 o) {
    const char* tbId = "sheet/titleblock";
    const auto seg = [&](double x1, double y1, double x2, double y2, bool thick) {
        out.emplace_back(line({o.x + x1, o.y + y1}, {o.x + x2, o.y + y2}, thick ? LineStyle::Visible : LineStyle::Thin,
                              thick ? kEskdThick : kEskdThin, tbId));
    };
    addRect(out, {o, {o.x + kEskdWidth, o.y + kEskdHeight}}, LineStyle::Visible, kEskdThick, tbId);
    // Left part: columns and rows.
    seg(7, 30, 7, 55, true);
    for (const double x : {17.0, 40.0, 55.0, 65.0}) seg(x, 0, x, 55, true);
    seg(0, 30, 65, 30, true);
    seg(0, 35, 65, 35, true);
    for (const double y : {5.0, 10.0, 15.0, 20.0, 25.0, 40.0, 45.0, 50.0}) seg(0, y, 65, y, false);
    // Middle and right part.
    seg(65, 40, 185, 40, true);
    seg(65, 15, 185, 15, true);
    seg(135, 0, 135, 40, true);
    seg(135, 20, 185, 20, true);
    seg(135, 35, 185, 35, true);
    seg(150, 20, 150, 40, true);
    seg(167, 20, 167, 40, true);
    seg(140, 20, 140, 35, false);
    seg(145, 20, 145, 35, false);
    seg(155, 15, 155, 20, false);

    const auto put = [&](double x, double y, double width, double height, const std::string& value,
                         const std::string& id, HAlign h) {
        if (value.empty()) return;
        out.emplace_back(text({o.x + x, o.y + y}, fitHeight(value, width, height), value, id, h, VAlign::Middle));
    };
    const EskdTitleLabels& l = opt.eskdLabels;
    const TitleBlockData& d = opt.title;
    const EskdTitleData& e = opt.eskd;
    const std::string pre = "sheet/title.";
    // Change-table header (row [30,35]).
    put(3.5, 32.5, 6.4, 2.5, l.change, pre + "change.rev.label", HAlign::Center);
    put(12.0, 32.5, 9.4, 2.5, l.changeSheet, pre + "change.sheet.label", HAlign::Center);
    put(28.5, 32.5, 22.4, 2.5, l.document, pre + "change.document.label", HAlign::Center);
    put(47.5, 32.5, 14.4, 2.5, l.signature, pre + "change.signature.label", HAlign::Center);
    put(60.0, 32.5, 9.4, 2.5, l.date, pre + "change.date.label", HAlign::Center);
    // Signature rows.
    EskdSignatory developer = e.developer;
    if (developer.surname.empty()) developer.surname = d.author;
    if (developer.date.empty()) developer.date = d.date;
    const struct {
        double y;
        const std::string* caption;
        const EskdSignatory* who;
        const char* key;
    } rows[] = {{27.5, &l.developer, &developer, "developer"},   {22.5, &l.checker, &e.checker, "checker"},
                {17.5, &l.techControl, &e.techControl, "techControl"}, {7.5, &l.normControl, &e.normControl, "normControl"},
                {2.5, &l.approver, &e.approver, "approver"}};
    for (const auto& r : rows) {
        put(1.0, r.y, 15.4, 2.5, *r.caption, pre + r.key + ".label", HAlign::Left);
        put(18.0, r.y, 21.4, 2.5, r.who->surname, pre + r.key, HAlign::Left);
        put(60.0, r.y, 9.4, 2.5, r.who->date, pre + r.key + ".date", HAlign::Center);
    }
    // Middle: name (1), material (3); designation (2).
    put(100.0, 27.5, 68.0, 5.0, d.title, pre + "title", HAlign::Center);
    put(100.0, 7.5, 68.0, 3.5, e.material, pre + "material", HAlign::Center);
    const std::string& designation = e.designation.empty() ? d.project : e.designation;
    put(125.0, 47.5, 118.0, 5.0, designation, pre + "designation", HAlign::Center);
    // Right: letter (4), mass (5), scale (6), sheet (7), sheets (8), organisation (9).
    put(142.5, 37.5, 14.4, 2.5, l.letter, pre + "letter.label", HAlign::Center);
    put(158.5, 37.5, 16.4, 2.5, l.mass, pre + "mass.label", HAlign::Center);
    put(176.0, 37.5, 17.4, 2.5, l.scale, pre + "scale.label", HAlign::Center);
    const std::vector<std::string> letters = codePoints(e.letter);
    for (std::size_t i = 0; i < letters.size() && i < 3; ++i)
        put(137.5 + 5.0 * static_cast<double>(i), 27.5, 4.4, 3.5, letters[i], pre + "letter", HAlign::Center);
    put(158.5, 27.5, 16.0, 3.5, e.mass, pre + "mass", HAlign::Center);
    put(176.0, 27.5, 17.0, 3.5, scale.text(), pre + "scale", HAlign::Center);
    put(136.0, 17.5, 11.0, 2.5, l.sheet, pre + "sheet.label", HAlign::Left);
    put(154.0, 17.5, 6.0, 2.5, std::to_string(d.sheetNumber), pre + "sheet", HAlign::Right);
    put(156.0, 17.5, 18.0, 2.5, l.sheets, pre + "sheets.label", HAlign::Left);
    put(184.0, 17.5, 9.0, 2.5, std::to_string(d.sheetCount), pre + "sheets", HAlign::Right);
    put(160.0, 7.5, 48.0, 3.5, e.organisation, pre + "organisation", HAlign::Center);
}

/// Column 26: designation turned by 180 degrees in a 70 x 14 mm box at the top-left corner.
void addColumn26(std::vector<Primitive>& out, const SheetOptions& opt, const Rect2& frame) {
    const Rect2 box{{frame.min.x, frame.max.y - kColumn26Height}, {frame.min.x + kColumn26Width, frame.max.y}};
    addRect(out, box, LineStyle::Visible, kEskdThick, "sheet/column26");
    const std::string& designation = opt.eskd.designation.empty() ? opt.title.project : opt.eskd.designation;
    if (designation.empty()) return;
    Text t = text(box.center(), fitHeight(designation, kColumn26Width - 2.0, 5.0), designation,
                  "sheet/title.designation26", HAlign::Center, VAlign::Middle);
    t.rotationDeg = 180.0;
    out.emplace_back(std::move(t));
}

} // namespace

core::Result<Sheet> makeSheet(const SheetOptions& opt, const Scale& scale, std::string id) {
    const auto paper = paperSize(opt.format, opt.orientation, opt.custom);
    if (!paper) return paper.error();
    if (!(scale.numerator > 0 && scale.denominator > 0) || !std::isfinite(scale.factor()))
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "Drawing scale " + scale.text() + " is not valid; both numbers must be positive.");
    const bool eskd = opt.titleStyle == TitleBlockStyle::Eskd;
    const Margins m = eskd ? Margins{kEskdLeft, kEskdOther, kEskdOther, kEskdOther} : opt.margins;
    if (m.left < 0 || m.right < 0 || m.top < 0 || m.bottom < 0)
        return core::makeError(core::ErrorCode::InvalidArgument, "Sheet margins must not be negative.");
    Sheet sheet;
    sheet.id = std::move(id);
    sheet.width = paper.value().width;
    sheet.height = paper.value().height;
    sheet.scale = scale;
    sheet.frame = {{m.left, m.bottom}, {sheet.width - m.right, sheet.height - m.top}};

    const double tbWidth = eskd ? kEskdWidth : std::min(kTitleWidth, sheet.frame.width());
    const double tbHeight = eskd ? kEskdHeight : kTitleHeight;
    const double calH = calibrationHeight(opt.calibration);
    const bool hasCal = opt.calibration.kind != CalibrationKind::None;
    const bool beside = hasCal && sheet.frame.width() - tbWidth >= 115.0;
    double strip = tbHeight;
    if (hasCal) strip = beside ? std::max(tbHeight, calH + 2 * kPad) : tbHeight + calH + 2 * kPad;
    sheet.drawingArea = {{sheet.frame.min.x, sheet.frame.min.y + strip},
                         {sheet.frame.max.x, sheet.frame.max.y - (eskd ? kColumn26Height : 0.0)}};
    if (eskd && sheet.frame.width() < kEskdWidth)
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "A " + core::formatLength(sheet.width) + " x " + core::formatLength(sheet.height) +
                                   " mm sheet is too narrow for the 185 mm ESKD title block.");
    if (sheet.frame.width() < 40.0 || sheet.drawingArea.height() < 40.0 ||
        (hasCal && sheet.frame.width() < 100.0 + 2 * kPad))
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "A " + core::formatLength(sheet.width) + " x " + core::formatLength(sheet.height) +
                                   " mm sheet with these margins leaves no room for the title block" +
                                   (hasCal ? ", the 100 mm calibration mark" : "") +
                                   " and a drawing area of at least 40 x 40 mm.");

    addRect(sheet.primitives, sheet.frame, LineStyle::Border, defaultLineWeight(LineStyle::Border), "sheet/frame");
    const Rect2 tb{{sheet.frame.max.x - tbWidth, sheet.frame.min.y},
                   {sheet.frame.max.x, sheet.frame.min.y + tbHeight}};
    sheet.titleBlock = tb;
    if (eskd) {
        addEskdTitleBlock(sheet.primitives, opt, scale, tb.min);
        addColumn26(sheet.primitives, opt, sheet.frame);
    } else {
        addTitleBlock(sheet.primitives, opt, scale, tb);
    }
    if (hasCal) {
        const Vec2 corner = beside ? Vec2{sheet.frame.min.x + kPad, sheet.frame.min.y + kPad}
                                   : Vec2{sheet.frame.min.x + kPad, sheet.frame.min.y + tbHeight + kPad};
        addCalibration(sheet.primitives, opt.calibration, corner);
    }
    return sheet;
}

} // namespace fos::drawings
