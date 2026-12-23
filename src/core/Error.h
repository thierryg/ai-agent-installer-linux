// SPDX-License-Identifier: MIT
/// @file Error.h
/// @brief Error model shared by every layer: no exception crosses a module boundary.
#pragma once

#include <QString>
#include <expected>

namespace aam {

/// Machine-readable error category.
enum class ErrorCode {
    InvalidArgument,
    NotFound,
    AlreadyExists,
    PermissionDenied,
    Io,
    Parse,
    Network,
    Timeout,
    Cancelled,
    ProcessFailed,
    DependencyMissing,
    Unsupported,
    Integrity,
    PolicyViolation,
    Authentication,
    Database,
};

/// Stable identifier of @p code, used in logs, in the audit trail and by the CLI.
[[nodiscard]] QString toString(ErrorCode code);

/// A failure: what happened, on what, and what the user can do about it.
struct Error {
    ErrorCode code{ErrorCode::InvalidArgument};
    QString message; ///< One sentence, safe to display.
    QString detail;  ///< Technical context (stderr excerpt, path, ...). May be empty.
    QString hint;    ///< Suggested resolution. May be empty.

    /// Single-line rendering for logs and terminals.
    [[nodiscard]] QString describe() const;
};

/// Result of an operation that can fail.
template <typename T>
using Result = std::expected<T, Error>;

/// Result of an operation that returns nothing on success.
using Status = std::expected<void, Error>;

/// Builds the error alternative of a Result.
[[nodiscard]] inline std::unexpected<Error> fail(ErrorCode code, QString message,
                                                 QString detail = {}, QString hint = {}) {
    return std::unexpected<Error>(
        Error{code, std::move(message), std::move(detail), std::move(hint)});
}

} // namespace aam
