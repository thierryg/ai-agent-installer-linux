// SPDX-License-Identifier: MIT
#include "sessions/SessionSearch.h"

#include <algorithm>

namespace aam {
namespace {

struct Folded {
    QString text;
    std::vector<int> positions; ///< Original position of each unit; empty when nothing was removed.

    [[nodiscard]] int origin(qsizetype index) const { return positions.empty() ? static_cast<int>(index) : positions[static_cast<std::size_t>(index)]; }
};

QChar foldCharacter(QChar c) {
    if (c.isSpace())
        return u' ';
    if (c.unicode() < 0x80)
        return c.toLower();
    // Accented letter: keep the base. Other decompositions, such as Hangul, are left alone.
    while (c.decompositionTag() == QChar::Canonical) {
        const QString parts = c.decomposition();
        if (parts.size() < 2 || !std::all_of(parts.begin() + 1, parts.end(), [](QChar part) { return part.category() == QChar::Mark_NonSpacing; }))
            break;
        c = parts.front();
    }
    return c.toLower();
}

Folded fold(const QString& text) {
    Folded result;
    result.text.reserve(text.size());
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        if (c.unicode() >= 0x300 && c.category() == QChar::Mark_NonSpacing) {
            if (result.positions.empty()) {
                result.positions.reserve(static_cast<std::size_t>(text.size()));
                for (int before = 0; before < static_cast<int>(result.text.size()); ++before)
                    result.positions.push_back(before);
            }
            continue;
        }
        if (!result.positions.empty() || result.text.size() != i)
            result.positions.push_back(static_cast<int>(i));
        result.text += foldCharacter(c);
    }
    return result;
}

} // namespace

std::vector<TextMatch> findInMessages(const std::vector<SessionMessage>& messages, const QString& query, const QString& role) {
    std::vector<TextMatch> matches;
    const QString needle = fold(query.trimmed()).text;
    if (needle.isEmpty())
        return matches;
    for (std::size_t i = 0; i < messages.size(); ++i) {
        if (!role.isEmpty() && messages[i].role != role)
            continue;
        const Folded text = fold(messages[i].text);
        for (qsizetype at = text.text.indexOf(needle); at >= 0; at = text.text.indexOf(needle, at + needle.size())) {
            const int start = text.origin(at);
            const qsizetype after = at + needle.size();
            // Up to the next kept character, so that a trailing combining accent is included.
            const int end = after < text.text.size() ? text.origin(after) : static_cast<int>(messages[i].text.size());
            matches.push_back({static_cast<int>(i), start, end - start});
        }
    }
    return matches;
}

} // namespace aam
