// SPDX-License-Identifier: MIT
#include "sessions/SessionReader.h"

#include "core/FileUtil.h"

#include <QDir>
#include <QDirIterator>
#include <QJsonDocument>
#include <algorithm>
#include <functional>
#include <sqlite3.h>

namespace aam {

void Session::touch(qint64 timestamp) {
    constexpr qint64 kPause = 5 * 60 * 1000;
    if (timestamp <= 0)
        return;
    if (endedAt > 0 && timestamp > endedAt && timestamp - endedAt < kPause)
        activeMs += timestamp - endedAt;
    startedAt = startedAt == 0 ? timestamp : std::min(startedAt, timestamp);
    endedAt = std::max(endedAt, timestamp);
}

TokenUsage Session::usage() const {
    TokenUsage total;
    for (const SessionTurn& turn : turns)
        total += turn.usage;
    return total;
}

QStringList Session::models() const {
    QStringList list;
    for (const SessionTurn& turn : turns)
        if (!turn.model.isEmpty() && !list.contains(turn.model))
            list << turn.model;
    return list;
}

QStringList Session::efforts() const {
    QStringList list;
    for (const SessionTurn& turn : turns)
        if (!turn.effort.isEmpty() && !list.contains(turn.effort))
            list << turn.effort;
    return list;
}

namespace {

constexpr qsizetype kMaxText = 40'000;

qint64 parseTime(const QJsonValue& value) {
    if (value.isDouble())
        return static_cast<qint64>(value.toDouble());
    const QDateTime time = QDateTime::fromString(value.toString(), Qt::ISODateWithMs);
    return time.isValid() ? time.toMSecsSinceEpoch() : 0;
}

qint64 number(const QJsonObject& o, const char* key) { return static_cast<qint64>(o.value(QLatin1String(key)).toDouble()); }

/// Joins the text of a content value: a string, or an array of blocks with a `text` member.
QString textOf(const QJsonValue& content) {
    if (content.isString())
        return content.toString();
    QStringList parts;
    for (const QJsonValue& block : content.toArray())
        if (const QString text = block.isString() ? block.toString() : block.toObject().value("text").toString(); !text.isEmpty())
            parts << text;
    return parts.join(u'\n');
}

void addMessage(Session& session, const QString& role, const QString& text, qint64 timestamp) {
    if (const QString trimmed = text.trimmed(); !trimmed.isEmpty())
        session.messages.push_back({role, trimmed.left(kMaxText), timestamp});
}

/// Short, searchable trace of a tool call.
void addTool(Session& session, const QString& name, const QJsonObject& input, qint64 timestamp) {
    if (name.isEmpty())
        return;
    ++session.tools[name];
    QString target;
    for (const char* key : {"command", "file_path", "path", "pattern", "query", "url", "description"})
        if (const QString value = input.value(QLatin1String(key)).toString(); !value.isEmpty()) {
            target = value;
            break;
        }
    addMessage(session, QStringLiteral("tool"), name + (target.isEmpty() ? QString() : ": " + target.left(2000)), timestamp);
    static const QStringList writers = {"Edit", "Write", "MultiEdit", "NotebookEdit", "edit", "create", "write_file", "replace", "edit_file"};
    if (writers.contains(name))
        for (const char* key : {"file_path", "path", "notebook_path"})
            if (const QString file = input.value(QLatin1String(key)).toString(); !file.isEmpty())
                session.files.insert(file);
}

QString fallbackTitle(const Session& session) {
    for (const SessionMessage& message : session.messages)
        if (message.role == u"user" && !message.text.startsWith(u'<'))
            return message.text.simplified().left(120);
    return {};
}

/// Streams the JSON objects of a JSON Lines file. The last line may be incomplete while the agent runs.
Status forEachLine(const QString& path, const TaskContext& task, const std::function<void(const QJsonObject&)>& visit) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fail(ErrorCode::Io, QStringLiteral("Cannot read file"), path);
    while (!file.atEnd()) {
        if (task.isCancelled())
            return fail(ErrorCode::Cancelled, QStringLiteral("Operation cancelled"));
        const QByteArray line = file.readLine();
        if (const QJsonDocument document = QJsonDocument::fromJson(line); document.isObject())
            visit(document.object());
    }
    return {};
}

QStringList findFiles(const QString& root, const QStringList& patterns) {
    QStringList result;
    QDirIterator it(root, patterns, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext())
        result << it.next();
    return result;
}

Result<std::vector<Session>> finish(Session session, const Status& status) {
    if (!status)
        return std::unexpected(status.error());
    if (session.id.isEmpty() || (session.messages.empty() && session.turns.empty()))
        return std::vector<Session>{};
    if (session.title.isEmpty())
        session.title = fallbackTitle(session);
    std::vector<Session> sessions;
    sessions.push_back(std::move(session));
    return sessions;
}

class ClaudeReader final : public ISessionReader {
public:
    QStringList files(const QString& root) const override {
        QStringList result;
        for (const QString& file : findFiles(root, {"*.jsonl"}))
            // <project>/<session>.jsonl and <project>/<session>/subagents/**; other journals are not sessions.
            if (const QString relative = QDir(root).relativeFilePath(file); relative.count(u'/') == 1 || relative.contains(QStringLiteral("/subagents/")))
                result << file;
        return result;
    }

