// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/engine_text.hpp"

#include "engine_text_catalog.hpp"
#include "fos/app/generated_text.hpp"

#include <QCoreApplication>

#include <vector>

namespace fos::app {
namespace {

constexpr qsizetype kLabelWeight = 8; ///< Patterns with less literal text are labels.
constexpr int kMaxNesting = 4; ///< Sentences inside sentences.

struct Pattern {
    const char* source = nullptr;
    std::vector<QString> literals; ///< Text before, between and after the inserts.
    qsizetype weight = 0;          ///< Characters of all literals: the most specific pattern wins.
};

/// "{0} is {1} mm": literals "", " is ", " mm". Inserts are numbered in order in the catalogue.
Pattern parse(const char* source) {
    Pattern p;
    p.source = source;
    const QString text = QString::fromUtf8(source);
    qsizetype from = 0;
    for (int n = 0;; ++n) {
        const QString mark = QStringLiteral("{%1}").arg(n);
        const qsizetype at = text.indexOf(mark, from);
        p.literals.push_back(text.mid(from, at < 0 ? -1 : at - from));
        p.weight += p.literals.back().size();
        if (at < 0) break;
        from = at + mark.size();
    }
    return p;
}

const std::vector<Pattern>& patterns() {
    static const std::vector<Pattern> all = [] {
        std::vector<Pattern> out;
        for (const char* source : detail::kEngineTextCatalog) out.push_back(parse(source));
        return out;
    }();
    return all;
}

bool closedBrackets(QStringView text) {
    int open = 0;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        // '(' in quotes is a named character.
        if (i > 0 && i + 1 < text.size() && text[i - 1] == QLatin1Char('\'') && text[i + 1] == QLatin1Char('\'')) continue;
        if (c == QLatin1Char('(')) ++open;
        else if (c == QLatin1Char(')') && --open < 0) return false;
    }
    return open == 0;
}

/// An insert between quotes must not run past its closing quote (apostrophes inside words are fine).
/// Without quotes its brackets must be closed: "{0} ({1})" splits "Depth (is 5) short (x > 9)" at the
/// last bracket.
bool isInsert(QStringView insert, const QString& before, const QString& after) {
    if (before.isEmpty() || after.isEmpty() || before.back() != after.front()) return closedBrackets(insert);
    const QChar quote = before.back();
    if (quote != QLatin1Char('\'') && quote != QLatin1Char('"')) return closedBrackets(insert);
    for (qsizetype i = 0; i < insert.size(); ++i)
        if (insert[i] == quote &&
            !(i > 0 && i + 1 < insert.size() && insert[i - 1].isLetter() && insert[i + 1].isLetter()))
            return false;
    return true;
}

/// Matches literals[k..] at `at`; literals[k - 1] ended there and an insert follows it.
bool match(const Pattern& p, QStringView text, std::size_t k, qsizetype at, std::vector<QStringView>& inserts) {
    const QString& literal = p.literals[k];
    const bool last = k + 1 == p.literals.size();
    if (last) {
        const QStringView insert = text.mid(at, text.size() - literal.size() - at);
        if (text.size() - literal.size() <= at || !text.endsWith(literal) ||
            !isInsert(insert, p.literals[k - 1], literal))
            return false;
        inserts.push_back(insert);
        return true;
    }
    for (qsizetype end = text.indexOf(literal, at + 1); end >= 0; end = text.indexOf(literal, end + 1)) {
        const QStringView insert = text.mid(at, end - at);
        if (!isInsert(insert, p.literals[k - 1], literal)) continue;
        inserts.push_back(insert);
        if (match(p, text, k + 1, end + literal.size(), inserts)) return true;
        inserts.pop_back();
    }
    return false;
}

bool matches(const Pattern& p, QStringView text, std::vector<QStringView>& inserts) {
    inserts.clear();
    if (p.literals.size() == 1) return text == p.literals.front();
    if (!text.startsWith(p.literals.front()) || !match(p, text, 1, p.literals.front().size(), inserts)) return false;
    // "Wall {0}" is the label "Wall 3", not the start of every sentence about a wall.
    return p.weight >= kLabelWeight || !inserts.back().contains(QLatin1Char(' '));
}

QString translated(const QString& message, int depth);

/// An insert as shown: a nested sentence translated, a 'quoted name' with the quotes of the language.
QString insertText(QStringView insert, int depth) {
    const QString text = insert.toString();
    if (text.size() > 2 && (text.front() == QLatin1Char('\'') || text.front() == QLatin1Char('"')) &&
        text.back() == text.front()) {
        const QString quote(text.front());
        const QStringView inner = QStringView(text).mid(1, text.size() - 2);
        if (isInsert(inner, quote, quote))
            return QStringLiteral(u"\u00ab") + generatedText(inner.toString().toStdString()) + QStringLiteral(u"\u00bb");
    }
    if (const QString name = generatedText(text.toStdString()); name != text) return name;
    return depth >= kMaxNesting ? text : translated(text, depth + 1);
}

/// Fills "{n}" and "{n|value=word|...}" of `form`.
QString fill(const QString& form, const std::vector<QStringView>& inserts, int depth) {
    QString out;
    for (qsizetype i = 0; i < form.size();) {
        const qsizetype close = form[i] == QLatin1Char('{') ? form.indexOf(QLatin1Char('}'), i) : -1;
        if (close < 0) {
            out += form[i++];
            continue;
        }
        const QStringList choice = form.mid(i + 1, close - i - 1).split(QLatin1Char('|'));
        bool number = false;
        const auto n = static_cast<std::size_t>(choice.front().toUInt(&number));
        if (!number || n >= inserts.size()) {
            out += form[i++];
            continue;
        }
        QString word;
        for (qsizetype c = 1; c < choice.size() && word.isNull(); ++c) {
            const qsizetype eq = choice[c].indexOf(QLatin1Char('='));
            if (eq >= 0 && inserts[n] == QStringView(choice[c]).left(eq)) word = choice[c].mid(eq + 1);
        }
        out += word.isNull() ? insertText(inserts[n], depth) : word;
        i = close + 1;
    }
    return out;
}

QString translated(const QString& message, int depth) {
    const Pattern* best = nullptr;
    std::vector<QStringView> inserts, tried;
    for (const Pattern& p : patterns()) {
        if ((best != nullptr && p.weight <= best->weight) || p.weight >= message.size() + 1) continue;
        if (!matches(p, message, tried)) continue;
        best = &p;
        inserts = tried;
    }
    if (best == nullptr) return message;
    const QString form = QCoreApplication::translate("fos::app::EngineText", best->source);
    if (form == QString::fromUtf8(best->source)) return message; // English, or not translated
    return fill(form, inserts, depth);
}

} // namespace

QString engineText(const QString& message) {
    QString text = translated(message, 0);
    // "{0}: ..." may start with a translated label ("assembly 'x'"): a sentence starts with a capital.
    if (!text.isEmpty() && text != message && text.front().script() == QChar::Script_Cyrillic) text[0] = text.front().toUpper();
    return text;
}
QString engineText(const std::string& message) { return engineText(QString::fromStdString(message)); }

QStringList engineTextPatterns() {
    QStringList out;
    for (const char* source : detail::kEngineTextCatalog) out << QString::fromUtf8(source);
    return out;
}

} // namespace fos::app
