// SPDX-License-Identifier: AGPL-3.0-only
#include "codec_quote.hpp"

namespace fos::project::detail {
namespace {

using formats::Json;
using production::DiscountKind;

core::Result<production::OwnLine> ownLineFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "an own quote line");
    production::OwnLine l;
    r.text("name", l.name, true, true);
    r.number("quantity", l.quantity, Num::NonNegative, true);
    r.text("unit", l.unit);
    r.optionalNumber("price", l.price, Num::NonNegative);
    r.boolean("markup", l.markup);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    return l;
}

core::Result<production::QuoteCustomer> customerFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "quote customer data");
    production::QuoteCustomer c;
    r.text("name", c.name);
    r.text("phone", c.phone);
    r.text("address", c.address);
    r.text("number", c.number);
    r.text("date", c.date);
    r.text("validUntil", c.validUntil);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    return c;
}

/// Object {"<library id>": number}.
template <class Id> void readValuesById(Reader& r, const char* key, std::map<Id, double>& out) {
    const Json* v = r.find(key);
    if (v == nullptr) return;
    if (!v->is_object()) return r.failAt(key, "expected an object keyed by id, got " + describe(*v));
    for (auto it = v->begin(); it != v->end(); ++it) {
        if (!it.value().is_number()) return r.failAt(key, "expected a number for '" + it.key() + "', got " + describe(it.value()));
        out[Id(it.key())] = it.value().template get<double>();
    }
}

} // namespace

Json quoteTermsToJson(const production::QuoteTerms& t) {
    Json j = Json::object();
    if (!t.ownLines.empty()) {
        Json lines = Json::array();
        for (const auto& l : t.ownLines) {
            Json o = Json::object();
            o["name"] = l.name;
            o["quantity"] = l.quantity;
            o["unit"] = l.unit;
            if (l.price) o["price"] = *l.price;
            o["markup"] = l.markup;
            lines.push_back(std::move(o));
        }
        j["ownLines"] = std::move(lines);
    }
    if (t.discountKind == DiscountKind::Percent) j["discountPercent"] = t.discount;
    if (t.discountKind == DiscountKind::Amount) j["discountAmount"] = t.discount;
    if (!t.materialWaste.empty()) {
        Json o = Json::object();
        for (const auto& [id, v] : t.materialWaste) o[id.str()] = v;
        j["materialWaste"] = std::move(o);
    }
    if (t.wholeSheets) j["wholeSheets"] = true;
    if (!t.rollLengthM.empty()) {
        Json o = Json::object();
        for (const auto& [id, v] : t.rollLengthM) o[id.str()] = v;
        j["edgeBandRolls"] = std::move(o);
    }
    if (t.rounding != 0) j["rounding"] = t.rounding;
    const production::QuoteCustomer& c = t.customer;
    Json o = Json::object();
    for (const auto& [key, value] : {std::pair{"name", &c.name}, std::pair{"phone", &c.phone},
                                     std::pair{"address", &c.address}, std::pair{"number", &c.number},
                                     std::pair{"date", &c.date}, std::pair{"validUntil", &c.validUntil}})
        if (!value->empty()) o[key] = *value;
    if (!o.empty()) j["customer"] = std::move(o);
    return j;
}

core::Result<production::QuoteTerms> quoteTermsFromJson(const Json& json, std::string_view path) {
    Reader r(json, path, "quote terms");
    production::QuoteTerms t;
    r.limitArray("ownLines", production::kMaxOwnLines, "own lines");
    if (r.ok()) r.array("ownLines", t.ownLines, ownLineFromJson);
    const bool percent = r.find("discountPercent") != nullptr, amount = r.find("discountAmount") != nullptr;
    if (percent && amount) r.failAt("discountAmount", "give either discountPercent or discountAmount, not both");
    if (percent) {
        t.discountKind = DiscountKind::Percent;
        r.number("discountPercent", t.discount, Num::NonNegative);
    } else if (amount) {
        t.discountKind = DiscountKind::Amount;
        r.number("discountAmount", t.discount, Num::NonNegative);
    }
    readValuesById(r, "materialWaste", t.materialWaste);
    r.boolean("wholeSheets", t.wholeSheets);
    readValuesById(r, "edgeBandRolls", t.rollLengthM);
    r.number("rounding", t.rounding, Num::NonNegative);
    r.nested("customer", t.customer, customerFromJson);
    r.rejectUnknown();
    if (!r.ok()) return r.error();
    if (auto c = production::checkQuoteTerms(t); !c) return schemaError(path, c.error().message);
    return t;
}

} // namespace fos::project::detail
