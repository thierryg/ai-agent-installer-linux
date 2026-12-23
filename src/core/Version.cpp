// SPDX-License-Identifier: MIT
#include "core/Version.h"

#include <QRegularExpression>
#include <algorithm>

namespace aam {

std::optional<Version> Version::parse(const QString& text) {
    static const QRegularExpression pattern(QStringLiteral(
        "(?<![\\d.])(\\d+(?:\\.\\d+){1,3})(?:-([0-9A-Za-z.-]+)|((?:a|b|rc)\\d+))?"
        "(?:\\+[0-9A-Za-z.-]+)?"));
    const QRegularExpressionMatch match = pattern.match(text);
    if (!match.hasMatch())
        return std::nullopt;
    Version version;
    for (const QString& part : match.captured(1).split(u'.')) {
        bool ok = false;
        const int number = part.toInt(&ok);
        if (!ok)
            return std::nullopt; // Component larger than an int: not a version number.
        version.m_numbers.push_back(number);
    }
    const QString pre = match.captured(2).isEmpty() ? match.captured(3) : match.captured(2);
    if (!pre.isEmpty())
        version.m_prerelease = pre.split(u'.', Qt::SkipEmptyParts);
    version.m_text = match.captured(0);
    return version;
}

std::strong_ordering Version::operator<=>(const Version& other) const {
    const std::size_t count = std::max(m_numbers.size(), other.m_numbers.size());
    for (std::size_t i = 0; i < count; ++i) {
        const int left = i < m_numbers.size() ? m_numbers[i] : 0;
        const int right = i < other.m_numbers.size() ? other.m_numbers[i] : 0;
        if (left != right)
            return left <=> right;
    }
    // A pre-release sorts before the release it precedes.
    if (m_prerelease.isEmpty() != other.m_prerelease.isEmpty())
        return m_prerelease.isEmpty() ? std::strong_ordering::greater : std::strong_ordering::less;
    const qsizetype shared = std::min(m_prerelease.size(), other.m_prerelease.size());
    for (qsizetype i = 0; i < shared; ++i) {
        bool leftNumeric = false;
        bool rightNumeric = false;
        const int left = m_prerelease[i].toInt(&leftNumeric);
        const int right = other.m_prerelease[i].toInt(&rightNumeric);
        if (leftNumeric && rightNumeric) {
            if (left != right)
                return left <=> right;
        } else if (leftNumeric != rightNumeric) {
            return leftNumeric ? std::strong_ordering::less : std::strong_ordering::greater;
        } else if (const int order = m_prerelease[i].compare(other.m_prerelease[i]); order != 0) {
            return order <=> 0;
        }
    }
    return m_prerelease.size() <=> other.m_prerelease.size();
}

} // namespace aam