    Result<std::vector<Session>> read(const QString& file, const TaskContext& task) const override {
        Session session;
        const bool child = file.contains(QStringLiteral("/subagents/"));
        if (child)
            session.id = QFileInfo(file).completeBaseName();
        // The usage of a message is repeated on each of its lines: the last one wins.
        QHash<QString, std::size_t> turnOfMessage;
        const Status status = forEachLine(file, task, [&](const QJsonObject& o) {
            const QString type = o.value("type").toString();
            const QString id = o.value("sessionId").toString();
            if (child) {
                if (session.parentId.isEmpty())
                    session.parentId = id;
            } else if (session.id.isEmpty()) {
                session.id = id;
            }
            if (type == u"ai-title" || type == u"custom-title") {
                const QString title = o.value(type == u"ai-title" ? QStringLiteral("aiTitle") : QStringLiteral("customTitle")).toString();
                if (!title.isEmpty())
                    session.title = title;
                return;
            }
            if (type == u"summary" && session.title.isEmpty())
                session.title = o.value("summary").toString();
            if (type != u"user" && type != u"assistant")
                return;
            const qint64 time = parseTime(o.value("timestamp"));
            session.touch(time);
            if (session.directory.isEmpty()) session.directory = o.value("cwd").toString();
            if (const QString branch = o.value("gitBranch").toString(); !branch.isEmpty()) session.branch = branch;
            if (const QString version = o.value("version").toString(); !version.isEmpty()) session.agentVersion = version;
            const QJsonObject message = o.value("message").toObject();
            if (type == u"user") {
                if (!o.value("isMeta").toBool())
                    addMessage(session, type, textOf(message.value("content")), time);
                return;
            }
            addMessage(session, type, textOf(message.value("content")), time);
            for (const QJsonValue& value : message.value("content").toArray())
                if (const QJsonObject block = value.toObject(); block.value("type").toString() == u"tool_use")
                    addTool(session, block.value("name").toString(), block.value("input").toObject(), time);
            const QJsonObject u = message.value("usage").toObject();
            const QString model = message.value("model").toString();
            if (u.isEmpty() || model == u"<synthetic>")
                return;
            SessionTurn turn{time, model, o.value("effort").toString(), {}};
            turn.usage = {number(u, "input_tokens"), number(u, "output_tokens"), number(u, "cache_read_input_tokens"),
                          number(u, "cache_creation_input_tokens"), number(u.value("output_tokens_details").toObject(), "thinking_tokens"), true};
            const QString messageId = message.value("id").toString();
            if (const auto it = turnOfMessage.constFind(messageId); !messageId.isEmpty() && it != turnOfMessage.cend()) {
                turn.timestamp = session.turns[*it].timestamp;
                session.turns[*it] = turn;
            } else {
                turnOfMessage.insert(messageId, session.turns.size());
                session.turns.push_back(turn);
            }
        });
        return finish(std::move(session), status);
    }
};

class CodexReader final : public ISessionReader {
public:
    QStringList files(const QString& root) const override { return findFiles(root, {"rollout-*.jsonl"}); }

