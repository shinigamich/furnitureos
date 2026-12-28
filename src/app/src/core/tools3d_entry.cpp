// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/tools3d_entry.hpp"

#include <QRegularExpression>

#include <cmath>

namespace fos::app {

namespace {

core::Error invalid(const std::string& message) { return core::makeError(core::ErrorCode::InvalidArgument, message); }

/// Plain decimal ('.' or ','), optional sign, optional suffix (already lower-cased & trimmed).
std::optional<double> number(QString text, const QStringList& suffixes) {
    text = text.trimmed();
    for (const auto& s : suffixes)
        if (text.endsWith(s)) {
            text.chop(s.size());
            text = text.trimmed();
            break;
        }
    text.replace(QLatin1Char(','), QLatin1Char('.'));
    static const QRegularExpression pattern(QStringLiteral("^[+-]?(\\d+\\.?\\d*|\\.\\d+)$"));
    if (!pattern.match(text).hasMatch()) return std::nullopt;
    bool ok = false;
    const double v = text.toDouble(&ok);
    if (!ok || !std::isfinite(v)) return std::nullopt;
    return v;
}

bool isSizeSeparator(QChar c) {
    return c == QLatin1Char('x') || c == QLatin1Char('X') || c == QLatin1Char('*') || c == QLatin1Char(';') ||
           c == QChar(0x0445) || c == QChar(0x0425); // Cyrillic х / Х
}

const QStringList kLengthSuffixes{QStringLiteral("mm"), QStringLiteral(u"\u043c\u043c")};

} // namespace

core::Result<double> parseTypedLength(const QString& text) {
    if (const auto v = number(text.toLower(), kLengthSuffixes)) return *v;
    return invalid("'" + text.toStdString() + "' is not a length: type a number of mm such as 450 or -12.5.");
}

core::Result<std::pair<double, double>> parseTypedSize(const QString& text) {
    int at = -1;
    for (int i = 0; i < text.size(); ++i)
        if (isSizeSeparator(text[i])) {
            at = i;
            break;
        }
    if (at < 0)
        return invalid("'" + text.toStdString() + "' is not a size: type two lengths in mm such as 600x400.");
    const auto a = number(text.left(at).toLower(), kLengthSuffixes);
    const auto b = number(text.mid(at + 1).toLower(), kLengthSuffixes);
    if (!a || !b)
        return invalid("'" + text.toStdString() + "' is not a size: type two lengths in mm such as 600x400.");
    if (!(*a > 0) || !(*b > 0))
        return invalid("Both sides of the size '" + text.toStdString() + "' must be greater than 0 mm.");
    return std::pair{*a, *b};
}

core::Result<double> parseTypedAngle(const QString& text) {
    if (const auto v = number(text.toLower(), {QStringLiteral("°"), QStringLiteral("deg")})) return *v;
    return invalid("'" + text.toStdString() + "' is not an angle: type a number of degrees such as 90 or -45.");
}

bool TypedEntry::feed(QChar c, bool allowSize) {
    const bool lastIsDigit = !text_.isEmpty() && text_.back().isDigit();
    bool ok = c.isDigit() || c == QLatin1Char('.') || c == QLatin1Char(',');
    if (c == QLatin1Char('-') || c == QLatin1Char('+')) ok = text_.isEmpty() || isSizeSeparator(text_.back());
    if (c == QLatin1Char(' ')) ok = !text_.isEmpty();
    if (isSizeSeparator(c)) {
        bool hasSeparator = false;
        for (QChar t : text_) hasSeparator = hasSeparator || isSizeSeparator(t);
        ok = allowSize && lastIsDigit && !hasSeparator;
    }
    if (ok) text_.append(c);
    return ok;
}

bool TypedEntry::backspace() {
    if (text_.isEmpty()) return false;
    text_.chop(1);
    return true;
}

// --- ValueFields -----------------------------------------------------------------------------

void ValueFields::define(std::vector<ValueField> fields) {
    fields_ = std::move(fields);
    for (auto& f : fields_) f.typed.clear();
    entries_.assign(fields_.size(), TypedEntry{});
    active_ = 0;
}

void ValueFields::setLive(std::size_t index, double value) {
    if (index < fields_.size()) fields_[index].live = value;
}

bool ValueFields::feed(QChar c, bool allowSeparator) {
    if (fields_.empty()) return false;
    TypedEntry& e = entries_[active_];
    if (isSizeSeparator(c)) {
        const bool afterDigit = !e.empty() && e.text().back().isDigit();
        if (!allowSeparator || !afterDigit || active_ + 1 >= fields_.size()) return false;
        ++active_;
        return true;
    }
    if (!e.feed(c, false)) return false;
    fields_[active_].typed = e.text();
    return true;
}

bool ValueFields::backspace() {
    if (fields_.empty()) return false;
    for (std::size_t i = active_ + 1; i-- > 0;) {
        if (entries_[i].backspace()) {
            active_ = i;
            fields_[i].typed = entries_[i].text();
            return true;
        }
    }
    return false;
}

bool ValueFields::next() {
    if (fields_.size() < 2) return false;
    active_ = (active_ + 1) % fields_.size();
    return true;
}

bool ValueFields::previous() {
    if (fields_.size() < 2) return false;
    active_ = (active_ + fields_.size() - 1) % fields_.size();
    return true;
}

void ValueFields::clearTyped() {
    for (auto& e : entries_) e.clear();
    for (auto& f : fields_) f.typed.clear();
    active_ = 0;
}

bool ValueFields::anyTyped() const noexcept {
    for (const auto& f : fields_)
        if (!f.typed.isEmpty()) return true;
    return false;
}

core::Result<std::vector<std::optional<double>>> ValueFields::typedValues() const {
    std::vector<std::optional<double>> out;
    for (const auto& f : fields_) {
        if (f.typed.isEmpty()) {
            out.emplace_back();
            continue;
        }
        const auto v = f.kind == ValueKind::Angle ? parseTypedAngle(f.typed) : parseTypedLength(f.typed);
        if (!v) return v.error();
        out.emplace_back(v.value());
    }
    return out;
}

core::Result<std::vector<double>> ValueFields::values() const {
    const auto typed = typedValues();
    if (!typed) return typed.error();
    std::vector<double> out;
    for (std::size_t i = 0; i < fields_.size(); ++i) out.push_back(typed.value()[i].value_or(fields_[i].live));
    return out;
}

} // namespace fos::app
