// SPDX-License-Identifier: MIT
/// @file BackupManager.h
/// @brief Exports and imports the agent environment as a ZIP archive with a manifest.
#pragma once

#include "catalog/Catalog.h"
#include "core/Paths.h"
#include "core/Task.h"
#include "enterprise/Policy.h"
#include "repo/HookManager.h"

#include <vector>

namespace aam {

/// What to export. Sessions are off by default because of their size and content.
struct BackupOptions {
    bool instructions{true}; ///< Instructions, skills, commands, subagents and the shared library.
    bool settings{true};     ///< Agent settings and MCP servers, credentials removed.
    bool memories{true};
    bool hooks{true};
    bool sessions{false};
    QStringList products;    ///< Empty for every agent.
    QString passphrase;      ///< Enables AES-256 encryption when not empty (ZIP only).
};

struct BackupManifest {
    int schema{1};
    QString createdAt;
    QString application;
    QString home;            ///< Home directory of the exporting user, used to rewrite paths.
    QStringList products;
    QJsonObject agents;      ///< Installed agents and versions, for information.
    int fileCount{0};
};

/// One file of an archive, compared with this computer.
struct ImportItem {
    enum class State { New, Identical, Conflict };
    QString archivePath;
    QString target;  ///< Absolute destination.
    State state{State::New};
    QByteArray digest;      ///< SHA-256 announced by the manifest, verified again while importing.
    bool executable{false}; ///< Scripts of skills and hooks.
    bool isJson{false};
};

struct ImportPreview {
    QString file;                     ///< Read again by import(): sessions may not fit in memory.
    QString passphrase;
    QHash<QString, QString> pathMap;  ///< Old directory -> new directory.
    BackupManifest manifest;
    std::vector<ImportItem> items;
    QJsonObject hooks;     ///< Hook export, imported disabled.
    QStringList warnings;
};

enum class ConflictPolicy { Keep, Overwrite };

struct ImportReport {
    int written{0};
    int kept{0};
    int hooks{0};
};

class BackupManager {
public:
    BackupManager(const Catalog& catalog, HookManager& hooks, const Policy& policy, Paths paths)
        : m_catalog(catalog), m_hooks(hooks), m_policy(policy), m_paths(std::move(paths)) {}

    /// @param file Its extension selects the format: `.zip`, or `.tar.gz`, which cannot be encrypted.
    [[nodiscard]] Result<BackupManifest> exportTo(const QString& file, const BackupOptions& options, const QJsonObject& agents, const TaskContext& task);

    /// `ai-agents-<host>-<yyyyMMdd-HHmmss>` followed by ".zip" or ".tar.gz".
    [[nodiscard]] static QString fileName(const QString& extension, const QString& host, const QDateTime& time);
    /// Reads and verifies @p file without writing anything.
    /// @param pathMap Directory renames to apply in addition to the home directory.
    [[nodiscard]] Result<ImportPreview> preview(const QString& file, const QString& passphrase, const QHash<QString, QString>& pathMap, const TaskContext& task) const;

    /// Writes the previewed files. An overwritten file is first copied next to itself.
    [[nodiscard]] Result<ImportReport> import(const ImportPreview& preview, ConflictPolicy conflicts, const TaskContext& task);

    /// Directory name Claude Code derives from a working directory.
    [[nodiscard]] static QString encodeProjectDirectory(const QString& path);
    /// Replaces a directory by another one, only on path boundaries.
    [[nodiscard]] static QByteArray rewritePaths(QByteArray content, const QHash<QString, QString>& pathMap);
    /// Masks the credentials of a settings object, by key name and by value.
    [[nodiscard]] static QJsonValue withoutSecrets(const QJsonValue& value);

private:
    struct Source { QString archivePath; QString file; enum class Kind { Text, Json, Session, McpSubset } kind; QString mcpKey; bool executable{false}; };
    [[nodiscard]] std::vector<Source> collect(const BackupOptions& options) const;
    [[nodiscard]] bool isAllowedTarget(const QString& relative) const;

    const Catalog& m_catalog;
    HookManager& m_hooks;
    const Policy& m_policy;
    Paths m_paths;
};

} // namespace aam