    Result<std::vector<Session>> read(const QString& file, const TaskContext& task) const override {
        Session session;
        QString model;
        QString effort;
        TokenUsage previous; // total_token_usage is cumulative: turns are its increments.
        const Status status = forEachLine(file, task, [&](const QJsonObject& o) {
            const QString type = o.value("type").toString();
            const QJsonObject p = o.value("payload").toObject();
            const qint64 time = parseTime(o.value("timestamp"));
            session.touch(time);
            if (type == u"session_meta" && session.id.isEmpty()) {
                session.id = p.value("id").toString();
                if (const QString root = p.value("session_id").toString(); !root.isEmpty() && root != session.id)
                    session.parentId = root;
                session.directory = p.value("cwd").toString();
                session.branch = p.value("git").toObject().value("branch").toString();
                session.agentVersion = p.value("cli_version").toString();
            } else if (type == u"turn_context") {
                model = p.value("model").toString(model);
                effort = p.value("effort").toString(effort);
            } else if (type == u"event_msg") {
                const QString kind = p.value("type").toString();
                if (kind == u"user_message")
                    addMessage(session, QStringLiteral("user"), p.value("message").toString(), time);
                else if (kind == u"agent_message")
                    addMessage(session, QStringLiteral("assistant"), p.value("message").toString(), time);
                else if (kind == u"token_count") {
                    const QJsonObject t = p.value("info").toObject().value("total_token_usage").toObject();
                    if (t.isEmpty())
                        return;
                    const qint64 cached = number(t, "cached_input_tokens");
                    const TokenUsage now{number(t, "input_tokens") - cached, number(t, "output_tokens"), cached, 0, number(t, "reasoning_output_tokens"), true};
                    if (now.total() == previous.total())
                        return;
                    // A smaller total means that the counter restarted.
                    const TokenUsage base = now.total() < previous.total() ? TokenUsage{} : previous;
                    session.turns.push_back({time, model, effort, {now.input - base.input, now.output - base.output, now.cacheRead - base.cacheRead, 0, now.reasoning - base.reasoning, true}});
                    previous = now;
                }
            } else if (type == u"response_item" && p.value("type").toString().endsWith(QStringLiteral("_call"))) {
                const QJsonObject arguments = QJsonDocument::fromJson(p.value("arguments").toString().toUtf8()).object();
                addTool(session, p.value("name").toString(p.value("type").toString()), arguments, time);
            }
        });
        return finish(std::move(session), status);
    }
};

class GeminiReader final : public ISessionReader {
public:
    QStringList files(const QString& root) const override {
        QStringList result;
        for (const QString& file : findFiles(root, {"session-*.jsonl", "session-*.json"}))
            if (file.contains(QStringLiteral("/chats/")))
                result << file;
        return result;
    }

