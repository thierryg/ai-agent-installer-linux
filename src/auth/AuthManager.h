// SPDX-License-Identifier: MIT
/// @file AuthManager.h
/// @brief License mode of each agent: API key, subscription, team, enterprise or cloud.
#pragma once

#include "auth/SecretStore.h"
#include "catalog/Catalog.h"
#include "enterprise/Policy.h"
#include "platform/Http.h"

namespace aam {

/// License metadata chosen by the user. Never contains the secret itself.
struct LicenseProfile {
    QString method;       ///< Empty when nothing was configured here.
    QString organisation; ///< Free text, shown in the interface.
};

class AuthManager {
public:
    AuthManager(ISecretStore& secrets, IHttpClient& http, const Policy& policy, QString stateFile)
        : m_secrets(secrets), m_http(http), m_policy(policy), m_stateFile(std::move(stateFile)) {}

    [[nodiscard]] Result<LicenseProfile> profile(const Product& product) const;
    /// Selects a license mode among those the vendor supports and the policy allows.
    [[nodiscard]] Status setProfile(const Product& product, const LicenseProfile& profile);

    [[nodiscard]] Status storeApiKey(const Product& product, const QString& key);
    [[nodiscard]] Result<bool> hasApiKey(const Product& product);
    /// Forgets the key and the license mode.
    [[nodiscard]] Status disconnect(const Product& product);

    /// Calls the read-only verification endpoint of the vendor with the stored key.
    [[nodiscard]] Status verifyApiKey(const Product& product, const TaskContext& task);

    /// Variables to set when starting the agent. The key is only injected in "api_key" mode:
    /// otherwise several CLIs would silently bill the API instead of the subscription.
    [[nodiscard]] Result<QHash<QString, QString>> environment(const Product& product);

private:
    ISecretStore& m_secrets;
    IHttpClient& m_http;
    const Policy& m_policy;
    QString m_stateFile;
};

} // namespace aam
