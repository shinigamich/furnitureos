// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/quote_rows.hpp"

#include "fos/production/html.hpp"
#include "fos/project/group.hpp"
#include "fos/project/outputs.hpp"

#include <cmath>
#include <functional>
#include <set>
#include <utility>

namespace fos::app {
namespace {

std::string s(const QString& text) { return text.toStdString(); }

/// Up to 3 decimals, trailing zeros removed, locale-independent ("1.5", "12").
std::string quantityText(double v) {
    QString t = QString::number(v, 'f', 3);
    while (t.contains(QLatin1Char('.')) && (t.endsWith(QLatin1Char('0')) || t.endsWith(QLatin1Char('.')))) t.chop(1);
    if (t == QStringLiteral("-0")) t = QStringLiteral("0");
    return t.toStdString();
}

/// Display text of the production module's unit codes and fixed notes (other notes, which
/// carry numbers, stay as the engine wrote them).
std::string unitText(const std::string& unit) {
    static const std::pair<const char*, const char*> units[] = {
        {"sheet", QT_TRANSLATE_NOOP("QuoteText", "sheet")}, {"m2", QT_TRANSLATE_NOOP("QuoteText", "m²")},
        {"m", QT_TRANSLATE_NOOP("QuoteText", "m")},         {"pc", QT_TRANSLATE_NOOP("QuoteText", "pc")},
        {"hole", QT_TRANSLATE_NOOP("QuoteText", "hole")},   {"part", QT_TRANSLATE_NOOP("QuoteText", "part")}};
    for (const auto& [code, text] : units)
        if (unit == code) return s(QuoteText::tr(text));
    return unit;
}

std::string noteText(const std::string& note) {
    static const char* const notes[] = {
        QT_TRANSLATE_NOOP("QuoteText", "material is not in the libraries"),
        QT_TRANSLATE_NOOP("QuoteText", "sheets from the cutting plan"),
        QT_TRANSLATE_NOOP("QuoteText", "no price per sheet or per m2 in the library"),
        QT_TRANSLATE_NOOP("QuoteText", "no price per m2 or per sheet in the library"),
        QT_TRANSLATE_NOOP("QuoteText", "edge band is not in the libraries"),
        QT_TRANSLATE_NOOP("QuoteText", "no price per metre in the library"),
        QT_TRANSLATE_NOOP("QuoteText", "hardware definition is not in the catalogue"),
        QT_TRANSLATE_NOOP("QuoteText", "no price per metre in the catalogue"),
        QT_TRANSLATE_NOOP("QuoteText", "no unit price in the catalogue"),
        QT_TRANSLATE_NOOP("QuoteText", "applied length"),
        QT_TRANSLATE_NOOP("QuoteText", "no price entered"),
        QT_TRANSLATE_NOOP("QuoteText", "no markup")};
    for (const char* text : notes)
        if (note == text) return s(QuoteText::tr(text));
    return note;
}

/// Command changing the quote terms; `change` may refuse.
project::Command termsCommand(const char* label,
                              std::function<core::Result<void>(production::QuoteTerms&)> change) {
    project::Command c;
    c.label = project::CommandLabel{label, {}};
    c.apply = [change = std::move(change)](project::Project& p) -> core::Result<project::Affected> {
        production::QuoteTerms terms = p.settings.quote;
        if (auto ok = change(terms); !ok) return ok.error();
        if (auto ok = production::checkQuoteTerms(terms); !ok) return ok.error();
        p.settings.quote = std::move(terms);
        project::Affected a;
        a.settings = true;
        return a;
    };
    return c;
}

core::Error noSuchLine(std::size_t index) {
    return core::makeError(core::ErrorCode::NotFound,
                           "The quote has no own line " + std::to_string(index + 1) + ".");
}

void applyInput(const PricingInput& in, production::QuoteTerms& terms) {
    terms.discountKind = in.discount > 0 ? in.discountKind : production::DiscountKind::None;
    terms.discount = terms.discountKind == production::DiscountKind::None ? 0.0 : in.discount;
    terms.rounding = in.rounding;
    terms.wholeSheets = in.wholeSheets;
    terms.materialWaste = in.materialWaste;
    terms.rollLengthM = in.rollLengthM;
}

} // namespace

PricingInput pricingInput(const project::Project& project) {
    PricingInput in;
    if (const auto& p = project.settings.pricing) {
        in.wastePercent = p->wastePercent;
        in.markupPercent = p->markupPercent;
        in.taxPercent = p->taxPercent;
        in.labour = p->labour;
    }
    const production::QuoteTerms& t = project.settings.quote;
    in.discountKind = t.discountKind;
    in.discount = t.discount;
    in.rounding = t.rounding;
    in.wholeSheets = t.wholeSheets;
    in.materialWaste = t.materialWaste;
    in.rollLengthM = t.rollLengthM;
    return in;
}

project::Command pricingSettingsCommand(const PricingInput& input) {
    project::Command c;
    c.label = project::CommandLabel{"Change pricing settings", {}};
    c.apply = [input](project::Project& p) -> core::Result<project::Affected> {
        production::PricingSettings settings;
        settings.currency = p.metadata.currency; // not stored in the file (see ProjectSettings::pricing)
        settings.wastePercent = input.wastePercent;
        settings.markupPercent = input.markupPercent;
        settings.taxPercent = input.taxPercent;
        settings.labour = input.labour;
        if (auto ok = production::checkPricingSettings(settings); !ok) return ok.error();
        settings.currency.clear();
        production::QuoteTerms terms = p.settings.quote;
        applyInput(input, terms);
        if (auto ok = production::checkQuoteTerms(terms); !ok) return ok.error();
        const bool onlyTerms = !p.settings.pricing && settings == production::PricingSettings{} &&
                               terms != p.settings.quote;
        if (!onlyTerms) p.settings.pricing = settings;
        p.settings.quote = std::move(terms);
        project::Affected a;
        a.settings = true;
        return a;
    };
    return c;
}

project::Command resetPricingSettingsCommand() {
    project::Command c;
    c.label = project::CommandLabel{"Reset pricing settings", {}};
    c.apply = [](project::Project& p) -> core::Result<project::Affected> {
        p.settings.pricing.reset();
        project::Affected a;
        a.settings = true;
        return a;
    };
    return c;
}

project::Command addOwnLineCommand(const production::OwnLine& line) {
    return termsCommand("Add quote line", [line](production::QuoteTerms& t) -> core::Result<void> {
        t.ownLines.push_back(line);
        return {};
    });
}

project::Command changeOwnLineCommand(std::size_t index, const production::OwnLine& line) {
    return termsCommand("Change quote line", [index, line](production::QuoteTerms& t) -> core::Result<void> {
        if (index >= t.ownLines.size()) return noSuchLine(index);
        t.ownLines[index] = line;
        return {};
    });
}

project::Command removeOwnLineCommand(std::size_t index) {
    return termsCommand("Delete quote line", [index](production::QuoteTerms& t) -> core::Result<void> {
        if (index >= t.ownLines.size()) return noSuchLine(index);
        t.ownLines.erase(t.ownLines.begin() + static_cast<std::ptrdiff_t>(index));
        return {};
    });
}

project::Command moveOwnLineCommand(std::size_t from, std::size_t to) {
    return termsCommand("Move quote line", [from, to](production::QuoteTerms& t) -> core::Result<void> {
        if (from >= t.ownLines.size()) return noSuchLine(from);
        if (to >= t.ownLines.size()) return noSuchLine(to);
        const production::OwnLine line = t.ownLines[from];
        t.ownLines.erase(t.ownLines.begin() + static_cast<std::ptrdiff_t>(from));
        t.ownLines.insert(t.ownLines.begin() + static_cast<std::ptrdiff_t>(to), line);
        return {};
    });
}

project::Command quoteCustomerCommand(const production::QuoteCustomer& customer) {
    return termsCommand("Change quote customer", [customer](production::QuoteTerms& t) -> core::Result<void> {
        t.customer = customer;
        return {};
    });
}

std::map<domain::MaterialId, production::SheetUsage> sheetUsageFromPlans(const project::CuttingPlans& plans,
                                                                         core::Diagnostics& diagnostics) {
    return project::quoteSheetUsage(plans, diagnostics);
}

core::Result<production::Quote> projectQuote(const project::Project& project, const domain::Model& model,
                                             const project::CuttingPlans* plans) {
    production::PricingSettings settings = project.settings.pricing.value_or(production::PricingSettings{});
    settings.currency = project.metadata.currency;
    production::QuoteOptions options;
    options.edgeBanding = project.settings.edgeBanding;
    options.terms = project.settings.quote;
    core::Diagnostics extra;
    if (plans) {
        options.sheetUsage = sheetUsageFromPlans(*plans, extra);
        for (const auto& d : plans->diagnostics)
            if (d.severity != core::Severity::Info) extra.push_back(d);
    }
    auto q = production::quote(model, settings, options);
    if (!q) return q.error();
    production::Quote result = std::move(q.value());
    result.diagnostics.insert(result.diagnostics.begin(), extra.begin(), extra.end());
    return result;
}

QString QuoteText::category(production::QuoteCategory category) {
    switch (category) {
    case production::QuoteCategory::Material: return tr("Material");
    case production::QuoteCategory::EdgeBand: return tr("Edge band");
    case production::QuoteCategory::Hardware: return tr("Hardware");
    case production::QuoteCategory::Labour: return tr("Labour");
    case production::QuoteCategory::BoughtIn: return tr("Bought-in");
    case production::QuoteCategory::Profile: return tr("Profile");
    case production::QuoteCategory::Own: return tr("Own line");
    }
    return {};
}

QString QuoteText::incompleteBanner(const production::Quote& quote) {
    if (quote.complete) return {};
    return tr("INCOMPLETE: %n item(s) have no price and are NOT included in the total. "
              "Enter the missing prices in the project libraries or pricing settings.",
              nullptr, quote.unpricedCount);
}

QuoteRows QuoteText::rows(const production::Quote& q) {
    QuoteRows r;
    r.table.header = {s(tr("Category")), s(tr("Item")),   s(tr("Quantity")), s(tr("Unit")),
                      s(tr("Unit price")), s(tr("Amount")), s(tr("Note"))};
    for (const auto& l : q.lines) {
        r.table.rows.push_back({s(category(l.category)), l.description, quantityText(l.quantity),
                                l.category == production::QuoteCategory::Own ? l.unit : unitText(l.unit),
                                l.priced() ? production::formatMoney(*l.unitPrice) : s(tr("UNPRICED")),
                                production::formatMoney(l.amount), noteText(l.note)});
        r.unpriced.push_back(!l.priced());
    }
    r.summaryStart = r.table.rows.size();
    auto total = [&](const QString& label, double amount, const QString& note = {}) {
        r.table.rows.push_back({"", s(label), "", "", "", production::formatMoney(amount), s(note)});
        r.unpriced.push_back(false);
    };
    total(tr("Materials subtotal"), q.materialsSubtotal);
    bool boughtIn = false;
    for (const auto& l : q.lines) boughtIn = boughtIn || l.category == production::QuoteCategory::BoughtIn;
    if (boughtIn) total(tr("Bought-in items subtotal"), q.boughtInSubtotal);
    total(tr("Edge banding subtotal"), q.edgeBandsSubtotal);
    total(tr("Hardware subtotal"), q.hardwareSubtotal);
    total(tr("Labour subtotal"), q.labourSubtotal);
    bool own = false;
    for (const auto& l : q.lines) own = own || l.category == production::QuoteCategory::Own;
    if (own) total(tr("Own lines subtotal"), q.ownSubtotal);
    r.subtotalRow = r.table.rows.size();
    total(tr("Subtotal"), q.subtotal,
          q.complete ? QString() : tr("%n unpriced line(s) not included", nullptr, q.unpricedCount));
    total(tr("Markup %1 %").arg(QString::fromStdString(quantityText(q.markupPercent))), q.markup);
    if (q.discountKind == production::DiscountKind::Percent)
        total(tr("Discount %1 %").arg(QString::fromStdString(quantityText(q.discountPercent))), -q.discount);
    else if (q.discountKind == production::DiscountKind::Amount)
        total(tr("Discount"), -q.discount);
    total(tr("Tax %1 %").arg(QString::fromStdString(quantityText(q.taxPercent))), q.tax);
    if (q.roundingStep > 0)
        total(tr("Rounding to %1").arg(QString::fromStdString(quantityText(q.roundingStep))), q.rounding);
    total(q.currency.empty() ? tr("TOTAL") : tr("TOTAL (%1)").arg(QString::fromStdString(q.currency)), q.total);
    return r;
}

QString QuoteText::discountRefusal(const project::Project& project, const domain::Model& model,
                                   const project::CuttingPlans* plans, const PricingInput& input) {
    if (input.discountKind != production::DiscountKind::Amount || input.discount <= 0) return {};
    project::Project candidate = project;
    if (!pricingSettingsCommand(input).apply(candidate)) return {}; // the command itself reports it
    candidate.settings.quote.discountKind = production::DiscountKind::None;
    candidate.settings.quote.rounding = 0;
    const auto q = projectQuote(candidate, model, plans);
    if (!q) return {};
    const double cents = std::round(q.value().subtotal * 100.0) / 100.0 + std::round(q.value().markup * 100.0) / 100.0;
    if (input.discount <= cents + 0.001) return {};
    return tr("The discount of %1 is larger than the amount of %2 before tax. Enter a smaller discount.")
        .arg(QString::fromStdString(production::formatMoney(input.discount)),
             QString::fromStdString(production::formatMoney(cents)));
}

QStringList QuoteText::unpricedLines(const production::Quote& q) {
    QStringList out;
    for (const auto& l : q.lines)
        if (!l.priced())
            out << QStringLiteral("%1 (%2 %3)")
                       .arg(QString::fromStdString(l.description), QString::fromStdString(quantityText(l.quantity)),
                            QString::fromStdString(l.category == production::QuoteCategory::Own ? l.unit
                                                                                                : unitText(l.unit)));
    return out;
}

namespace {

QString esc(const std::string& text) {
    return QString::fromStdString(production::escapeXml(text)).replace(QLatin1Char('\n'), QStringLiteral("<br>"));
}

QString page(const QString& title, const QString& body) {
    return QStringLiteral("<!DOCTYPE html>\n<html><head><meta charset=\"utf-8\"><title>%1</title>"
                          "<style>body { font-family: sans-serif; } table { border-collapse: collapse; }"
                          " td, th { padding: 3px 6px; }</style></head><body>\n%2</body></html>\n")
        .arg(title.toHtmlEscaped(), body);
}

QString cell(const QString& text, bool right = false, bool bold = false) {
    return QStringLiteral("<td%1>%2%3%4</td>")
        .arg(right ? QStringLiteral(" align=\"right\"") : QString(), bold ? QStringLiteral("<b>") : QString(), text,
             bold ? QStringLiteral("</b>") : QString());
}

const QString kTableStart = QStringLiteral("<table border=\"1\" cellspacing=\"0\" cellpadding=\"4\" width=\"100%\">\n");

} // namespace

QString QuoteText::detailedHtml(const project::Project& project, const production::Quote& q) {
    const QString title = tr("Detailed quote (internal)");
    QString body = QStringLiteral("<h2>%1</h2><p>%2</p>\n").arg(title.toHtmlEscaped(), esc(project.metadata.name));
    const QString banner = incompleteBanner(q);
    if (!banner.isEmpty())
        body += QStringLiteral("<p style=\"color:#c62828\"><b>%1</b></p>\n").arg(banner.toHtmlEscaped());
    const QuoteRows r = rows(q);
    body += kTableStart + QStringLiteral("<tr>");
    for (const auto& h : r.table.header) body += QStringLiteral("<th>%1</th>").arg(esc(h));
    body += QStringLiteral("</tr>\n");
    for (std::size_t i = 0; i < r.table.rows.size(); ++i) {
        body += QStringLiteral("<tr>");
        for (std::size_t c = 0; c < r.table.rows[i].size(); ++c)
            body += cell(esc(r.table.rows[i][c]), c == 2 || c == 4 || c == 5, i + 1 == r.table.rows.size());
        body += QStringLiteral("</tr>\n");
    }
    body += QStringLiteral("</table>\n");
    return page(title, body);
}

QString QuoteText::customerHtml(const project::Project& project, const production::Quote& q) {
    const production::QuoteCustomer& c = project.settings.quote.customer;
    const QString title = c.number.empty() ? tr("Quotation") : tr("Quotation No. %1").arg(QString::fromStdString(c.number));
    QString body = QStringLiteral("<h2>%1</h2>\n").arg(title.toHtmlEscaped());
    auto field = [&body](const QString& label, const std::string& value) {
        if (!value.empty())
            body += QStringLiteral("<b>%1</b> %2<br>\n").arg(label.toHtmlEscaped(), esc(value));
    };
    body += QStringLiteral("<p>");
    field(tr("Date:"), c.date);
    field(tr("Valid until:"), c.validUntil);
    body += QStringLiteral("</p>\n<p>");
    field(tr("Customer:"), c.name);
    field(tr("Phone:"), c.phone);
    field(tr("Address:"), c.address);
    field(tr("Project:"), project.metadata.name);
    body += QStringLiteral("</p>\n");

    // Top-level groups and ungrouped items, by name, equal names counted together.
    std::vector<std::pair<std::string, int>> items;
    std::set<std::string> groups;
    auto count = [&items](const std::string& name) {
        for (auto& item : items)
            if (item.first == name) {
                ++item.second;
                return;
            }
        items.emplace_back(name, 1);
    };
    for (const auto& item : project.items) {
        const std::string group = project::topLevelGroupOf(project, item.id());
        if (group.empty())
            count(item.name());
        else if (groups.insert(group).second)
            if (const project::Group* g = project.findGroup(group)) count(g->name);
    }
    body += kTableStart + QStringLiteral("<tr><th align=\"left\">%1</th><th align=\"right\">%2</th></tr>\n")
                              .arg(tr("Item").toHtmlEscaped(), tr("Quantity").toHtmlEscaped());
    for (const auto& [name, n] : items)
        body += QStringLiteral("<tr>") + cell(esc(name)) +
                cell(QString::number(n) + QLatin1Char(' ') + tr("pc").toHtmlEscaped(), true) + QStringLiteral("</tr>\n");
    for (const auto& own : project.settings.quote.ownLines)
        body += QStringLiteral("<tr>") + cell(esc(own.name)) +
                cell(esc(quantityText(own.quantity) + (own.unit.empty() ? "" : " " + own.unit)), true) +
                QStringLiteral("</tr>\n");
    body += QStringLiteral("</table>\n<p></p>\n");

    // Whole cents, so that price - discount + tax + rounding is exactly the total.
    const auto cents = [](double v) { return std::llround(v * 100.0); };
    const long long total = cents(q.total), tax = cents(q.tax), rounding = cents(q.rounding),
                    discount = cents(q.discount);
    const auto money = [](long long v) {
        return QString::fromStdString(production::formatMoney(static_cast<double>(v) / 100.0));
    };
    body += QStringLiteral("<table cellspacing=\"0\" cellpadding=\"4\" align=\"right\">\n");
    auto row = [&body](const QString& label, const QString& value, bool bold = false) {
        body += QStringLiteral("<tr>") + cell(label.toHtmlEscaped(), false, bold) + cell(value, true, bold) +
                QStringLiteral("</tr>\n");
    };
    if (discount != 0 || q.taxPercent > 0 || rounding != 0) {
        row(tr("Price"), money(total - tax - rounding + discount));
        if (discount != 0)
            row(q.discountKind == production::DiscountKind::Percent
                    ? tr("Discount %1 %").arg(QString::fromStdString(quantityText(q.discountPercent)))
                    : tr("Discount"),
                money(-discount));
        if (q.taxPercent > 0)
            row(tr("Tax %1 %").arg(QString::fromStdString(quantityText(q.taxPercent))), money(tax));
        if (rounding != 0) row(tr("Rounding"), money(rounding));
    }
    row(q.currency.empty() ? tr("TOTAL") : tr("TOTAL (%1)").arg(QString::fromStdString(q.currency)), money(total), true);
    body += QStringLiteral("</table>\n");
    if (!q.complete)
        body += QStringLiteral("<p style=\"color:#c62828\"><b>%1</b></p>\n")
                    .arg(tr("Preliminary: %n item(s) are not priced yet and are not included in the total.", nullptr,
                            q.unpricedCount)
                             .toHtmlEscaped());
    return page(title, body);
}

} // namespace fos::app
