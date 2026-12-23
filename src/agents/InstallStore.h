// SPDX-License-Identifier: MIT
/// @file InstallStore.h
/// @brief Persistent record of what the application installed, used to update and remove it.
#pragma once

#include "core/Error.h"

#include <QHash>
#include <QMutex>
#include <QStringList>
#include <optional>

namespace aam {

enum class InstallMode {
    Isolated, ///< Private prefix and private runtime below the application data directory.
    User,     ///< Command exposed in `~/.local/bin`.
    Global,   ///< System-wide, through the privileged helper.
};

[[nodiscard]] QString toString(InstallMode mode);
[[nodiscard]] std::optional<InstallMode> installModeFromString(const QString& text);

/// One installation performed by this application.
struct InstallRecord {
    QString productId;
    InstallMode mode{InstallMode::Isolated};
    QString version;
    QString previousVersion;  ///< Enables a rollback after an update.
    QString prefix;           ///< Directory of the active version.
    QString previousPrefix;   ///< Directory of the previous version, kept for a rollback.
    QString binaryPath;       ///< Empty for a library.
    QString runtimeDir;       ///< Directory to prepend to PATH, or empty.
    QStringList createdPaths; ///< Files and directories to delete on removal.
    QString installedAt;      ///< ISO 8601, UTC.
    bool sandboxed{false};    ///< Run through Bubblewrap.
};

/// JSON-backed repository of InstallRecord.
class InstallStore {
public:
    explicit InstallStore(QString path) : m_path(std::move(path)) {}

    [[nodiscard]] Result<QHash<QString, InstallRecord>> all() const;
    [[nodiscard]] Result<std::optional<InstallRecord>> find(const QString& productId) const;
    [[nodiscard]] Status put(const InstallRecord& record);
    [[nodiscard]] Status remove(const QString& productId);

private:
    [[nodiscard]] Status save(const QHash<QString, InstallRecord>& records) const;
    QString m_path;
    QMutex m_writes; ///< Serialises read-modify-write cycles of this process.
};

} // namespace aam