    Result<std::vector<Session>> read(const QString& file, const TaskContext& task) const override {
        Session session;
        QHash<QString, QJsonObject> byId; // A later record with the same id replaces the earlier one.
        QStringList order;
        const auto take = [&](const QJsonObject& o) {
            if (const QString id = o.value("sessionId").toString(); !id.isEmpty() && session.id.isEmpty()) {
                session.id = id;
                session.touch(parseTime(o.value("startTime")));
            }
            if (o.contains("$rewindTo")) {
                const qsizetype index = order.indexOf(o.value("$rewindTo").toString());
                if (index >= 0)
                    order = order.mid(0, index);
                return;
            }
            if (const QString id = o.value("id").toString(); !id.isEmpty() && o.contains("type")) {
                if (!order.contains(id))
                    order << id;
                byId.insert(id, o);
            }
        };
        Status status;
        if (file.endsWith(QStringLiteral(".json"))) {
            const auto root = readJsonObject(file);
            if (!root)
                return std::unexpected(root.error());
            take(*root);
            for (const QJsonValue& message : root->value("messages").toArray())
                take(message.toObject());
        } else {
            status = forEachLine(file, task, take);
        }
        for (const QString& id : order) {
            const QJsonObject o = byId.value(id);
            const QString type = o.value("type").toString();
            const qint64 time = parseTime(o.value("timestamp"));
            if (type != u"user" && type != u"gemini")
                continue;
            session.touch(time);
            addMessage(session, type == u"user" ? type : QStringLiteral("assistant"), textOf(o.value("content")), time);
            for (const QJsonValue& call : o.value("toolCalls").toArray())
                addTool(session, call.toObject().value("name").toString(), call.toObject().value("args").toObject(), time);
            const QJsonObject t = o.value("tokens").toObject();
            if (t.isEmpty())
                continue;
            const qint64 cached = number(t, "cached");
            const qint64 thoughts = number(t, "thoughts");
            session.turns.push_back({time, o.value("model").toString(), {}, {number(t, "input") + number(t, "tool") - cached, number(t, "output") + thoughts, cached, 0, thoughts, true}});
        }
        // The project directory is only known through a side file of the project.
        const QString projectRoot = QFileInfo(file).absolutePath() + "/../.project_root";
        if (const auto root = readFile(projectRoot, 4096))
            session.directory = QString::fromUtf8(*root).trimmed();
        return finish(std::move(session), status);
    }
};

class QwenReader final : public ISessionReader {
public:
    QStringList files(const QString& root) const override {
        QStringList result;
        for (const QString& file : findFiles(root, {"*.jsonl"}))
            if (file.contains(QStringLiteral("/chats/")))
                result << file;
        return result;
    }

    Result<std::vector<Session>> read(const QString& file, const TaskContext& task) const override {
        Session session;
        const Status status = forEachLine(file, task, [&](const QJsonObject& o) {
            const QString type = o.value("type").toString();
            const qint64 time = parseTime(o.value("timestamp"));
            if (session.id.isEmpty()) session.id = o.value("sessionId").toString();
            if (session.directory.isEmpty()) session.directory = o.value("cwd").toString();
            if (const QString branch = o.value("gitBranch").toString(); !branch.isEmpty()) session.branch = branch;
            if (const QString version = o.value("version").toString(); !version.isEmpty()) session.agentVersion = version;
            session.touch(time);
            if (type != u"user" && type != u"assistant")
                return;
            const QJsonArray parts = o.value("message").toObject().value("parts").toArray();
            addMessage(session, type, textOf(parts), time);
            for (const QJsonValue& part : parts)
                if (const QJsonObject call = part.toObject().value("functionCall").toObject(); !call.isEmpty())
                    addTool(session, call.value("name").toString(), call.value("args").toObject(), time);
            const QJsonObject u = o.value("usageMetadata").toObject();
            if (u.isEmpty())
                return;
            const qint64 cached = number(u, "cachedContentTokenCount");
            const qint64 prompt = number(u, "promptTokenCount");
            // The total also covers the reasoning tokens.
            const qint64 output = std::max(number(u, "totalTokenCount") - prompt, number(u, "candidatesTokenCount"));
            session.turns.push_back({time, o.value("model").toString(), {}, {prompt - cached, output, cached, 0, number(u, "thoughtsTokenCount"), true}});
        });
        return finish(std::move(session), status);
    }
};

class CopilotReader final : public ISessionReader {
public:
    QStringList files(const QString& root) const override { return findFiles(root, {"events.jsonl"}); }

