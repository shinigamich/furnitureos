// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "fos/production/cost.hpp"
#include "fos/production/cut_list.hpp"
#include "fos/production/labels.hpp"
#include "fos/production/part_list.hpp"
#include "fos/production/reports.hpp"

#include <map>

/// Conversion of reports into display tables. All captions come from `Localisation`
/// (English defaults) so the application can pass Ukrainian or any other strings;
/// no user-interface language is hard-coded in the logic. Numbers are formatted with
/// `core::formatLength` (locale-independent, '.' decimal separator, trailing zeros
/// stripped). Edge codes (L1, L2, W1, W2) and face codes (A, B, ...) are the
/// architecture's identifiers and are not translated.
namespace fos::production {

struct PartListHeaders {
    std::string number = "No.", assembly = "Assembly", partId = "Part ID", name = "Name", role = "Role",
                material = "Material", length = "Length", width = "Width", thickness = "Thickness",
                cutLength = "Cut length", cutWidth = "Cut width", grain = "Grain", edgeL1 = "Edge L1",
                edgeL2 = "Edge L2", edgeW1 = "Edge W1", edgeW2 = "Edge W2", operations = "Operations";
    /// Appended only when the report contains a contoured part (see partListTable).
    std::string shape = "Shape", outlineArea = "Outline area (m2)", outlineEdges = "Outline edges";
    /// Appended only when the report contains a bent part (ADR-0009).
    std::string bend = "Bend";
    /// Appended only when a used edge band has a pre-milling allowance (ADR-0004).
    std::string preMill = "Pre-milling (mm)";
};
struct CutListHeaders {
    std::string material = "Material", thickness = "Thickness", cutLength = "Cut length",
                cutWidth = "Cut width", quantity = "Qty", length = "Finished length",
                width = "Finished width", grain = "Grain", rotationAllowed = "Rotation allowed",
                edgeL1 = "Edge L1", edgeL2 = "Edge L2", edgeW1 = "Edge W1", edgeW2 = "Edge W2",
                name = "Name", operations = "Operations", partNumbers = "Part numbers",
                partIds = "Part IDs";
    /// Appended only when the report contains a contoured part (see cutListTable).
    std::string shape = "Shape", outlineArea = "Outline area (m2)", outlineEdges = "Outline edges";
    /// Appended only when the report contains a bent part (ADR-0009).
    std::string bend = "Bend";
    /// Appended only when a used edge band has a pre-milling allowance (ADR-0004).
    std::string preMill = "Pre-milling (mm)";
};
struct MaterialHeaders {
    std::string material = "Material", thickness = "Thickness", parts = "Parts",
                finishedArea = "Finished area (m2)", cutArea = "Cut area (m2)",
                sheetLength = "Sheet length", sheetWidth = "Sheet width",
                sheetsLowerBound = "Sheets (area lower bound)", costPerSheet = "Cost per sheet",
                costAtLowerBound = "Cost at area lower bound", note = "Note";
};
struct EdgeBandingHeaders {
    std::string edgeBand = "Edge band", thickness = "Thickness", width = "Width", edges = "Edges",
                appliedLength = "Applied length (m)", overhangAllowance = "Overhang allowance (m)",
                wasteAllowance = "Waste allowance (m)", purchaseLength = "Purchase length (m)",
                costPerMeter = "Cost per m", cost = "Cost", note = "Note";
};
struct HardwareHeaders {
    std::string hardware = "Hardware", manufacturer = "Manufacturer", article = "Article",
                quantity = "Qty", length = "Total length (m)", unitCost = "Unit cost", total = "Total",
                dimensionsVerified = "Dimensions verified", note = "Note";
};
struct MachiningHeaders {
    std::string number = "No.", assembly = "Assembly", partId = "Part ID", name = "Name",
                holes = "Holes (count x diameter @ face)", holeCount = "Holes", grooves = "Grooves",
                grooveLength = "Groove length", pockets = "Pockets";
    /// Appended only when some part has routed contours (see machiningTable).
    std::string routedContours = "Routed contours", routingLength = "Routing length";
};
struct LabelHeaders {
    std::string number = "No.", project = "Project", assembly = "Assembly", name = "Name",
                partId = "Part ID", length = "Length", width = "Width", thickness = "Thickness",
                cutLength = "Cut length", cutWidth = "Cut width", material = "Material",
                edgeCode = "Edges (L1 L2 W1 W2)", quantity = "Qty index";
};
struct CostHeaders {
    std::string category = "Category", item = "Item", quantity = "Quantity", unit = "Unit",
                unitCost = "Unit cost", cost = "Cost", currency = "Currency", note = "Note";
};
struct SummaryHeaders {
    std::string assembly = "Assembly", parts = "Parts", hardware = "Hardware items",
                operations = "Operations", finishedArea = "Finished area (m2)", width = "Width",
                depth = "Depth", height = "Height";
};

/// Words that appear inside cells.
struct Terms {
    std::string yes = "yes", no = "no";
    std::string missing = "MISSING";          ///< Missing material / edge band reference.
    std::string unknownDefinition = "UNKNOWN DEFINITION";
    std::string unverified = "dimensions not verified";
    std::string priceUnknown = "price unknown";
    std::string noSheetSize = "no sheet size";
    std::string grainNone = "none", grainAlongLength = "along length", grainAlongWidth = "along width";
    std::string materials = "Materials", edgeBanding = "Edge banding", hardware = "Hardware";
    std::string subtotal = "Subtotal", total = "Total";
    std::string sheets = "sheets", meters = "m", pieces = "pcs";
    std::string areaLowerBound = "area lower bound - real sheet count comes from the cutting optimiser";
    std::string suppliedSheetCount = "supplied sheet count";
    std::string totalIsLowerBound = "lower bound (materials at area lower bound)";
    std::string totalIncomplete = "incomplete (some prices unknown)";
    /// Marks contoured parts (Shape column, label edge code).
    std::string shaped = "shaped";
    /// Bent parts (ADR-0009), see bendCell(): "bent R300 inner, 90°, inside face A, straights 100 / 50,
    /// developed on neutral".
    std::string bent = "bent", bendInner = "inner", bendNeutral = "neutral", bendOuter = "outer",
                bendInsideFace = "inside face", bendStraights = "straights", bendDevelopedOn = "developed on";
    /// First part of preMillNote().
    std::string preMillNote = "Cut sizes include the pre-milling allowance of the edgebander (cut size = finished "
                              "size - band thickness + allowance on each banded edge)";
    /// Role captions; roles not listed fall back to `domain::toString(PartRole)`.
    std::map<domain::PartRole, std::string> roles;
};

struct Localisation {
    PartListHeaders partList;
    CutListHeaders cutList;
    MaterialHeaders materials;
    EdgeBandingHeaders edgeBanding;
    HardwareHeaders hardware;
    MachiningHeaders machining;
    LabelHeaders labels;
    CostHeaders cost;
    SummaryHeaders summary;
    Terms terms;
};

/// Decimal places per quantity kind (rounding half away from zero, zeros stripped).
struct NumberFormat {
    int length = core::kDisplayDecimals; ///< mm values.
    int area = 4;                        ///< m2 values.
    int meters = 3;                      ///< m values.
    int money = 2;
};

/// Contoured parts (ADR-0008): when at least one row is shaped, the part list and cut list get
/// three extra trailing columns - Shape (`Terms::shaped` or empty), Outline area (m2, exact
/// outline minus cut-outs; empty for rectangles) and Outline edges (one character per outline
/// segment: '1' banded, '0' raw, '?' missing band) - and the label table shows
/// "<shaped> <outline code>" in the edge-code column. The machining table gets Routed contours
/// and Routing length when some part is routed. Reports of rectangular parts only are
/// unchanged, column for column.
/// Bent parts (ADR-0009): when at least one row is bent, the part list and cut list get a trailing
/// Bend column (bendCell() or empty), and the label table appends bendCell() to the edge code.
/// Reports without bent parts are unchanged, column for column.
/// Pre-milling (ADR-0004): when at least one part has a band with an allowance, the part list and
/// cut list get a last Pre-milling column: allowance per banded edge ("L1 0.5, W2 0.5"; shaped
/// parts: the distinct allowances of the outline, "0.5 / 0.3"). Other reports are unchanged.
/// "<bent> R<radius> <surface>, <angle>°, <inside face> A|B, <straights> <before> / <after>,
/// <developed on> <surface>", numbers with `lengthDecimals` (angle: 2 decimals).
std::string bendCell(const domain::PartBend& bend, double straightAfter, const Terms& terms, int lengthDecimals);

/// Header note for documents with a cut list: "<Terms::preMillNote>: ABS 2 mm 0.5 mm, ... ."
/// naming every used band with an allowance (list order); empty when there is none.
std::string preMillNote(const CutList& r, const Terms& terms = {}, const NumberFormat& nf = {});

Table partListTable(const PartList& r, const Localisation& loc = {}, const NumberFormat& nf = {});
Table cutListTable(const CutList& r, const Localisation& loc = {}, const NumberFormat& nf = {});
Table materialTable(const MaterialReport& r, const Localisation& loc = {}, const NumberFormat& nf = {});
Table edgeBandingTable(const EdgeBandingReport& r, const Localisation& loc = {}, const NumberFormat& nf = {});
Table hardwareTable(const HardwareReport& r, const Localisation& loc = {}, const NumberFormat& nf = {});
Table machiningTable(const MachiningSummary& r, const Localisation& loc = {}, const NumberFormat& nf = {});
Table labelTable(const LabelSet& r, const Localisation& loc = {}, const NumberFormat& nf = {});
/// One line per cost item, a subtotal per category and a final total row.
Table costTable(const CostEstimate& r, const Localisation& loc = {}, const NumberFormat& nf = {});
/// One row per assembly (envelope W x D x H).
Table summaryTable(const ProjectSummary& r, const Localisation& loc = {}, const NumberFormat& nf = {});

} // namespace fos::production
