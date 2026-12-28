// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/parameter_rows.hpp"

#include "fos/app/session.hpp"
#include "fos/core/units.hpp"
#include "fos/furniture/parameters.hpp"

#include <QCoreApplication>

#include <algorithm>
#include <charconv>
#include <iterator>
#include <map>

namespace fos::app {

using parametric::ParameterKind;

namespace {

struct Title {
    const char* name;
    const char* title;
};
/// Titles of the parameters the program makes.
constexpr Title kTitles[] = {
    {"width", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Width")},
    {"height", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Height")},
    {"depth", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Depth")},
    {"length", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Length")},
    {"x", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Position X")},
    {"y", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Position Y")},
    {"z", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Position Z")},
    {"thickness", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Board thickness")},
    {"back_thickness", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Back thickness")},
    {"front_thickness", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Front thickness")},
    {"plinth_height", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Plinth height")},
    {"plinth_setback", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Plinth setback")},
    {"back_inset", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Back inset")},
    {"groove_depth", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Groove depth")},
    {"groove_distance", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Groove from the rear")},
    {"groove_clearance", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Groove clearance")},
    {"groove_fit", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Groove extra width")},
    {"rail_width", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Rail width")},
    {"shelf_setback", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Shelf setback")},
    {"shelf_clearance", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Shelf side clearance")},
    {"shelf_pin_front", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Front shelf pin")},
    {"shelf_pin_back", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Rear shelf pin")},
    {"front_reveal", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Front reveal")},
    {"front_gap", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Gap between fronts")},
    {"front_offset", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Gap behind the front")},
    {"inset_gap", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Inset front gap")},
    {"hinge_offset", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Hinge from the end")},
    {"hinge_shelf_clearance", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Hinge to shelf")},
    {"handle_edge_offset", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Handle from the edge")},
    {"handle_end_offset", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Handle from the end")},
    {"joint_end_offset", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "First fastener")},
    {"joint_max_spacing", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Fastener spacing")},
    {"carcass_bottom", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Carcass bottom")},
    {"carcass_height", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Carcass height")},
    {"inner_width", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Inner width")},
    {"side_bottom", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Side bottom")},
    {"side_top", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Side top")},
    {"side_height", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Side height")},
    {"top_length", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Top length")},
    {"top_x", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Top position X")},
    {"bottom_length", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Bottom length")},
    {"bottom_x", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Bottom position X")},
    {"interior_bottom", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Interior bottom")},
    {"interior_top", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Interior top")},
    {"inner_height", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Inner height")},
    {"back_engagement", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Back in the groove")},
    {"back_width", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Back width")},
    {"back_height", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Back height")},
    {"back_x", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Back position X")},
    {"back_z", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Back position Z")},
    {"back_rear_y", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Back rear face Y")},
    {"interior_depth", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Interior depth")},
    {"shelf_depth", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Shelf depth")},
    {"groove_center", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Groove centre line")},
    {"groove_width", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Groove width")},
    {"overlay_outer", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Overlay at the side")},
    {"overlay_shared", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Overlay in the middle")},
    {"blind_width", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Blind part width")},
    {"corner_width_b", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Second leg length")},
    {"corner_depth_b", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Second leg depth")},
    {"niche_height", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Niche height")},
    {"appliance_gap_width", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Appliance gap width")},
    {"shelf_corner_radius", QT_TRANSLATE_NOOP("fos::app::ParameterTitle", "Shelf corner radius")},
};

/// Their descriptions, written by the furniture module; listed here for lupdate.
[[maybe_unused]] constexpr const char* kDescriptions[] = {
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Overall width"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Overall height including the plinth"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Carcass depth (front edge to rear edge of the sides)"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Carcass board thickness (synchronised from the carcass material)"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Back panel thickness (synchronised from the back material)"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Front thickness (synchronised from the front material)"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Height of the plinth / feet space below the carcass"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Plinth panel front face behind the carcass front"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Overlay back: inset from the outer carcass edges"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Grooved back: groove depth"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Grooved back: rear face of the back panel in front of the rear carcass edge"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Grooved back: clearance between each back edge and the groove bottom"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Grooved back: groove width in excess of the back thickness"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Width of the stretcher rails"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Adjustable shelf front edge behind the carcass front"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Clearance between an adjustable shelf and each supporting panel"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Front shelf pin behind the shelf front edge"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Rear shelf pin in front of the shelf rear edge"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Full overlay: front edge inside the outer cabinet envelope"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Gap between two adjacent fronts"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Gap between the carcass front and the inner face of overlay fronts"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Inset fronts: gap to the surrounding panels"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Top / bottom hinge centre from the door end"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Least distance from an intermediate hinge centre to a shelf face on the same side panel "
                      "(generic rule of thumb keeping the mounting plate and its holes clear of the shelf and its "
                      "supports)"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Door handle centre from the free door edge"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Door handle centre from the door top / bottom (HandlePosition Top / Bottom)"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "First / last joint fastener from the joint ends (at most a quarter of the joint)"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Largest joint fastener spacing"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Height of the underside of the bottom panel"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Height of the carcass box"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Clear width between the sides"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Height of the lower end of the sides"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Height of the upper end of the sides"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Length of the sides"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Length of the top panel / rails"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Left end of the top panel / rails"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Length of the bottom panel"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Left end of the bottom panel"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Height of the upper face of the bottom panel"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Height of the underside of the top panel / rails"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Clear height between bottom and top"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Depth by which a grooved back enters each groove"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Back panel size along the cabinet width"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Back panel size along the cabinet height"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Left edge of the back panel"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Lower edge of the back panel"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Depth coordinate of the rear face of the back panel"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Usable depth in front of the back panel"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Depth (part width) of adjustable shelves"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Depth coordinate of the back groove centre line"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Width of the back groove"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Full overlay: how far a front covers an outer carcass panel"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "How far a front covers a panel shared with a neighbouring front"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Clear height of the appliance niche (generic value: check the appliance's installation "
                      "sheet)"),
    QT_TRANSLATE_NOOP("fos::app::ParameterText", "Clear width of the appliance gap (generic value: check the appliance's installation sheet)"),
};

constexpr ParameterKind kGroupOrder[] = {ParameterKind::Length, ParameterKind::Count,   ParameterKind::Angle,
                                         ParameterKind::Ratio,  ParameterKind::Boolean, ParameterKind::Number};

ParameterRow makeRow(const parametric::ParameterGraph& graph, const parametric::ParameterDef& def) {
    ParameterRow row;
    row.name = def.name;
    row.kind = def.kind;
    row.value = graph.value(def.name).valueOr(0.0);
    row.expression = def.expression;
    row.description = def.description;
    row.lowerBound = def.lowerBound;
    row.upperBound = def.upperBound;
    row.integer = def.integer;
    return row;
}

std::vector<ParameterGroup> group(std::vector<ParameterRow> rows) {
    std::vector<ParameterGroup> groups;
    for (ParameterKind kind : kGroupOrder) {
        ParameterGroup g{kind, {}};
        for (auto& r : rows)
            if (r.kind == kind) g.rows.push_back(std::move(r));
        if (!g.rows.empty()) groups.push_back(std::move(g));
    }
    return groups;
}

} // namespace

std::vector<ParameterGroup> parameterGroups(const furniture::CabinetDefinition& cabinet) {
    // Ordering keys: standard inputs (0, index), derived standard (1, index), custom (2, name).
    std::map<std::string, std::size_t> standardIndex;
    const auto standard = furniture::standardParameters(cabinet.construction);
    for (std::size_t i = 0; i < standard.size(); ++i) standardIndex.emplace(standard[i].name, i);

    std::vector<ParameterRow> rows;
    for (const auto& def : cabinet.parameters.definitions()) {
        ParameterRow row = makeRow(cabinet.parameters, def);
        row.standard = furniture::isStandardParameter(def.name);
        row.derived = furniture::isDerivedParameter(def.name);
        row.pinned = cabinet.pinnedParameters.count(def.name) > 0;
        rows.push_back(std::move(row));
    }
    auto key = [&](const ParameterRow& r) {
        const auto it = standardIndex.find(r.name);
        const int tier = it == standardIndex.end() ? 2 : (r.derived ? 1 : 0);
        const std::size_t index = it == standardIndex.end() ? 0 : it->second;
        return std::tuple<int, std::size_t, std::string>(tier, index, r.name);
    };
    std::stable_sort(rows.begin(), rows.end(), [&](const ParameterRow& a, const ParameterRow& b) { return key(a) < key(b); });
    return group(std::move(rows));
}

std::vector<ParameterGroup> parameterGroups(const furniture::PanelDefinition& panel) {
    std::vector<ParameterRow> rows;
    for (const auto& def : panel.parameters.definitions()) rows.push_back(makeRow(panel.parameters, def));
    return group(std::move(rows));
}

QString parameterTitle(const std::string& name) {
    const auto it = std::find_if(std::begin(kTitles), std::end(kTitles), [&](const Title& t) { return name == t.name; });
    return it == std::end(kTitles) ? QString::fromStdString(name) : QCoreApplication::translate("fos::app::ParameterTitle", it->title);
}

QString descriptionText(const ParameterRow& row) {
    return row.description.empty() ? QString() : QCoreApplication::translate("fos::app::ParameterText", row.description.c_str());
}

QString kindTitle(ParameterKind kind) {
    switch (kind) {
    case ParameterKind::Length: return QCoreApplication::translate("fos::app::Parameters", "Lengths");
    case ParameterKind::Count: return QCoreApplication::translate("fos::app::Parameters", "Counts");
    case ParameterKind::Angle: return QCoreApplication::translate("fos::app::Parameters", "Angles");
    case ParameterKind::Ratio: return QCoreApplication::translate("fos::app::Parameters", "Ratios");
    case ParameterKind::Boolean: return QCoreApplication::translate("fos::app::Parameters", "Switches");
    case ParameterKind::Number: return QCoreApplication::translate("fos::app::Parameters", "Numbers");
    }
    return {};
}

QString unitSuffix(ParameterKind kind) {
    switch (kind) {
    case ParameterKind::Length: return QCoreApplication::translate("fos::app::Parameters", "mm");
    case ParameterKind::Angle: return QStringLiteral("°");
    default: return {};
    }
}

QString editText(const ParameterRow& row) {
    if (!row.expression.empty()) return QString::fromStdString(row.expression);
    return QString::fromStdString(core::formatLength(row.value, 3));
}

QString valueText(const ParameterRow& row) {
    const QString number = QString::fromStdString(core::formatLength(row.value, 3));
    const QString unit = unitSuffix(row.kind);
    return unit.isEmpty() ? number : (unit == QStringLiteral("°") ? number + unit : number + QLatin1Char(' ') + unit);
}

QString withoutLengthUnit(const QString& text) {
    const QString t = text.trimmed();
    for (const QString& unit : {QStringLiteral("mm"), QStringLiteral(u"\u043c\u043c")})
        if (t.endsWith(unit, Qt::CaseInsensitive)) return t.chopped(unit.size()).trimmed();
    return t;
}

std::optional<double> parsePlainNumber(const QString& text) {
    QString numeric = withoutLengthUnit(text);
    if (numeric.count(QLatin1Char(',')) == 1 && !numeric.contains(QLatin1Char('.')))
        numeric.replace(QLatin1Char(','), QLatin1Char('.'));
    const std::string s = numeric.toStdString();
    if (s.empty()) return std::nullopt;
    double value = 0;
    const char* begin = s.data();
    const char* end = s.data() + s.size();
    const auto [ptr, ec] = std::from_chars(begin, end, value);
    if (ec == std::errc() && ptr == end) return value;
    return std::nullopt;
}

core::Result<ParameterInput> parseParameterInput(const QString& text) {
    QString t = text.trimmed();
    if (t.isEmpty())
        return core::makeError(core::ErrorCode::InvalidArgument,
                               QCoreApplication::translate("fos::app::Parameters", "Enter a number or an expression.")
                                   .toStdString());
    if (const auto value = parsePlainNumber(t)) return ParameterInput{false, *value, {}};
    return ParameterInput{true, 0.0, t.toStdString()};
}

project::Command parameterCommand(const std::string& itemId, const std::string& name, const ParameterInput& input) {
    if (input.isExpression) return project::commands::setParameterExpression(itemId, name, input.expression);
    return project::commands::setParameter(itemId, name, input.value);
}

core::Result<void> applyParameterInput(Session& session, const std::string& itemId, const std::string& name,
                                       const QString& text) {
    auto input = parseParameterInput(text);
    if (!input) return input.error();
    return session.execute(parameterCommand(itemId, name, input.value()));
}

} // namespace fos::app
