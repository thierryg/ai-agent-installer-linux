// SPDX-License-Identifier: MIT
/// @file Discovery.h
/// @brief Inventories what already exists on the computer and detects manual changes.
#pragma once

#include "agents/AgentManager.h"
#include "ide/IdeManager.h"
#include "models/ModelInventory.h"
#include "repo/HookManager.h"
#include "repo/McpManager.h"
#include "sessions/SessionIndex.h"

#include <optional>
#include <vector>

namespace aam {

/// One fact about the environment. Two facts with the same key describe the same thing.
struct InventoryItem {
    QString category; ///< "agent", "runtime", "configuration", "login", "variable", "skill", "hook", "mcp", "editor", "extension", "model", "repository".
    QString id;
    QString name;
    QString version;
    QString path;
    QString source;   ///< How it was installed, or which agent it belongs to.
    QString note;

    [[nodiscard]] QString key() const { return category + u'|' + id + u'|' + path; }
    [[nodiscard]] bool operator==(const InventoryItem&) const = default;
};

struct Inventory {
    QString takenAt; ///< ISO 8601, UTC.
    std::vector<InventoryItem> items;

    [[nodiscard]] QJsonObject toJson() const;
    [[nodiscard]] static Inventory fromJson(const QJsonObject& object);
    [[nodiscard]] std::vector<InventoryItem> of(const QString& category) const;
};

struct InventoryChange {
    enum class Kind { Added, Removed, Modified };
    Kind kind{Kind::Added};
    InventoryItem before;
    InventoryItem after;
};

/// Result of a synchronisation.
struct SyncReport {
    bool firstRun{false};
    Inventory current;
    std::vector<InventoryChange> changes; ///< Empty on the first run.
};

class Discovery {
public:
    struct Services {
        const Catalog& catalog;
        AgentManager& agents;
        HookManager& hooks;
        McpManager& mcp;
        IdeManager& ide;
        IProcessRunner& runner;
    };

    Discovery(Services services, Paths paths) : m_services(services), m_paths(std::move(paths)) {}

    /// Inspects the computer. Read-only; credential files are only checked for existence.
    /// @param repositories Repositories to include in addition to the user scope.
    [[nodiscard]] Inventory scan(const QStringList& repositories, const TaskContext& task) const;

    /// Scans, compares with the stored inventory and replaces it.
    [[nodiscard]] Result<SyncReport> synchronize(const QStringList& repositories, const TaskContext& task) const;

    /// Inventory of the last analysis, without inspecting the computer; nothing before the first one.
    [[nodiscard]] std::optional<Inventory> lastInventory() const;

    /// Directories searched for the agents: PATH plus the usual per-user locations a desktop session may not have in it.
    [[nodiscard]] static QStringList binaryDirectories(const Paths& paths);

    /// Git working trees among the directories where the agents already worked.
    [[nodiscard]] QStringList suggestRepositories(const SessionIndex& index) const;

    [[nodiscard]] static std::vector<InventoryChange> compare(const Inventory& before, const Inventory& after);

    /// Guesses the installation method from the location of a binary.
    [[nodiscard]] static QString installSource(const QString& canonicalPath, const QString& home);
    /// Command that updates an agent installed outside this application, or an empty string.
    [[nodiscard]] static QString updateHint(const Product& product, const QString& source);

private:
    [[nodiscard]] QString snapshotFile() const { return m_paths.data + "/inventory.json"; }
    void scanAgents(Inventory& inventory, const TaskContext& task) const;
    void scanScope(Inventory& inventory, const Product& product, const QString& repository) const;
    void scanVariables(Inventory& inventory) const;

    Services m_services;
    Paths m_paths;
};

} // namespace aam