    Result<std::vector<Session>> read(const QString& file, const TaskContext& task) const override {
        Session session;
        session.id = QFileInfo(file).absoluteDir().dirName();
        QString effort;
        const Status status = forEachLine(file, task, [&](const QJsonObject& o) {
            const QString type = o.value("type").toString();
            const QJsonObject d = o.value("data").toObject();
            const qint64 time = parseTime(o.value("timestamp"));
            session.touch(time);
            if (type == u"session.start" || type == u"session.resume") {
                const QJsonObject context = d.value("context").toObject();
                if (session.directory.isEmpty()) session.directory = context.value("cwd").toString();
                if (const QString branch = context.value("branch").toString(); !branch.isEmpty()) session.branch = branch;
                effort = d.value("reasoningEffort").toString(effort);
            } else if (type == u"user.message") {
                addMessage(session, QStringLiteral("user"), d.value("content").toString(), time);
            } else if (type == u"assistant.message") {
                addMessage(session, QStringLiteral("assistant"), d.value("content").toString(), time);
            } else if (type == u"tool.execution_start") {
                addTool(session, d.value("toolName").toString(), d.value("arguments").toObject(), time);
            } else if (type == u"session.shutdown") {
                // Usage is only written when the session closes, as totals per model.
                const QJsonObject metrics = d.value("modelMetrics").toObject();
                for (auto it = metrics.begin(); it != metrics.end(); ++it) {
                    const QJsonObject u = it.value().toObject().value("usage").toObject();
                    session.turns.push_back({time, it.key(), effort, {number(u, "inputTokens"), number(u, "outputTokens"), number(u, "cacheReadTokens"), number(u, "cacheWriteTokens"), 0, true}});
                }
            }
        });
        return finish(std::move(session), status);
    }
};

class VibeReader final : public ISessionReader {
public:
    QStringList files(const QString& root) const override { return findFiles(root, {"meta.json"}); }

    Result<std::vector<Session>> read(const QString& file, const TaskContext& task) const override {
        const auto meta = readJsonObject(file);
        if (!meta)
            return std::unexpected(meta.error());
        Session session;
        session.id = meta->value("session_id").toString();
        session.title = meta->value("title").toString();
        session.directory = meta->value("environment").toObject().value("working_directory").toString();
        session.branch = meta->value("git_branch").toString();
        session.touch(parseTime(meta->value("start_time")));
        session.touch(parseTime(meta->value("end_time")));
        const QJsonObject config = meta->value("config").toObject();
        const QJsonObject u = meta->value("token_usage").toObject();
        if (!u.isEmpty()) {
            const qint64 cached = number(u, "cached_input_tokens");
            session.turns.push_back({session.endedAt, config.value("model_name").toString(config.value("active_model").toString()), {},
                                     {number(u, "input_tokens") - cached, number(u, "output_tokens"), cached, 0, 0, true}});
        }
        // Version 2 stored the conversation next to the metadata; version 3 uses a private journal.
        const QString messages = QFileInfo(file).absolutePath() + "/messages.jsonl";
        Status status;
        if (QFileInfo::exists(messages))
            status = forEachLine(messages, task, [&](const QJsonObject& o) {
                if (const QString role = o.value("role").toString(); role == u"user" || role == u"assistant")
                    addMessage(session, role, textOf(o.value("content")), 0);
            });
        return finish(std::move(session), status);
    }
};

/// OpenCode keeps every session in one SQLite database, opened read-only.
class OpenCodeReader final : public ISessionReader {
public:
    QStringList files(const QString& root) const override {
        const QString file = root + "/opencode.db";
        return QFileInfo::exists(file) ? QStringList{file} : QStringList{};
    }

