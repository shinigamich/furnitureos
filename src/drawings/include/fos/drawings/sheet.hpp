// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/core/result.hpp"
#include "fos/drawings/primitives.hpp"
#include "fos/drawings/view.hpp"

#include <string>
#include <vector>

/// Sheets: paper, frame, title block, calibration mark, drawing scale.
/// All coordinates are PAPER space (mm, origin bottom-left, Y up).
namespace fos::drawings {

enum class PaperFormat { A4, A3, A2, A1, Custom };
enum class PaperOrientation { Portrait, Landscape };

struct PaperSize {
    double width = 0, height = 0; ///< mm, as oriented.
};

/// ISO 216 sizes: A4 210x297, A3 297x420, A2 420x594, A1 594x841 (portrait).
/// For Custom, `custom` is given in portrait or landscape freely and is re-oriented:
/// Portrait -> width <= height, Landscape -> width >= height.
/// Fails (InvalidArgument) for a custom size that is not positive.
core::Result<PaperSize> paperSize(PaperFormat format, PaperOrientation orientation, PaperSize custom = {});
const char* toString(PaperFormat f) noexcept;

struct Margins {
    double left = 20, right = 10, top = 10, bottom = 10; ///< mm (filing margin on the left).
};

/// Drawing scale numerator:denominator (paper : model). 1:10 -> factor 0.1.
struct Scale {
    double numerator = 1, denominator = 1;
    double factor() const noexcept { return numerator / denominator; }
    /// "1:10", "2:1", "1:7.5" (core::formatLength formatting, 3 decimals).
    std::string text() const;
};

/// Standard reduction scales tried by fit-to-page, largest first:
/// 1:1, 1:2, 1:5, 1:10, 1:20, 1:50, 1:100.
const std::vector<Scale>& standardScales();

struct ScaleRequest {
    enum class Mode {
        FitToPage, ///< Largest scale of standardScales() at which everything fits.
        Explicit   ///< Exactly `scale`; generation fails when the views do not fit.
    };
    Mode mode = Mode::FitToPage;
    Scale scale{}; ///< Used for Mode::Explicit (any positive ratio; custom scales allowed).

