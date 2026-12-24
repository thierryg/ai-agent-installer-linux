// SPDX-License-Identifier: MIT
/// @file ChangeWatcher.h
/// @brief Notices that files of the agents changed since the last analysis, without reading them again.
#pragma once

#include "editor/DocumentStore.h"
#include "ide/IdeManager.h"
#include "repo/HookManager.h"
#include "repo/McpManager.h"

#include <QHash>
#include <optional>
#include <vector>

namespace aam {

/// Kinds of files that evolve outside the application. The order is the one of the interface.
enum class WatchArea { Agents, Editors, Models, Sessions, Documents, Hooks, Mcp };

/// What identifies a watched thing.
struct WatchKey {
    WatchArea area{WatchArea::Sessions};
    QString scope; ///< Repository, or empty for the user scope.
    QString name;  ///< Path, or identifier inside a shared configuration file.

    [[nodiscard]] bool operator==(const WatchKey&) const = default;
};
[[nodiscard]] inline size_t qHash(const WatchKey& key, size_t seed = 0) { return qHashMulti(seed, static_cast<int>(key.area), key.scope, key.name); }

/// Fingerprint of every watched thing at one moment. Holds no content: only dates, sizes and digests.
struct WatchSnapshot {
    QHash<WatchKey, QString> entries;

    [[nodiscard]] QJsonObject toJson() const;
    [[nodiscard]] static WatchSnapshot fromJson(const QJsonObject& object);
    /// Takes the entries of @p area from @p other.
    void replaceArea(WatchArea area, const WatchSnapshot& other);
    /// Applies what changed from @p before to @p after, except the sessions: they need the index.
    void absorb(const WatchSnapshot& before, const WatchSnapshot& after);
};

struct WatchChange {
    enum class Kind { Added, Modified, Removed };
    WatchKey key;
    Kind kind{Kind::Added};

    [[nodiscard]] bool operator==(const WatchChange&) const = default;
};

/// Compares cheap snapshots instead of using inotify: a session tree has too many directories,
/// and the files shared with other data (such as `~/.claude.json`) change all the time.
class ChangeWatcher {
public:
    struct Services {
        const Catalog& catalog;
        const DocumentStore& documents;
        const HookManager& hooks;
        const McpManager& mcp;
        const IdeManager& ide;
    };
    /// A session that is still being written is reported once it has been quiet for this long.
    static constexpr qint64 kQuietMs = 60'000;

    ChangeWatcher(Services services, Paths paths) : m_services(services), m_paths(std::move(paths)) {}

    /// Read-only; to be called in a worker thread.
    [[nodiscard]] WatchSnapshot capture(const QStringList& repositories) const;

    /// Snapshot of the last analysis, or nothing before the first one.
    [[nodiscard]] std::optional<WatchSnapshot> load() const;
    [[nodiscard]] Status save(const WatchSnapshot& snapshot) const;

    /// Differences, in a stable order.
    /// @param now Milliseconds since the epoch.
    [[nodiscard]] static std::vector<WatchChange> compare(const WatchSnapshot& before, const WatchSnapshot& after, qint64 now);

private:
    [[nodiscard]] QString file() const { return m_paths.data + "/watch.json"; }

    Services m_services;
    Paths m_paths;
};

} // namespace aam
