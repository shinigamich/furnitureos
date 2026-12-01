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

const QStringList kLengthSuffixes{QStringLiteral("mm")};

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

} // namespace fos::app
