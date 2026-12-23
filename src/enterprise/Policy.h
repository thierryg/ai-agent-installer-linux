// SPDX-License-Identifier: MIT
/// @file Policy.h
/// @brief Organisation and user rules restricting what the application may do.
#pragma once

#include "catalog/Catalog.h"
#include "core/Error.h"

#include <QHash>
#include <QStringList>

namespace aam {

/// A set of restrictions. An empty allow-list means "no restriction".
struct Policy {
    static constexpr auto kSystemFile = "/etc/ai-agent-manager/policy.json";

    QStringList allowedProviders;
    QStringList blockedProducts;
    QStringList allowedInstallModes;
    QStringList allowedAuthMethods;
    QStringList allowedMcpServers;
    QStringList blockedMcpServers;
    QHash<QString, QString> minimumVersions; ///< Product id -> version.
    bool requireSandbox{false};
    bool allowSessionExport{true};

    [[nodiscard]] static Result<Policy> fromJson(const QJsonObject& object);
    [[nodiscard]] QJsonObject toJson() const;

    /// Combines two policies; the most restrictive rule wins, so a user file cannot relax the
    /// organisation file.
    [[nodiscard]] static Policy merge(const Policy& organisation, const Policy& user);

    /// Loads and merges the system-wide and the user policy. An unreadable policy is an error:
    /// the application must not fall back to "everything allowed".
    [[nodiscard]] static Result<Policy> load(const QString& systemFile, const QString& userFile);

    [[nodiscard]] Status checkProduct(const Product& product) const;
    [[nodiscard]] Status checkInstall(const Product& product, const QString& mode, bool sandboxed) const;
    [[nodiscard]] Status checkVersion(const Product& product, const QString& version) const;
    [[nodiscard]] Status checkAuthMethod(const QString& method) const;
    [[nodiscard]] Status checkMcpServer(const QString& name) const;
    [[nodiscard]] Status checkSessionExport() const;
};

} // namespace aam
