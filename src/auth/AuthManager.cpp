// SPDX-License-Identifier: MIT
#include "auth/AuthManager.h"

#include "core/FileUtil.h"

namespace aam {
namespace {
const QString kApiKey = QStringLiteral("api_key");
}

Result<LicenseProfile> AuthManager::profile(const Product& product) const {
    const auto root = readJsonObjectOrEmpty(m_stateFile);
    if (!root)
        return std::unexpected(root.error());
    const QJsonObject o = root->value(product.id).toObject();
    return LicenseProfile{o.value("method").toString(), o.value("organisation").toString()};
}

Status AuthManager::setProfile(const Product& product, const LicenseProfile& profile) {
    if (!product.auth.methods.contains(profile.method))
        return fail(ErrorCode::Unsupported, QStringLiteral("%1 does not support this license mode").arg(product.name), profile.method);
    if (const Status status = m_policy.checkAuthMethod(profile.method); !status)
        return status;
    auto root = readJsonObjectOrEmpty(m_stateFile);
    if (!root)
        return std::unexpected(root.error());
    root->insert(product.id, QJsonObject{{"method", profile.method}, {"organisation", profile.organisation}});
    return writeJsonObject(m_stateFile, *root, true);
}

Status AuthManager::storeApiKey(const Product& product, const QString& key) {
    if (product.auth.apiKeyEnv.isEmpty())
        return fail(ErrorCode::Unsupported, QStringLiteral("%1 does not accept an API key").arg(product.name));
    const QString trimmed = key.trimmed();
    if (trimmed.isEmpty() || trimmed.contains(QChar::LineFeed) || trimmed.contains(u' '))
        return fail(ErrorCode::InvalidArgument, QStringLiteral("The API key is empty or contains spaces"));
    if (const Status status = m_policy.checkAuthMethod(kApiKey); !status)
        return status;
    if (const Status status = m_secrets.store(product.id, kApiKey, trimmed); !status)
        return status;
    const auto current = profile(product);
    return setProfile(product, {kApiKey, current ? current->organisation : QString()});
}

Result<bool> AuthManager::hasApiKey(const Product& product) {
    const auto key = m_secrets.lookup(product.id, kApiKey);
    if (!key)
        return std::unexpected(key.error());
    return key->has_value();
}

Status AuthManager::disconnect(const Product& product) {
    if (const Status status = m_secrets.remove(product.id, kApiKey); !status)
        return status;
    auto root = readJsonObjectOrEmpty(m_stateFile);
    if (!root)
        return std::unexpected(root.error());
    root->remove(product.id);
    return writeJsonObject(m_stateFile, *root, true);
}

Status AuthManager::verifyApiKey(const Product& product, const TaskContext& task) {
    if (product.auth.testUrl.isEmpty())
        return fail(ErrorCode::Unsupported, QStringLiteral("%1 offers no key verification endpoint").arg(product.name));
    const auto key = m_secrets.lookup(product.id, kApiKey);
    if (!key)
        return std::unexpected(key.error());
    if (!*key)
        return fail(ErrorCode::NotFound, QStringLiteral("No API key is stored for %1").arg(product.name));
    QString value = product.auth.testValue;
    value.replace(QStringLiteral("{key}"), **key);
    IHttpClient::Headers headers{{product.auth.testHeader.toUtf8(), value.toUtf8()}};
    if (product.providerId == u"anthropic")
        headers.insert("anthropic-version", "2023-06-01");
    const auto reply = m_http.get(QUrl(product.auth.testUrl), task, headers);
    return reply ? Status{} : Status(std::unexpected(reply.error()));
}

Result<QHash<QString, QString>> AuthManager::environment(const Product& product) {
    QHash<QString, QString> variables;
    const auto current = profile(product);
    if (!current)
        return std::unexpected(current.error());
    if (current->method.isEmpty())
        return variables;
    if (const Status status = m_policy.checkAuthMethod(current->method); !status)
        return std::unexpected(status.error());
    if (current->method != kApiKey || product.auth.apiKeyEnv.isEmpty())
        return variables;
    const auto key = m_secrets.lookup(product.id, kApiKey);
    if (!key)
        return std::unexpected(key.error());
    if (*key)
        variables.insert(product.auth.apiKeyEnv.first(), **key);
    return variables;
}

} // namespace aam
