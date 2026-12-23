// SPDX-License-Identifier: MIT
#include "auth/SecretStore.h"

// GLib uses "signals" as an identifier, which Qt defines as a macro.
#undef signals
#include <libsecret/secret.h>

namespace aam {
namespace {

const SecretSchema* schema() {
    static const SecretSchema instance = {
        "io.github.thierryg.AiAgentManager",
        SECRET_SCHEMA_NONE,
        {{"product", SECRET_SCHEMA_ATTRIBUTE_STRING}, {"name", SECRET_SCHEMA_ATTRIBUTE_STRING}, {nullptr, SECRET_SCHEMA_ATTRIBUTE_STRING}},
        0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
    return &instance;
}

/// Consumes @p error.
std::unexpected<Error> keyringError(GError* error) {
    const QString detail = error != nullptr ? QString::fromUtf8(error->message) : QString();
    g_clear_error(&error);
    return fail(ErrorCode::Authentication, QStringLiteral("The system keyring is not available"), detail,
                QStringLiteral("Unlock or install a Secret Service provider such as GNOME Keyring, KWallet or KeePassXC"));
}

} // namespace

Status LibsecretStore::store(const QString& productId, const QString& name, const QString& secret) {
    GError* error = nullptr;
    const QByteArray label = QStringLiteral("AI Agent Manager: %1 (%2)").arg(productId, name).toUtf8();
    secret_password_store_sync(schema(), SECRET_COLLECTION_DEFAULT, label.constData(), secret.toUtf8().constData(), nullptr,
                               &error, "product", productId.toUtf8().constData(), "name", name.toUtf8().constData(), nullptr);
    if (error != nullptr)
        return keyringError(error);
    return {};
}

Result<std::optional<QString>> LibsecretStore::lookup(const QString& productId, const QString& name) {
    GError* error = nullptr;
    gchar* secret = secret_password_lookup_sync(schema(), nullptr, &error, "product", productId.toUtf8().constData(),
                                                "name", name.toUtf8().constData(), nullptr);
    if (error != nullptr)
        return keyringError(error);
    if (secret == nullptr)
        return std::optional<QString>();
    std::optional<QString> value = QString::fromUtf8(secret);
    secret_password_free(secret); // Wipes the buffer before releasing it.
    return value;
}

Status LibsecretStore::remove(const QString& productId, const QString& name) {
    GError* error = nullptr;
    secret_password_clear_sync(schema(), nullptr, &error, "product", productId.toUtf8().constData(), "name",
                               name.toUtf8().constData(), nullptr);
    if (error != nullptr)
        return keyringError(error);
    return {};
}

Status MemorySecretStore::store(const QString& productId, const QString& name, const QString& secret) {
    m_secrets.insert(productId + u'/' + name, secret);
    return {};
}

Result<std::optional<QString>> MemorySecretStore::lookup(const QString& productId, const QString& name) {
    const auto it = m_secrets.constFind(productId + u'/' + name);
    return it == m_secrets.cend() ? std::optional<QString>() : std::optional(*it);
}

Status MemorySecretStore::remove(const QString& productId, const QString& name) {
    m_secrets.remove(productId + u'/' + name);
    return {};
}

} // namespace aam
