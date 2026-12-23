// SPDX-License-Identifier: MIT
/// @file Version.h
/// @brief Version parsing and comparison (SemVer precedence, tolerant to PEP 440 numbers).
#pragma once

#include <QString>
#include <QStringList>
#include <compare>
#include <optional>
#include <vector>

namespace aam {

/// A comparable version number.
class Version {
public:
    /// Finds the first version number in @p text ("codex-cli 0.180.0", "v2.1.0-beta.1", ...).
    [[nodiscard]] static std::optional<Version> parse(const QString& text);

    [[nodiscard]] QString toString() const { return m_text; }
    [[nodiscard]] bool isPrerelease() const { return !m_prerelease.isEmpty(); }
    [[nodiscard]] int major() const { return m_numbers.empty() ? 0 : m_numbers.front(); }

    [[nodiscard]] std::strong_ordering operator<=>(const Version& other) const;
    [[nodiscard]] bool operator==(const Version& other) const {
        return (*this <=> other) == std::strong_ordering::equal;
    }

private:
    std::vector<int> m_numbers;
    QStringList m_prerelease;
    QString m_text;
};

} // namespace aam
