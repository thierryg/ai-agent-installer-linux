// SPDX-License-Identifier: MIT
/// @file SessionIndex.h
/// @brief Local SQLite index of the sessions: search, details and usage statistics.
#pragma once

#include "catalog/Catalog.h"
#include "core/Task.h"
#include "sessions/Session.h"

#include <memory>

struct sqlite3;

namespace aam {

/// Search criteria. Empty members do not filter.
struct SessionFilter {
    QString text;       ///< Full-text query; every word must match (prefix search).
    QString productId;
    QString directory;
    QString branch;
    QString model;
    QString effort;
    qint64 from{0};     ///< Sessions active at or after this instant (ms).
    qint64 to{0};       ///< Sessions started before this instant (ms).
    bool includeSubagents{false};
    int limit{500};
};

/// A search result or the header of a session.
struct SessionSummary {
    qint64 rowId{0};
    QString id, productId, parentId, file, title, directory, branch, agentVersion;
    QStringList models, efforts;
    qint64 startedAt{0}, endedAt{0}, activeMs{0};
    int messageCount{0};
    int turnCount{0};
    TokenUsage usage;
    QString excerpt; ///< Matching passage, with the terms between « and ».
};

struct SessionDetails {
    SessionSummary summary;
    std::vector<SessionMessage> messages;
    std::vector<SessionTurn> turns;
    std::vector<std::pair<QString, int>> tools;
    QStringList files;
    std::vector<SessionSummary> subagents;
};

/// One row of a statistics table.
struct UsageRow {
    QString key; ///< Product, model, directory, effort or day, depending on the grouping.
    int sessions{0};
    int turns{0};
    TokenUsage usage;
    qint64 firstUse{0};
    qint64 lastUse{0};
};

struct UsageTotals {
    int sessions{0};
    int messages{0};
    int turns{0};
    qint64 activeMs{0};
    TokenUsage usage;
};

enum class UsageGrouping { Product, Model, Directory, Day, Effort };

struct RefreshReport {
    int indexed{0};
    int unchanged{0};
    int removed{0};
    QStringList warnings;
};

/// Not thread-safe: each thread opens its own instance.
class SessionIndex {
public:
    [[nodiscard]] static Result<std::unique_ptr<SessionIndex>> open(const QString& databaseFile);
    ~SessionIndex();
    SessionIndex(const SessionIndex&) = delete;
    SessionIndex& operator=(const SessionIndex&) = delete;

    /// Indexes new and modified files, and forgets the deleted ones.
    [[nodiscard]] Result<RefreshReport> refresh(const Catalog& catalog, const QString& home, const TaskContext& task);
    [[nodiscard]] Status put(const Session& session, qint64 fileTime, qint64 fileSize);

    [[nodiscard]] Result<std::vector<SessionSummary>> search(const SessionFilter& filter) const;
    [[nodiscard]] Result<SessionDetails> details(qint64 rowId) const;
    /// Finds a session by identifier, or by unambiguous prefix.
    [[nodiscard]] Result<SessionSummary> find(const QString& id) const;

    [[nodiscard]] Result<UsageTotals> totals(const SessionFilter& filter) const;
    [[nodiscard]] Result<std::vector<UsageRow>> usage(UsageGrouping grouping, const SessionFilter& filter) const;
    [[nodiscard]] Result<std::vector<std::pair<QString, int>>> toolUsage(const SessionFilter& filter) const;
    /// Distinct working directories, most recent first.
    [[nodiscard]] Result<QStringList> directories() const;

private:
    class Statement;
    explicit SessionIndex(sqlite3* db) : m_db(db) {}
    [[nodiscard]] Status exec(const char* sql) const;
    [[nodiscard]] std::unexpected<Error> dbError(const char* what) const;
    [[nodiscard]] Status removeFile(const QString& file);

    sqlite3* m_db;
};

/// Renders a conversation. Credentials are masked.
[[nodiscard]] QString sessionToMarkdown(const SessionDetails& details);
[[nodiscard]] QByteArray sessionToJson(const SessionDetails& details);
[[nodiscard]] QString summariesToCsv(const std::vector<SessionSummary>& sessions);

} // namespace aam
