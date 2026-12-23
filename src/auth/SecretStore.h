// SPDX-License-Identifier: MIT
/// @file SecretStore.h
/// @brief Credential storage. The only supported persistent backend is the Secret Service.
#pragma once

#include "core/Error.h"

#include <QHash>
#include <QString>
#include <optional>

namespace aam {

/// Stores one secret per (product, name) pair.
class ISecretStore {
public:
    virtual ~ISecretStore() = default;
    [[nodiscard]] virtual Status store(const QString& productId, const QString& name, const QString& secret) = 0;
    [[nodiscard]] virtual Result<std::optional<QString>> lookup(const QString& productId, const QString& name) = 0;
    [[nodiscard]] virtual Status remove(const QString& productId, const QString& name) = 0;
};

/// GNOME Keyring, KWallet or KeePassXC through the freedesktop.org Secret Service API.
class LibsecretStore final : public ISecretStore {
public:
    [[nodiscard]] Status store(const QString& productId, const QString& name, const QString& secret) override;
    [[nodiscard]] Result<std::optional<QString>> lookup(const QString& productId, const QString& name) override;
    [[nodiscard]] Status remove(const QString& productId, const QString& name) override;
};

/// Volatile store for tests.
class MemorySecretStore final : public ISecretStore {
public:
    [[nodiscard]] Status store(const QString& productId, const QString& name, const QString& secret) override;
    [[nodiscard]] Result<std::optional<QString>> lookup(const QString& productId, const QString& name) override;
    [[nodiscard]] Status remove(const QString& productId, const QString& name) override;

private:
    QHash<QString, QString> m_secrets;
};

} // namespace aam
