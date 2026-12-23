// SPDX-License-Identifier: MIT
/// @file Jsonc.h
/// @brief Edits JSON configuration files in place, keeping comments, key order and layout.
#pragma once

#include "core/Error.h"

#include <QByteArray>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonValue>
#include <vector>

namespace aam::jsonc {

/// Parses JSON with `//` and `/* */` comments and trailing commas. Empty text is an empty object.
[[nodiscard]] Result<QJsonObject> parse(const QByteArray& text);

/// Sets a top-level member; an undefined @p value removes it. Every other byte is preserved.
[[nodiscard]] Result<QByteArray> setMember(const QByteArray& text, const QString& key, const QJsonValue& value);

/// Reads @p path, applies setMember(), and writes the file back atomically.
[[nodiscard]] Status updateFile(const QString& path, const QString& key, const QJsonValue& value);

/// Reads and parses @p path; a missing file is an empty object.
[[nodiscard]] Result<QJsonObject> readFileOrEmpty(const QString& path);

} // namespace aam::jsonc
