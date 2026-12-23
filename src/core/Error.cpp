// SPDX-License-Identifier: MIT
#include "core/Error.h"

namespace aam {

QString toString(ErrorCode code) {
    switch (code) {
    case ErrorCode::InvalidArgument: return QStringLiteral("invalid-argument");
    case ErrorCode::NotFound: return QStringLiteral("not-found");
    case ErrorCode::AlreadyExists: return QStringLiteral("already-exists");
    case ErrorCode::PermissionDenied: return QStringLiteral("permission-denied");
    case ErrorCode::Io: return QStringLiteral("io");
    case ErrorCode::Parse: return QStringLiteral("parse");
    case ErrorCode::Network: return QStringLiteral("network");
    case ErrorCode::Timeout: return QStringLiteral("timeout");
    case ErrorCode::Cancelled: return QStringLiteral("cancelled");
    case ErrorCode::ProcessFailed: return QStringLiteral("process-failed");
    case ErrorCode::DependencyMissing: return QStringLiteral("dependency-missing");
    case ErrorCode::Unsupported: return QStringLiteral("unsupported");
    case ErrorCode::Integrity: return QStringLiteral("integrity");
    case ErrorCode::PolicyViolation: return QStringLiteral("policy-violation");
    case ErrorCode::Authentication: return QStringLiteral("authentication");
    case ErrorCode::Database: return QStringLiteral("database");
    }
    return QStringLiteral("unknown");
}

QString Error::describe() const {
    QString text = QStringLiteral("[%1] %2").arg(toString(code), message);
    if (!detail.isEmpty())
        text += QStringLiteral(" (%1)").arg(detail.simplified());
    if (!hint.isEmpty())
        text += QStringLiteral(" - %1").arg(hint);
    return text;
}

} // namespace aam
