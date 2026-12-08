// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/command_search.hpp"

#include <QStringList>

#include <algorithm>

namespace fos::app {

QString commandDisplayText(const QString& actionText) {
    QString text = actionText.section(QLatin1Char('\t'), 0, 0);
    QString out;
    out.reserve(text.size());
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text.at(i) == QLatin1Char('&')) {
            if (i + 1 < text.size() && text.at(i + 1) == QLatin1Char('&')) {
                out += QLatin1Char('&');
                ++i;
            }
            continue;
        }
        out += text.at(i);
    }
    out = out.trimmed();
    if (out.endsWith(QChar(0x2026))) out.chop(1);
    else if (out.endsWith(QLatin1String("..."))) out.chop(3);
    return out.trimmed();
}

namespace {

/// Points of one query word against a display text and a path (both case-folded); -1 = no match.
int wordScore(const QString& word, const QString& text, const QString& path) {
    int best = -1;
    for (qsizetype at = text.indexOf(word); at >= 0; at = text.indexOf(word, at + 1)) {
        int score = 10;
        if (at == 0) score = 30;
        else if (!text.at(at - 1).isLetterOrNumber()) score = 20;
        best = std::max(best, score);
    }
    if (best < 0 && path.contains(word)) best = 2;
    return best;
}

} // namespace

std::vector<int> searchCommands(const std::vector<CommandCandidate>& candidates, const QString& query, int limit) {
    const QStringList words = query.toCaseFolded().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    const QString whole = words.join(QLatin1Char(' '));
    struct Hit {
        int index;
        int score;
        bool enabled;
    };
    std::vector<Hit> hits;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const CommandCandidate& c = candidates[i];
        const QString text = commandDisplayText(c.text).toCaseFolded();
        if (text.isEmpty()) continue;
        const QString path = c.path.toCaseFolded();
        int score = 0;
        bool all = true;
        for (const QString& w : words) {
            const int s = wordScore(w, text, path);
            if (s < 0) {
                all = false;
                break;
            }
            score += s;
        }
        if (!all) continue;
        if (!whole.isEmpty() && text == whole) score += 100;
        hits.push_back({static_cast<int>(i), score, c.enabled});
    }
    std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) {
        if (a.score != b.score) return a.score > b.score;
        return a.enabled && !b.enabled;
    });
    std::vector<int> out;
    for (const Hit& h : hits) {
        if (limit >= 0 && static_cast<int>(out.size()) >= limit) break;
        out.push_back(h.index);
    }
    return out;
}

} // namespace fos::app
