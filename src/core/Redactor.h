// SPDX-License-Identifier: MIT
/// @file Redactor.h
/// @brief Masks credentials in any text that leaves the process.
#pragma once

#include <QString>

namespace aam {

/// Replaces API keys, bearer tokens, private keys and `NAME_API_KEY=value` pairs with a marker.
///
/// Detection is pattern based: it reduces the risk of a leak but cannot prove that a text
/// holds no secret. The application therefore never relies on it to *store* secrets safely.
[[nodiscard]] QString redactSecrets(const QString& text);

/// True when redactSecrets() would change @p text.
[[nodiscard]] bool containsSecret(const QString& text);

} // namespace aam
