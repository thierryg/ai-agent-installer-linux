// SPDX-License-Identifier: MIT
#include "sessions/SessionIndex.h"

#include "core/FileUtil.h"
#include "core/Redactor.h"
#include "enterprise/AuditLog.h"
#include "sessions/SessionReader.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <algorithm>
#include <sqlite3.h>
#include <variant>

namespace aam {
namespace {

constexpr int kSchemaVersion = 1;
const QString kListSeparator = QStringLiteral("\n");

constexpr const char* kSchema = R"sql(
CREATE TABLE sessions(
  id INTEGER PRIMARY KEY, session_id TEXT NOT NULL, product TEXT NOT NULL, parent TEXT NOT NULL,
  file TEXT NOT NULL, title TEXT NOT NULL, directory TEXT NOT NULL, branch TEXT NOT NULL, version TEXT NOT NULL,
  models TEXT NOT NULL, efforts TEXT NOT NULL, started INTEGER NOT NULL, ended INTEGER NOT NULL, active INTEGER NOT NULL,
  messages INTEGER NOT NULL, UNIQUE(product, session_id));
CREATE INDEX sessions_time ON sessions(ended);
CREATE INDEX sessions_parent ON sessions(parent);
CREATE TABLE files(path TEXT PRIMARY KEY, mtime INTEGER NOT NULL, size INTEGER NOT NULL) WITHOUT ROWID;
CREATE TABLE turns(
  session INTEGER NOT NULL REFERENCES sessions(id) ON DELETE CASCADE, time INTEGER NOT NULL, model TEXT NOT NULL,
  effort TEXT NOT NULL, input INTEGER NOT NULL, output INTEGER NOT NULL, cache_read INTEGER NOT NULL,
  cache_write INTEGER NOT NULL, reasoning INTEGER NOT NULL, known INTEGER NOT NULL);
CREATE INDEX turns_session ON turns(session);
CREATE INDEX turns_time ON turns(time);
CREATE TABLE tools(session INTEGER NOT NULL REFERENCES sessions(id) ON DELETE CASCADE, name TEXT NOT NULL, count INTEGER NOT NULL);
CREATE INDEX tools_session ON tools(session);
CREATE TABLE changed(session INTEGER NOT NULL REFERENCES sessions(id) ON DELETE CASCADE, path TEXT NOT NULL);
CREATE INDEX changed_session ON changed(session);
CREATE TABLE messages(
  id INTEGER PRIMARY KEY, session INTEGER NOT NULL REFERENCES sessions(id) ON DELETE CASCADE,
  role TEXT NOT NULL, time INTEGER NOT NULL, body TEXT NOT NULL);
CREATE INDEX messages_session ON messages(session);
CREATE VIRTUAL TABLE search USING fts5(body, content='messages', content_rowid='id', tokenize='unicode61 remove_diacritics 2');
CREATE TRIGGER messages_ai AFTER INSERT ON messages BEGIN INSERT INTO search(rowid, body) VALUES (new.id, new.body); END;
CREATE TRIGGER messages_ad AFTER DELETE ON messages BEGIN INSERT INTO search(search, rowid, body) VALUES('delete', old.id, old.body); END;
)sql";

constexpr const char* kSummaryColumns =
    "s.id, s.session_id, s.product, s.parent, s.file, s.title, s.directory, s.branch, s.version, s.models, s.efforts, "
    "s.started, s.ended, s.active, s.messages, "
    "(SELECT COUNT(*) FROM turns t WHERE t.session = s.id), "
    "(SELECT COALESCE(SUM(input),0) FROM turns t WHERE t.session = s.id), (SELECT COALESCE(SUM(output),0) FROM turns t WHERE t.session = s.id), "
    "(SELECT COALESCE(SUM(cache_read),0) FROM turns t WHERE t.session = s.id), (SELECT COALESCE(SUM(cache_write),0) FROM turns t WHERE t.session = s.id), "
    "(SELECT COALESCE(SUM(reasoning),0) FROM turns t WHERE t.session = s.id), (SELECT COALESCE(MAX(known),0) FROM turns t WHERE t.session = s.id)";

using Value = std::variant<qint64, QString>;

/// SQL condition with its bound values.
struct Where {
    QString sql{QStringLiteral("1")};
    std::vector<Value> values;
    void add(const QString& condition, std::initializer_list<Value> bound = {}) {
        sql += QStringLiteral(" AND ") + condition;
        values.insert(values.end(), bound);
    }
};

/// Turns user input into an FTS5 query: quoted words cannot be parsed as operators.
QString ftsQuery(const QString& text) {
    QStringList terms;
    for (QString word : text.simplified().split(u' ', Qt::SkipEmptyParts))
        terms << u'"' + word.replace(u'"', QStringLiteral("\"\"")) + QStringLiteral("\"*");
    return terms.join(u' ');
}

/// Conditions on the session itself (alias `s`).
Where sessionWhere(const SessionFilter& f) {
    Where where;
    if (!f.includeSubagents) where.add("s.parent = ''");
    if (!f.productId.isEmpty()) where.add("s.product = ?", {f.productId});
    if (!f.directory.isEmpty()) where.add("(s.directory = ? OR s.directory LIKE ? ESCAPE '\\')", {f.directory, QString(f.directory).replace(u'\\', "\\\\").replace(u'%', "\\%").replace(u'_', "\\_") + "/%"});
    if (!f.branch.isEmpty()) where.add("s.branch = ?", {f.branch});
    if (!f.model.isEmpty()) where.add("EXISTS(SELECT 1 FROM turns t WHERE t.session = s.id AND t.model = ?)", {f.model});
    if (!f.effort.isEmpty()) where.add("EXISTS(SELECT 1 FROM turns t WHERE t.session = s.id AND t.effort = ?)", {f.effort});
    if (f.from > 0) where.add("s.ended >= ?", {f.from});
    if (f.to > 0) where.add("s.started < ?", {f.to});
    if (!f.text.trimmed().isEmpty())
        where.add("(s.session_id LIKE ? OR s.title LIKE ? OR s.id IN (SELECT m.session FROM search JOIN messages m ON m.id = search.rowid WHERE search MATCH ?))",
                  {f.text.trimmed() + u'%', u'%' + f.text.trimmed() + u'%', ftsQuery(f.text)});
    return where;
}

/// Conditions on the turns (alias `t`), for the statistics: tokens are dated by turn, not by session.
Where turnWhere(const SessionFilter& f) {
    SessionFilter base = f;
    base.from = base.to = 0;
    base.model.clear();
    base.effort.clear();
    base.includeSubagents = true; // Their tokens were really consumed.
    Where where = sessionWhere(base);
    if (!f.model.isEmpty()) where.add("t.model = ?", {f.model});
    if (!f.effort.isEmpty()) where.add("t.effort = ?", {f.effort});
    if (f.from > 0) where.add("t.time >= ?", {f.from});
    if (f.to > 0) where.add("t.time < ?", {f.to});
    return where;
}

} // namespace

