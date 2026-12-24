// SPDX-License-Identifier: MIT
/// @file Paths.h
/// @brief Every location the application reads or writes, derived from one root set.
#pragma once

#include <QString>

namespace aam {

/// XDG-compliant directory layout. Tests build one on a temporary directory.
struct Paths {
    QString home;   ///< User home directory.
    QString config; ///< `$XDG_CONFIG_HOME/ai-agent-manager`
    QString data;   ///< `$XDG_DATA_HOME/ai-agent-manager`
    QString cache;  ///< `$XDG_CACHE_HOME/ai-agent-manager`
    QString temporary; ///< Where the agents keep their working files: `$CLAUDE_CODE_TMPDIR` or `/tmp`.

    /// Layout of the current user, from the environment.
    [[nodiscard]] static Paths forCurrentUser();
    /// Self-contained layout below @p root (used by tests and by `aamctl --root`).
    [[nodiscard]] static Paths under(const QString& root);

    [[nodiscard]] QString agentDir(const QString& productId) const { return data + "/agents/" + productId; }
    [[nodiscard]] QString runtimesDir() const { return data + "/runtimes"; }
    [[nodiscard]] QString launchersDir() const { return data + "/bin"; }
    [[nodiscard]] QString userBinDir() const { return home + "/.local/bin"; }
    [[nodiscard]] QString installsFile() const { return data + "/installs.json"; }
    [[nodiscard]] QString sessionIndexFile() const { return data + "/sessions.sqlite"; }
    [[nodiscard]] QString backupsDir() const { return data + "/backups"; }
    [[nodiscard]] QString libraryDir() const { return data + "/library"; }
    [[nodiscard]] QString auditFile() const { return data + "/audit.jsonl"; }
    [[nodiscard]] QString logFile() const { return data + "/aam.log"; }
    [[nodiscard]] QString settingsFile() const { return config + "/settings.json"; }
    [[nodiscard]] QString policyFile() const { return config + "/policy.json"; }
    [[nodiscard]] QString downloadsDir() const { return cache + "/downloads"; }
};

/// Read-only application data: `AAM_DATA_DIR`, then the install prefix, then the source tree.
/// @param relative Path below the data directory, such as "catalog".
/// @return Absolute path, or an empty string when nothing provides it.
[[nodiscard]] QString findAppData(const QString& relative);

} // namespace aam
