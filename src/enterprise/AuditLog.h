// SPDX-License-Identifier: MIT
/// @file AuditLog.h
/// @brief Append-only, hash-chained journal of every change made by the application.
#pragma once

#include "core/Error.h"

#include <QMutex>
#include <QString>
#include <vector>

namespace aam {

struct AuditEntry {
    QString timestamp; ///< ISO 8601, UTC.
    QString action;    ///< Such as "install" or "hook.disable".
    QString target;
    QString outcome;   ///< "success" or an error code.
    QString detail;
    QString hash;
};

/// JSON Lines journal. Each entry stores the SHA-256 of itself and of the previous one, which
/// reveals accidental or casual edits. It is not a protection against the owner of the file.
class AuditLog {
public:
    explicit AuditLog(QString path) : m_path(std::move(path)) {}

    /// Records an operation; the text is redacted. Failures are logged, never propagated.
    void record(const QString& action, const QString& target, const Status& status, const QString& detail = {});

    [[nodiscard]] Result<std::vector<AuditEntry>> entries() const;
    /// Index of the first entry whose hash does not match, or -1 when the chain is intact.
    [[nodiscard]] Result<int> verify() const;
    [[nodiscard]] Status exportCsv(const QString& path) const;

private:
    [[nodiscard]] static QString hashOf(const AuditEntry& entry, const QString& previous);

    QString m_path;
    QMutex m_mutex;
};

/// Quotes a CSV field, and neutralises spreadsheet formulas.
[[nodiscard]] QString csvField(const QString& text);

} // namespace aam