/// RAII prepared statement.
class SessionIndex::Statement {
public:
    Statement(sqlite3* db, const QString& sql) { m_ok = sqlite3_prepare_v2(db, sql.toUtf8().constData(), -1, &m_statement, nullptr) == SQLITE_OK; }
    ~Statement() { sqlite3_finalize(m_statement); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    [[nodiscard]] bool ok() const { return m_ok; }
    void bind(const Value& value) {
        ++m_index;
        if (const auto* integer = std::get_if<qint64>(&value)) {
            sqlite3_bind_int64(m_statement, m_index, *integer);
        } else {
            const QByteArray bytes = std::get<QString>(value).toUtf8();
            sqlite3_bind_text(m_statement, m_index, bytes.constData(), static_cast<int>(bytes.size()), SQLITE_TRANSIENT);
        }
    }
    void bind(const std::vector<Value>& values) { for (const Value& value : values) bind(value); }
    /// Fetches the next row; false at the end or on error (see failed()).
    bool next() {
        m_result = sqlite3_step(m_statement);
        return m_result == SQLITE_ROW;
    }
    [[nodiscard]] bool failed() const { return m_result != SQLITE_DONE && m_result != SQLITE_ROW; }
    void reset() {
        sqlite3_reset(m_statement);
        m_index = 0;
    }
    [[nodiscard]] qint64 integer(int column) const { return sqlite3_column_int64(m_statement, column); }
    [[nodiscard]] QString text(int column) const {
        return QString::fromUtf8(reinterpret_cast<const char*>(sqlite3_column_text(m_statement, column)), sqlite3_column_bytes(m_statement, column));
    }

private:
    sqlite3_stmt* m_statement{nullptr};
    int m_index{0};
    int m_result{SQLITE_DONE};
    bool m_ok{false};
};

std::unexpected<Error> SessionIndex::dbError(const char* what) const {
    return fail(ErrorCode::Database, QStringLiteral("Session index error"), QStringLiteral("%1: %2").arg(QLatin1String(what), QString::fromUtf8(sqlite3_errmsg(m_db))));
}

Status SessionIndex::exec(const char* sql) const {
    return sqlite3_exec(m_db, sql, nullptr, nullptr, nullptr) == SQLITE_OK ? Status{} : Status(dbError("exec"));
}

SessionIndex::~SessionIndex() { sqlite3_close(m_db); }

Result<std::unique_ptr<SessionIndex>> SessionIndex::open(const QString& databaseFile) {
    if (!QDir().mkpath(QFileInfo(databaseFile).absolutePath()))
        return fail(ErrorCode::Io, QStringLiteral("Cannot create directory"), QFileInfo(databaseFile).absolutePath());
    // The index holds conversations: create it private before SQLite does.
    if (!QFileInfo::exists(databaseFile))
        if (const Status status = writeFile(databaseFile, {}, true); !status)
            return std::unexpected(status.error());
    sqlite3* db = nullptr;
    const int rc = sqlite3_open(databaseFile.toUtf8().constData(), &db);
    std::unique_ptr<SessionIndex> index(new SessionIndex(db));
    if (rc != SQLITE_OK)
        return index->dbError("open");
    sqlite3_busy_timeout(db, 10'000);
    if (const Status status = index->exec("PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA foreign_keys=ON;"); !status)
        return std::unexpected(status.error());
    int version = 0;
    {
        Statement statement(db, "PRAGMA user_version");
        if (statement.next())
            version = static_cast<int>(statement.integer(0));
    }
    if (version == kSchemaVersion)
        return index;
    // The index is a cache: another schema version is dropped, then rebuilt from the originals.
    QByteArray sql = "BEGIN IMMEDIATE;";
    for (const char* table : {"search", "messages", "changed", "tools", "turns", "files", "sessions"})
        sql += QByteArray("DROP TABLE IF EXISTS ") + table + ';';
    sql += kSchema;
    sql += "PRAGMA user_version=" + QByteArray::number(kSchemaVersion) + ";COMMIT;";
    if (const Status status = index->exec(sql.constData()); !status) {
        (void)index->exec("ROLLBACK");
        return std::unexpected(status.error());
    }
    return index;
}

Status SessionIndex::removeFile(const QString& file) {
    for (const char* sql : {"DELETE FROM sessions WHERE file = ?", "DELETE FROM files WHERE path = ?"}) {
        Statement statement(m_db, QLatin1String(sql));
        statement.bind(file);
        statement.next();
        if (statement.failed())
            return dbError("delete");
    }
    return {};
}

Status SessionIndex::put(const Session& session, qint64 fileTime, qint64 fileSize) {
    {
        Statement old(m_db, "DELETE FROM sessions WHERE product = ? AND session_id = ?");
        old.bind({session.productId, session.id});
        old.next();
        Statement file(m_db, "INSERT OR REPLACE INTO files(path, mtime, size) VALUES(?,?,?)");
        file.bind({session.file, fileTime, fileSize});
        file.next();
        if (old.failed() || file.failed())
            return dbError("put");
    }
    Statement insert(m_db, "INSERT INTO sessions(session_id, product, parent, file, title, directory, branch, version, models, efforts, started, ended, active, messages) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
    insert.bind({session.id, session.productId, session.parentId, session.file, redactSecrets(session.title), session.directory, session.branch, session.agentVersion,
                 session.models().join(kListSeparator), session.efforts().join(kListSeparator), session.startedAt, session.endedAt, session.activeMs,
                 static_cast<qint64>(std::ranges::count_if(session.messages, [](const SessionMessage& m) { return m.role != u"tool"; }))});
    insert.next();
    if (insert.failed())
        return dbError("insert session");
    const qint64 row = sqlite3_last_insert_rowid(m_db);
    Statement turn(m_db, "INSERT INTO turns VALUES(?,?,?,?,?,?,?,?,?,?)");
    for (const SessionTurn& t : session.turns) {
        turn.bind({row, t.timestamp, t.model, t.effort, t.usage.input, t.usage.output, t.usage.cacheRead, t.usage.cacheWrite, t.usage.reasoning, static_cast<qint64>(t.usage.known)});
        turn.next();
        if (turn.failed()) return dbError("insert turn");
        turn.reset();
    }
    Statement message(m_db, "INSERT INTO messages(session, role, time, body) VALUES(?,?,?,?)");
    for (const SessionMessage& m : session.messages) {
        message.bind({row, m.role, m.timestamp, redactSecrets(m.text)});
        message.next();
        if (message.failed()) return dbError("insert message");
        message.reset();
    }
    Statement tool(m_db, "INSERT INTO tools VALUES(?,?,?)");
    for (auto it = session.tools.cbegin(); it != session.tools.cend(); ++it) {
        tool.bind({row, it.key(), static_cast<qint64>(it.value())});
        tool.next();
        if (tool.failed()) return dbError("insert tool");
        tool.reset();
    }
    Statement changed(m_db, "INSERT INTO changed VALUES(?,?)");
    for (const QString& path : session.files) {
        changed.bind({row, path});
        changed.next();
        if (changed.failed()) return dbError("insert file");
        changed.reset();
    }
    return {};
}

Result<RefreshReport> SessionIndex::refresh(const Catalog& catalog, const QString& home, const TaskContext& task) {
    RefreshReport report;
    QHash<QString, std::pair<qint64, qint64>> known;
    {
        Statement statement(m_db, "SELECT path, mtime, size FROM files");
        while (statement.next())
            known.insert(statement.text(0), {statement.integer(1), statement.integer(2)});
    }
    struct Job { QString productId; std::shared_ptr<ISessionReader> reader; QFileInfo file; };
    std::vector<Job> jobs;
    for (const Product* product : catalog.agents()) {
        const std::shared_ptr<ISessionReader> reader = makeSessionReader(product->sessions.format);
        if (!reader)
            continue;
        for (const QString& path : reader->files(home + u'/' + product->sessions.directory)) {
            const QFileInfo info(path);
            const auto it = known.constFind(path);
            const bool same = it != known.cend() && it->first == info.lastModified().toMSecsSinceEpoch() && it->second == info.size();
            known.remove(path);
            if (same)
                ++report.unchanged;
            else
                jobs.push_back({product->id, reader, info});
        }
    }
    // Most recent first, so that the useful sessions appear early during the first indexing.
    std::ranges::sort(jobs, [](const Job& a, const Job& b) { return a.file.lastModified() > b.file.lastModified(); });
    for (auto it = known.cbegin(); it != known.cend(); ++it) {
        if (const Status status = removeFile(it.key()); !status)
            return std::unexpected(status.error());
        ++report.removed;
    }
    int done = 0;
    for (const Job& job : jobs) {
        const QString path = job.file.filePath();
        const qint64 time = job.file.lastModified().toMSecsSinceEpoch();
        auto sessions = job.reader->read(path, task);
        if (task.isCancelled())
            return fail(ErrorCode::Cancelled, QStringLiteral("Operation cancelled"));
        if (!sessions) {
            report.warnings << sessions.error().describe();
            continue;
        }
        if (const Status status = exec("BEGIN IMMEDIATE"); !status)
            return std::unexpected(status.error());
        Status status = removeFile(path);
        if (status) {
            // Remember unusable files too, otherwise they would be read again every time.
            Statement mark(m_db, "INSERT OR REPLACE INTO files(path, mtime, size) VALUES(?,?,?)");
            mark.bind({path, time, job.file.size()});
            mark.next();
        }
        for (Session& session : *sessions) {
            if (!status)
                break;
            session.productId = job.productId;
            session.file = path;
            status = put(session, time, job.file.size());
        }
        if (!status) {
            (void)exec("ROLLBACK");
            return std::unexpected(status.error());
        }
        if (const Status committed = exec("COMMIT"); !committed)
            return std::unexpected(committed.error());
        ++report.indexed;
        task.advance(done + 1, static_cast<int>(jobs.size()));
        if (++done % 10 == 0 || done == static_cast<int>(jobs.size()))
            task.report(QStringLiteral("%1/%2").arg(done).arg(jobs.size()));
    }
    return report;
}

namespace {

SessionSummary readSummary(const auto& s) {
    SessionSummary r;
    r.rowId = s.integer(0);
    r.id = s.text(1); r.productId = s.text(2); r.parentId = s.text(3); r.file = s.text(4); r.title = s.text(5);
    r.directory = s.text(6); r.branch = s.text(7); r.agentVersion = s.text(8);
    r.models = s.text(9).split(kListSeparator, Qt::SkipEmptyParts);
    r.efforts = s.text(10).split(kListSeparator, Qt::SkipEmptyParts);
    r.startedAt = s.integer(11); r.endedAt = s.integer(12); r.activeMs = s.integer(13);
    r.messageCount = static_cast<int>(s.integer(14));
    r.turnCount = static_cast<int>(s.integer(15));
    r.usage = {s.integer(16), s.integer(17), s.integer(18), s.integer(19), s.integer(20), s.integer(21) != 0};
    return r;
}

} // namespace

Result<std::vector<SessionSummary>> SessionIndex::search(const SessionFilter& filter) const {
    const Where where = sessionWhere(filter);
    Statement statement(m_db, QStringLiteral("SELECT %1 FROM sessions s WHERE %2 ORDER BY s.ended DESC LIMIT %3")
                                  .arg(QLatin1String(kSummaryColumns), where.sql).arg(std::clamp(filter.limit, 1, 100'000)));
    if (!statement.ok())
        return dbError("search");
    statement.bind(where.values);
    std::vector<SessionSummary> result;
    while (statement.next())
        result.push_back(readSummary(statement));
    if (statement.failed())
        return dbError("search");
    if (!filter.text.trimmed().isEmpty()) {
        Statement excerpt(m_db, "SELECT snippet(search, 0, '«', '»', '…', 16) FROM search JOIN messages m ON m.id = search.rowid WHERE search MATCH ? AND m.session = ? ORDER BY rank LIMIT 1");
        for (SessionSummary& summary : result) {
            excerpt.bind({ftsQuery(filter.text), summary.rowId});
            if (excerpt.next())
                summary.excerpt = excerpt.text(0).simplified();
            excerpt.reset();
        }
    }
    return result;
}

Result<SessionSummary> SessionIndex::find(const QString& id) const {
    if (id.isEmpty())
        return fail(ErrorCode::InvalidArgument, QStringLiteral("The session identifier is empty"));
    Statement statement(m_db, QStringLiteral("SELECT %1 FROM sessions s WHERE substr(s.session_id, 1, ?) = ? ORDER BY length(s.session_id) = ? DESC LIMIT 2").arg(QLatin1String(kSummaryColumns)));
    if (!statement.ok())
        return dbError("find");
    statement.bind({static_cast<qint64>(id.size()), id, static_cast<qint64>(id.size())});
    std::vector<SessionSummary> found;
    while (statement.next())
        found.push_back(readSummary(statement));
    if (found.empty())
        return fail(ErrorCode::NotFound, QStringLiteral("No such session"), id);
    if (found.size() > 1 && found.front().id != id)
        return fail(ErrorCode::InvalidArgument, QStringLiteral("Several sessions start with this identifier"), id);
    return found.front();
}

Result<SessionDetails> SessionIndex::details(qint64 rowId) const {
    SessionDetails result;
    Statement head(m_db, QStringLiteral("SELECT %1 FROM sessions s WHERE s.id = ?").arg(QLatin1String(kSummaryColumns)));
    head.bind(rowId);
    if (!head.next())
        return fail(ErrorCode::NotFound, QStringLiteral("No such session"));
    result.summary = readSummary(head);
    Statement messages(m_db, "SELECT role, body, time FROM messages WHERE session = ? ORDER BY id");
    messages.bind(rowId);
    while (messages.next())
        result.messages.push_back({messages.text(0), messages.text(1), messages.integer(2)});
    Statement turns(m_db, "SELECT time, model, effort, input, output, cache_read, cache_write, reasoning, known FROM turns WHERE session = ? ORDER BY time");
    turns.bind(rowId);
    while (turns.next())
        result.turns.push_back({turns.integer(0), turns.text(1), turns.text(2), {turns.integer(3), turns.integer(4), turns.integer(5), turns.integer(6), turns.integer(7), turns.integer(8) != 0}});
    Statement tools(m_db, "SELECT name, count FROM tools WHERE session = ? ORDER BY count DESC, name");
    tools.bind(rowId);
    while (tools.next())
        result.tools.emplace_back(tools.text(0), static_cast<int>(tools.integer(1)));
    Statement files(m_db, "SELECT path FROM changed WHERE session = ? ORDER BY path");
    files.bind(rowId);
    while (files.next())
        result.files << files.text(0);
    Statement children(m_db, QStringLiteral("SELECT %1 FROM sessions s WHERE s.parent = ? AND s.product = ? ORDER BY s.started").arg(QLatin1String(kSummaryColumns)));
    children.bind({result.summary.id, result.summary.productId});
    while (children.next())
        result.subagents.push_back(readSummary(children));
    return result;
}

Result<UsageTotals> SessionIndex::totals(const SessionFilter& filter) const {
    UsageTotals totals;
    const Where turns = turnWhere(filter);
    Statement usage(m_db, "SELECT COUNT(*), COALESCE(SUM(t.input),0), COALESCE(SUM(t.output),0), COALESCE(SUM(t.cache_read),0), COALESCE(SUM(t.cache_write),0), COALESCE(SUM(t.reasoning),0), COALESCE(MAX(t.known),0) FROM turns t JOIN sessions s ON s.id = t.session WHERE " + turns.sql);
    usage.bind(turns.values);
    if (!usage.next())
        return dbError("totals");
    totals.turns = static_cast<int>(usage.integer(0));
    totals.usage = {usage.integer(1), usage.integer(2), usage.integer(3), usage.integer(4), usage.integer(5), usage.integer(6) != 0};
    const Where sessions = sessionWhere(filter);
    Statement count(m_db, "SELECT COUNT(*), COALESCE(SUM(s.messages),0), COALESCE(SUM(s.active),0) FROM sessions s WHERE " + sessions.sql);
    count.bind(sessions.values);
    if (!count.next())
        return dbError("totals");
    totals.sessions = static_cast<int>(count.integer(0));
    totals.messages = static_cast<int>(count.integer(1));
    totals.activeMs = count.integer(2);
    return totals;
}

Result<std::vector<UsageRow>> SessionIndex::usage(UsageGrouping grouping, const SessionFilter& filter) const {
    const char* key = grouping == UsageGrouping::Product     ? "s.product"
                      : grouping == UsageGrouping::Model     ? "t.model"
                      : grouping == UsageGrouping::Directory ? "s.directory"
                      : grouping == UsageGrouping::Effort    ? "t.effort"
                                                             : "date(t.time / 1000, 'unixepoch', 'localtime')";
    const Where where = turnWhere(filter);
    Statement statement(m_db, QStringLiteral("SELECT %1 AS k, COUNT(DISTINCT CASE WHEN s.parent = '' THEN s.id END), COUNT(*), SUM(t.input), SUM(t.output), SUM(t.cache_read), SUM(t.cache_write), SUM(t.reasoning), MAX(t.known), "
                                             "MIN(NULLIF(t.time, 0)), MAX(t.time) FROM turns t JOIN sessions s ON s.id = t.session WHERE %2 GROUP BY k ORDER BY %3")
                                  .arg(QLatin1String(key), where.sql, grouping == UsageGrouping::Day ? QStringLiteral("k") : QStringLiteral("SUM(t.input + t.output + t.cache_read + t.cache_write) DESC")));
    if (!statement.ok())
        return dbError("usage");
    statement.bind(where.values);
    std::vector<UsageRow> rows;
    while (statement.next())
        rows.push_back({statement.text(0), static_cast<int>(statement.integer(1)), static_cast<int>(statement.integer(2)),
                        {statement.integer(3), statement.integer(4), statement.integer(5), statement.integer(6), statement.integer(7), statement.integer(8) != 0},
                        statement.integer(9), statement.integer(10)});
    if (statement.failed())
        return dbError("usage");
    return rows;
}

Result<std::vector<std::pair<QString, int>>> SessionIndex::toolUsage(const SessionFilter& filter) const {
    SessionFilter all = filter;
    all.includeSubagents = true;
    const Where where = sessionWhere(all);
    Statement statement(m_db, "SELECT o.name, SUM(o.count) FROM tools o JOIN sessions s ON s.id = o.session WHERE " + where.sql + " GROUP BY o.name ORDER BY 2 DESC LIMIT 50");
    if (!statement.ok())
        return dbError("tools");
    statement.bind(where.values);
    std::vector<std::pair<QString, int>> rows;
    while (statement.next())
        rows.emplace_back(statement.text(0), static_cast<int>(statement.integer(1)));
    return rows;
}

Result<QStringList> SessionIndex::directories() const {
    Statement statement(m_db, "SELECT directory FROM sessions WHERE directory <> '' GROUP BY directory ORDER BY MAX(ended) DESC");
    QStringList list;
    while (statement.next())
        list << statement.text(0);
    if (statement.failed())
        return dbError("directories");
    return list;
}

namespace {
QString isoTime(qint64 ms) { return ms > 0 ? QDateTime::fromMSecsSinceEpoch(ms, Qt::UTC).toString(Qt::ISODate) : QString(); }
} // namespace

QString sessionToMarkdown(const SessionDetails& d) {
    const SessionSummary& s = d.summary;
    QString text = QStringLiteral("# %1\n\n- Session: `%2`\n- Agent: %3 %4\n- Directory: `%5`\n- Branch: %6\n- From %7 to %8\n- Models: %9\n")
                       .arg(s.title, s.id, s.productId, s.agentVersion, s.directory, s.branch, isoTime(s.startedAt), isoTime(s.endedAt), s.models.join(QStringLiteral(", ")));
    text += QStringLiteral("- Effort: %1\n").arg(s.efforts.isEmpty() ? QStringLiteral("not provided") : s.efforts.join(QStringLiteral(", ")));
    text += s.usage.known ? QStringLiteral("- Tokens: %1 input, %2 output, %3 cache read, %4 cache write\n").arg(s.usage.input).arg(s.usage.output).arg(s.usage.cacheRead).arg(s.usage.cacheWrite)
                          : QStringLiteral("- Tokens: not provided\n");
    for (const SessionMessage& m : d.messages) {
        const QString time = isoTime(m.timestamp);
        if (m.role == u"tool")
            text += QStringLiteral("\n> Tool: `%1`\n").arg(QString(m.text).replace(u'`', u'\'').replace(u'\n', u' ').left(300));
        else
            text += QStringLiteral("\n## %1%2\n\n%3\n").arg(m.role == u"user" ? QStringLiteral("User") : QStringLiteral("Assistant"), time.isEmpty() ? QString() : " - " + time, m.text);
    }
    return redactSecrets(text);
}

QByteArray sessionToJson(const SessionDetails& d) {
    const SessionSummary& s = d.summary;
    const auto usage = [](const TokenUsage& u) -> QJsonValue {
        if (!u.known)
            return QJsonValue::Null;
        return QJsonObject{{"input", u.input}, {"output", u.output}, {"cacheRead", u.cacheRead}, {"cacheWrite", u.cacheWrite}, {"reasoning", u.reasoning}};
    };
    QJsonArray messages;
    for (const SessionMessage& m : d.messages)
        messages.append(QJsonObject{{"role", m.role}, {"time", isoTime(m.timestamp)}, {"text", redactSecrets(m.text)}});
    QJsonArray turns;
    for (const SessionTurn& t : d.turns)
        turns.append(QJsonObject{{"time", isoTime(t.timestamp)}, {"model", t.model}, {"effort", t.effort}, {"usage", usage(t.usage)}});
    QJsonObject tools;
    for (const auto& [name, count] : d.tools)
        tools.insert(name, count);
    return QJsonDocument(QJsonObject{{"id", s.id}, {"agent", s.productId}, {"title", redactSecrets(s.title)}, {"directory", s.directory}, {"branch", s.branch},
                                     {"started", isoTime(s.startedAt)}, {"ended", isoTime(s.endedAt)}, {"activeSeconds", s.activeMs / 1000},
                                     {"models", QJsonArray::fromStringList(s.models)}, {"efforts", QJsonArray::fromStringList(s.efforts)}, {"usage", usage(s.usage)},
                                     {"tools", tools}, {"files", QJsonArray::fromStringList(d.files)}, {"turns", turns}, {"messages", messages}}).toJson();
}

QString summariesToCsv(const std::vector<SessionSummary>& sessions) {
    QString csv = QStringLiteral("id,agent,title,directory,branch,started,ended,active_seconds,models,efforts,messages,input,output,cache_read,cache_write,reasoning\n");
    for (const SessionSummary& s : sessions) {
        QStringList row;
        for (const QString& text : {s.id, s.productId, s.title, s.directory, s.branch, isoTime(s.startedAt), isoTime(s.endedAt), QString::number(s.activeMs / 1000), s.models.join(u' '), s.efforts.join(u' '), QString::number(s.messageCount)})
            row << csvField(text);
        for (const qint64 value : {s.usage.input, s.usage.output, s.usage.cacheRead, s.usage.cacheWrite, s.usage.reasoning})
            row << (s.usage.known ? QString::number(value) : QString());
        csv += row.join(u',') + u'\n';
    }
    return csv;
}

} // namespace aam