    static ScaleRequest fit() { return {}; }
    static ScaleRequest explicitScale(double numerator, double denominator) {
        return {Mode::Explicit, {numerator, denominator}};
    }
};

/// Captions of the title block. Defaults are English; replace for localisation.
struct TitleBlockLabels {
    std::string project = "Project";
    std::string title = "Title";
    std::string author = "Author";
    std::string date = "Date";
    std::string scale = "Scale";
    std::string sheet = "Sheet";
};

struct TitleBlockData {
    std::string project;
    std::string title;
    std::string author;
    std::string date; ///< Supplied by the caller; this module never reads the clock.
    int sheetNumber = 1;
    int sheetCount = 1;
};

/// Frame and title block of a sheet.
enum class TitleBlockStyle {
    /// Border frame inside SheetOptions::margins and the 180 x 28 mm title block (default).
    Simple,
    /// ESKD / DSTU (GOST 2.301, GOST 2.104 / ДСТУ ГОСТ 2.104): frame 20 mm from the left paper
    /// edge and 5 mm from the others (SheetOptions::margins are ignored), main title block
    /// form 1 (185 x 55 mm) in the bottom-right corner of the frame and the additional column
    /// 26 (70 x 14 mm, document designation turned by 180 degrees) in the top-left corner of
    /// the frame. Layout: see makeSheet().
    Eskd
};
/// "simple", "eskd".
const char* toString(TitleBlockStyle s) noexcept;

/// Captions of the ESKD title block (form 1). Defaults are English; the app supplies the
/// translated ones (Ukrainian: Розроб., Перев., Т.контр., Н.контр., Затв., Зм., Арк.,
/// № докум., Підп., Дата, Літ., Маса, Масштаб, Аркуш, Аркушів).
struct EskdTitleLabels {
    std::string developer = "Drawn";   ///< Розроб.
    std::string checker = "Checked";   ///< Перев.
    std::string techControl = "Tech."; ///< Т.контр.
    std::string normControl = "Std.";  ///< Н.контр.
    std::string approver = "Appr.";    ///< Затв.
    std::string change = "Rev.";       ///< Зм.
    std::string changeSheet = "Sh.";   ///< Арк. (column of the change table)
    std::string document = "Doc. No."; ///< № докум.
    std::string signature = "Sign.";   ///< Підп.
    std::string date = "Date";         ///< Дата
    std::string letter = "Lit.";       ///< Літ.
    std::string mass = "Mass";         ///< Маса
    std::string scale = "Scale";       ///< Масштаб
    std::string sheet = "Sheet";       ///< Аркуш
    std::string sheets = "Sheets";     ///< Аркушів
};

/// A person in the signature rows of the ESKD title block: column 11 surname, column 13
/// date. The signature column 12 is always left empty (handwritten signature).
struct EskdSignatory {
    std::string surname;
    std::string date;
    bool operator==(const EskdSignatory&) const = default;
};

/// Fields of the ESKD title block that TitleBlockData does not have (column numbers of
/// GOST 2.104). Name (column 1) = TitleBlockData::title, scale (6) = the sheet scale, sheet
/// (7) / sheets (8) = TitleBlockData::sheetNumber / sheetCount.
struct EskdTitleData {
    std::string designation;  ///< Columns 2 and 26; empty = TitleBlockData::project.
    std::string material;     ///< Column 3.
    std::string mass;         ///< Column 5 as printed (kg); empty = blank.
    std::string letter;       ///< Column 4 (litera, e.g. "О", "А"); one character per cell, 3 cells.
    std::string organisation; ///< Column 9.
    /// Rows Розроб. / Перев. / Т.контр. / Н.контр. / Затв. An empty developer surname / date
    /// falls back to TitleBlockData::author / date.
    EskdSignatory developer, checker, techControl, normControl, approver;
    bool operator==(const EskdTitleData&) const = default;
};

enum class CalibrationKind {
    None,
    Line100,       ///< 100 mm horizontal line with ticks every 10 mm.
    Rectangle10050 ///< 100 mm x 50 mm rectangle.
};

struct CalibrationOptions {
    CalibrationKind kind = CalibrationKind::Line100;
    std::string unit = "mm"; ///< Unit suffix of the generated size label ("100 mm" / "100 x 50 mm").
    /// Note printed under the mark (one Text per entry). Default English.
    std::vector<std::string> noteLines = {
        "Print at 100 % (\"actual size\"), without \"fit to page\".",
        "Check with a ruler: the mark above must measure exactly the size stated."};
};

struct SheetOptions {
    PaperFormat format = PaperFormat::A3;
    PaperOrientation orientation = PaperOrientation::Landscape;
    PaperSize custom{};
    Margins margins;
    TitleBlockData title;
    TitleBlockLabels labels;
    CalibrationOptions calibration;
    ScaleRequest scale;
    TitleBlockStyle titleStyle = TitleBlockStyle::Simple;
    EskdTitleData eskd;         ///< TitleBlockStyle::Eskd only.
    EskdTitleLabels eskdLabels; ///< TitleBlockStyle::Eskd only.
};

/// A view as placed on a sheet; lets a UI convert between paper and view coordinates.
struct PlacedView {
    std::string viewId;
    ViewPlacement placement;
    Rect2 paperBounds; ///< Paper box of the view including its annotations.
};

struct Sheet {
    std::string id;
    double width = 0, height = 0; ///< Paper size, mm.
    Scale scale;                  ///< Scale of the views (also printed in the title block).
    Rect2 frame;                  ///< Border frame.
    Rect2 drawingArea;            ///< Area inside the frame left for views.
    Rect2 titleBlock;             ///< Outer box of the (main) title block.
    std::vector<Primitive> primitives;
    std::vector<PlacedView> views;
};

/// Creates a sheet with border frame, title block (bottom-right, 180 x 28 mm or the
/// frame width if narrower) and calibration mark. The calibration block sits to the
/// left of the title block when at least 115 mm are free there, otherwise above it;
/// `drawingArea` is what remains above. Element ids: "sheet/frame",
/// "sheet/title.<project|title|author|date|scale|sheet>[.label]", "sheet/titleblock",
/// "sheet/calibration.line" (exactly 100 mm long), "sheet/calibration.tick",
/// "sheet/calibration.rect" (exactly 100 x 50 mm), "sheet/calibration.label",
/// "sheet/calibration.note".
///
/// TitleBlockStyle::Eskd (all sizes mm, x from the left edge and y from the bottom edge of the
/// 185 x 55 title block, form 1 of GOST 2.104):
///   columns x = 0 | 7 | 17 | 40 | 55 | 65 (left part: Зм. 7, Арк. 10, № докум. 23, Підп. 15,
///   Дата 10; in the signature rows the first two cells form one 17 mm caption cell);
///   left part 11 rows of 5 mm: signature rows Затв. [0,5], Н.контр. [5,10], free row [10,15],
///   Т.контр. [15,20], Перев. [20,25], Розроб. [25,30], change-table header [30,35] and four
///   change rows [35,55];
///   middle x 65..135: material (column 3) [0,15], name (column 1) [15,40];
///   designation (column 2) x 65..185, y [40,55];
///   right x 135..185: organisation (column 9) [0,15]; Аркуш x 135..155 and Аркушів x 155..185
///   at [15,20]; values of Літ. (three 5 mm cells x 135..150), Маса (x 150..167) and Масштаб
///   (x 167..185) at [20,35] under their captions at [35,40].
/// Frame lines and the outline / main divisions of the title block are thick (0.7 / 0.5 mm),
/// row lines thin. Element ids: "sheet/frame", "sheet/titleblock" (all title block lines),
/// "sheet/title.<title|designation|material|mass|letter|scale|sheet|sheets|organisation>",
/// "sheet/title.<developer|checker|techControl|normControl|approver>[.label|.date]",
/// "sheet/title.change.<column>.label", "sheet/title.mass|letter|scale|sheet|sheets.label",
/// "sheet/column26" (box) and "sheet/title.designation26" (text turned by 180 degrees).
/// `drawingArea` excludes the strip of the title block (and the calibration block) and the
/// 14 mm of column 26 at the top.
///
/// Fails (InvalidArgument) when paper or margins are invalid or leave less than
/// 40 x 40 mm for drawing (ESKD: when the frame is narrower than the 185 mm title block).
core::Result<Sheet> makeSheet(const SheetOptions& options, const Scale& scale, std::string id = "sheet");

} // namespace fos::drawings