    Result<std::vector<Session>> read(const QString& file, const TaskContext& task) const override {
        sqlite3* raw = nullptr;
        const int rc = sqlite3_open_v2(file.toUtf8().constData(), &raw, SQLITE_OPEN_READONLY, nullptr);
        const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, &sqlite3_close);
        if (rc != SQLITE_OK)
            return fail(ErrorCode::Database, QStringLiteral("Cannot open the OpenCode database"), file);
        sqlite3_busy_timeout(raw, 3000);
        std::vector<Session> sessions;
        const auto query = [&](const char* sql, const QString& argument, const std::function<void(sqlite3_stmt*)>& row) {
            sqlite3_stmt* statement = nullptr;
            if (sqlite3_prepare_v2(raw, sql, -1, &statement, nullptr) != SQLITE_OK)
                return false; // Another schema version.
            const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> guard(statement, &sqlite3_finalize);
            const QByteArray bytes = argument.toUtf8();
            if (!argument.isEmpty())
                sqlite3_bind_text(statement, 1, bytes.constData(), -1, SQLITE_TRANSIENT);
            while (!task.isCancelled() && sqlite3_step(statement) == SQLITE_ROW)
                row(statement);
            return true;
        };
        const auto text = [](sqlite3_stmt* s, int c) { return QString::fromUtf8(reinterpret_cast<const char*>(sqlite3_column_text(s, c))); };
        const bool ok = query("SELECT id, parent_id, directory, title, model, tokens_input, tokens_output, tokens_reasoning, "
                              "tokens_cache_read, tokens_cache_write, time_created, time_updated FROM session_v2", {}, [&](sqlite3_stmt* s) {
            Session session;
            session.id = text(s, 0);
            session.parentId = text(s, 1);
            session.directory = text(s, 2);
            session.title = text(s, 3);
            const QJsonObject model = QJsonDocument::fromJson(text(s, 4).toUtf8()).object();
            session.touch(sqlite3_column_int64(s, 10));
            session.touch(sqlite3_column_int64(s, 11));
            const qint64 reasoning = sqlite3_column_int64(s, 7);
            session.turns.push_back({session.endedAt, model.value("id").toString(), model.value("variant").toString(),
                                     {sqlite3_column_int64(s, 5), sqlite3_column_int64(s, 6) + reasoning, sqlite3_column_int64(s, 8), sqlite3_column_int64(s, 9), reasoning, true}});
            sessions.push_back(std::move(session));
        });
        if (!ok)
            return fail(ErrorCode::Unsupported, QStringLiteral("Unknown OpenCode database schema"), file);
        for (Session& session : sessions)
            query("SELECT type, data, time_created FROM session_message WHERE session_id = ?1 ORDER BY seq", session.id, [&](sqlite3_stmt* s) {
                const QString type = text(s, 0);
                const QJsonObject data = QJsonDocument::fromJson(text(s, 1).toUtf8()).object();
                if (type == u"user" || type == u"assistant")
                    addMessage(session, type, textOf(data.contains("content") ? data.value("content") : data.value("text")), sqlite3_column_int64(s, 2));
            });
        if (task.isCancelled())
            return fail(ErrorCode::Cancelled, QStringLiteral("Operation cancelled"));
        return sessions;
    }
};

} // namespace

std::unique_ptr<ISessionReader> makeSessionReader(const QString& format) {
    if (format == u"claude") return std::make_unique<ClaudeReader>();
    if (format == u"codex") return std::make_unique<CodexReader>();
    if (format == u"gemini") return std::make_unique<GeminiReader>();
    if (format == u"qwen") return std::make_unique<QwenReader>();
    if (format == u"copilot") return std::make_unique<CopilotReader>();
    if (format == u"vibe") return std::make_unique<VibeReader>();
    if (format == u"opencode") return std::make_unique<OpenCodeReader>();
    return nullptr;
}

} // namespace aam
