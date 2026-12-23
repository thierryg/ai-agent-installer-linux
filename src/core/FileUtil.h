// SPDX-License-Identifier: MIT
/// @file FileUtil.h
/// @brief Checked file primitives: atomic writes, bounded reads, JSON helpers.
#pragma once

#include "core/Error.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>

namespace aam {

/// Reads a whole file; refuses files larger than @p maxBytes.
[[nodiscard]] Result<QByteArray> readFile(const QString& path, qint64 maxBytes = 64LL * 1024 * 1024);

/// Atomically replaces @p path (temporary file + rename), creating parent directories.
/// A symbolic link is followed, so that dotfile managers keep working.
/// @param ownerOnly Restrict the file to mode 0600.
[[nodiscard]] Status writeFile(const QString& path, const QByteArray& data, bool ownerOnly = false);

/// Appends one line to @p path (mode 0600), creating it when needed.
[[nodiscard]] Status appendLine(const QString& path, const QByteArray& line);

/// Reads a JSON object. A missing file is an error (ErrorCode::NotFound).
[[nodiscard]] Result<QJsonObject> readJsonObject(const QString& path);

/// Same as readJsonObject(), but a missing or empty file yields an empty object.
[[nodiscard]] Result<QJsonObject> readJsonObjectOrEmpty(const QString& path);

/// Writes a JSON object atomically, indented.
[[nodiscard]] Status writeJsonObject(const QString& path, const QJsonObject& object, bool ownerOnly = false);

/// Copies @p path next to it as `<name>.aam-backup-<UTC timestamp>`; empty result if absent.
[[nodiscard]] Result<QString> backupFile(const QString& path);

/// Converts a JSON string array.
[[nodiscard]] QStringList toStringList(const QJsonValue& value);

/// Quotes @p argument for POSIX shells; plain words are returned unchanged.
[[nodiscard]] QString shellQuote(const QString& argument);

} // namespace aam
