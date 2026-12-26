// SPDX-License-Identifier: MIT
#include "TestSupport.h"
#include "backup/BackupManager.h"
#include "discovery/ChangeWatcher.h"
#include "discovery/Discovery.h"
#include "sessions/ResumeService.h"
#include "sessions/SessionReader.h"
#include "sessions/SessionSearch.h"
#include "sessions/WorkFiles.h"

#include <algorithm>
#include <archive.h>
#include <archive_entry.h>
#include <QRegularExpression>
#include <QJsonDocument>
#include <sqlite3.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

using namespace aam;
using namespace aam::test;

namespace {

const QByteArray kClaude = R"({"type":"user","sessionId":"aaaa-1111","timestamp":"2026-01-01T10:00:00.000Z","cwd":"/home/old/project","gitBranch":"main","version":"2.1.0","message":{"role":"user","content":"Fix the parser"}}
{"type":"assistant","sessionId":"aaaa-1111","timestamp":"2026-01-01T10:01:00.000Z","cwd":"/home/old/project","effort":"high","message":{"id":"m1","model":"opus","content":[{"type":"text","text":"Working on it"}],"usage":{"input_tokens":10,"output_tokens":5,"cache_read_input_tokens":100,"cache_creation_input_tokens":20}}}
{"type":"assistant","sessionId":"aaaa-1111","timestamp":"2026-01-01T10:01:01.000Z","cwd":"/home/old/project","effort":"high","message":{"id":"m1","model":"opus","content":[{"type":"tool_use","name":"Edit","input":{"file_path":"/home/old/project/a.cpp"}}],"usage":{"input_tokens":10,"output_tokens":50,"cache_read_input_tokens":100,"cache_creation_input_tokens":20,"output_tokens_details":{"thinking_tokens":7}}}}
{"type":"assistant","sessionId":"aaaa-1111","timestamp":"2026-01-02T10:01:00.000Z","effort":"low","message":{"id":"m2","model":"sonnet","content":[{"type":"text","text":"Terminé avec succès"}],"usage":{"input_tokens":1,"output_tokens":2}}}
{"type":"ai-title","sessionId":"aaaa-1111","aiTitle":"Parser fix"}
{"type":"assistant","truncated)";

Session readOne(const QString& format, const QString& file) {
    const auto sessions = makeSessionReader(format)->read(file, {});
    EXPECT_TRUE(sessions.has_value());
    EXPECT_EQ(sessions->size(), 1u);
    return sessions->empty() ? Session{} : sessions->front();
}

} // namespace

class SessionTest : public HomeTest {
protected:
    void SetUp() override {
        HomeTest::SetUp();
        put(".claude/projects/-home-old-project/aaaa-1111.jsonl", kClaude);
        put(".claude/projects/-home-old-project/aaaa-1111/subagents/agent-x.jsonl", R"({"type":"assistant","sessionId":"aaaa-1111","timestamp":"2026-01-01T10:02:00.000Z","message":{"id":"s1","model":"haiku","content":"sub","usage":{"input_tokens":1000,"output_tokens":1}}})");
        put(".codex/sessions/2026/01/03/rollout-2026-01-03T00-00-00-bbbb.jsonl", R"({"timestamp":"2026-01-03T00:00:00.000Z","type":"session_meta","payload":{"id":"bbbb-2222","cwd":"/work","cli_version":"0.180.0","git":{"branch":"dev"}}}
{"timestamp":"2026-01-03T00:00:01.000Z","type":"turn_context","payload":{"model":"gpt","effort":"high"}}
{"timestamp":"2026-01-03T00:00:02.000Z","type":"event_msg","payload":{"type":"user_message","message":"Write docs"}}
{"timestamp":"2026-01-03T00:00:03.000Z","type":"event_msg","payload":{"type":"token_count","info":{"total_token_usage":{"input_tokens":100,"cached_input_tokens":40,"output_tokens":10,"total_tokens":110}}}}
{"timestamp":"2026-01-03T00:00:03.500Z","type":"event_msg","payload":{"type":"token_count","info":{"total_token_usage":{"input_tokens":100,"cached_input_tokens":40,"output_tokens":10,"total_tokens":110}}}}
{"timestamp":"2026-01-03T00:00:04.000Z","type":"event_msg","payload":{"type":"token_count","info":{"total_token_usage":{"input_tokens":300,"cached_input_tokens":140,"output_tokens":30,"total_tokens":330}}}})");
        auto opened = SessionIndex::open(paths.sessionIndexFile());
        ASSERT_OK(opened);
        index = std::move(*opened);
    }
    std::unique_ptr<SessionIndex> index;
};

TEST_F(SessionTest, ClaudeUsageIsCountedOncePerMessage) {
    const Session session = readOne("claude", home(".claude/projects/-home-old-project/aaaa-1111.jsonl"));
    EXPECT_EQ(session.id, QString("aaaa-1111"));
    EXPECT_EQ(session.title, QString("Parser fix"));
    EXPECT_EQ(session.turns.size(), 2u);
    EXPECT_EQ(session.usage().output, 52);
    EXPECT_EQ(session.usage().cacheRead, 100);
    EXPECT_EQ(session.usage().reasoning, 7);
    EXPECT_EQ(session.efforts(), (QStringList{"high", "low"}));
    EXPECT_EQ(session.activeMs, 61'000); // The one-day pause is excluded.
    EXPECT_TRUE(session.files.contains("/home/old/project/a.cpp"));
    EXPECT_EQ(session.tools.value("Edit"), 1);
}

TEST_F(SessionTest, CodexTotalsAreCumulative) {
    const Session session = readOne("codex", home(".codex/sessions/2026/01/03/rollout-2026-01-03T00-00-00-bbbb.jsonl"));
    EXPECT_EQ(session.turns.size(), 2u);
    EXPECT_EQ(session.usage().input, 160);
    EXPECT_EQ(session.usage().cacheRead, 140);
    EXPECT_EQ(session.usage().output, 30);
    EXPECT_EQ(session.title, QString("Write docs"));
    EXPECT_EQ(session.branch, QString("dev"));
}

TEST_F(SessionTest, OtherFormats) {
    put("g/chats/session-1.jsonl", R"({"sessionId":"g1","startTime":"2026-01-01T00:00:00Z"}
{"id":"1","timestamp":"2026-01-01T00:00:01Z","type":"user","content":"Hello"}
{"id":"2","timestamp":"2026-01-01T00:00:02Z","type":"gemini","content":"partial","model":"pro","tokens":{"input":1,"output":1}}
{"id":"2","timestamp":"2026-01-01T00:00:03Z","type":"gemini","content":"Done","model":"pro","tokens":{"input":10,"output":5,"cached":4,"thoughts":2,"total":17}})");
    const Session gemini = readOne("gemini", home("g/chats/session-1.jsonl"));
    EXPECT_EQ(gemini.usage().total(), 17);
    EXPECT_EQ(gemini.messages.back().text, QString("Done"));

    put("q/chats/q1.jsonl", R"({"sessionId":"q1","timestamp":"2026-01-01T00:00:00Z","type":"user","cwd":"/p","message":{"parts":[{"text":"Hi"}]}}
{"sessionId":"q1","timestamp":"2026-01-01T00:00:01Z","type":"assistant","model":"qwen","message":{"parts":[{"text":"Yo"},{"functionCall":{"name":"edit","args":{"file_path":"/p/x"}}}]},"usageMetadata":{"promptTokenCount":10,"candidatesTokenCount":5,"totalTokenCount":15}})");
    const Session qwen = readOne("qwen", home("q/chats/q1.jsonl"));
    EXPECT_EQ(qwen.usage().total(), 15);
    EXPECT_TRUE(qwen.files.contains("/p/x"));

    put("c/cop-1/events.jsonl", R"({"type":"session.start","timestamp":"2026-01-01T00:00:00Z","data":{"reasoningEffort":"high","context":{"cwd":"/p","branch":"b"}}}
{"type":"user.message","timestamp":"2026-01-01T00:00:01Z","data":{"content":"Hi"}}
{"type":"session.shutdown","timestamp":"2026-01-01T00:00:02Z","data":{"modelMetrics":{"gpt":{"usage":{"inputTokens":3,"outputTokens":4}}}}})");
    const Session copilot = readOne("copilot", home("c/cop-1/events.jsonl"));
    EXPECT_EQ(copilot.id, QString("cop-1"));
    EXPECT_EQ(copilot.efforts(), QStringList{"high"});
    EXPECT_EQ(copilot.usage().total(), 7);

    put("v/meta.json", R"({"session_id":"v1","title":"T","start_time":"2026-01-01T00:00:00Z","end_time":"2026-01-01T00:01:00Z","environment":{"working_directory":"/p"},"config":{"active_model":"m"},"token_usage":{"input_tokens":9,"output_tokens":1,"cached_input_tokens":4}})");
    const Session vibe = readOne("vibe", home("v/meta.json"));
    EXPECT_EQ(vibe.usage().input, 5);
    EXPECT_EQ(vibe.directory, QString("/p"));
    EXPECT_EQ(makeSessionReader("unknown"), nullptr);
}

TEST_F(SessionTest, OpenCodeDatabase) {
    QDir().mkpath(home("oc"));
    sqlite3* db = nullptr;
    ASSERT_EQ(sqlite3_open(home("oc/opencode.db").toUtf8().constData(), &db), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(db, R"(CREATE TABLE session_v2(id, parent_id, directory, title, model, tokens_input, tokens_output, tokens_reasoning, tokens_cache_read, tokens_cache_write, time_created, time_updated);
        CREATE TABLE session_message(id, session_id, type, seq, data, time_created);
        INSERT INTO session_v2 VALUES('ses_1', NULL, '/p', 'Title', '{"id":"m","variant":"high"}', 1, 2, 3, 4, 5, 1767225600000, 1767225660000);
        INSERT INTO session_message VALUES('a','ses_1','user',1,'{"text":"Hi"}',1767225600000);)", nullptr, nullptr, nullptr), SQLITE_OK);
    sqlite3_close(db);
    const auto reader = makeSessionReader("opencode");
    const Session session = readOne("opencode", reader->files(home("oc")).value(0));
    EXPECT_EQ(session.usage().total(), 15);
    EXPECT_EQ(session.efforts(), QStringList{"high"});
    EXPECT_EQ(session.messages.front().text, QString("Hi"));
}

TEST_F(SessionTest, RefreshIsIncremental) {
    auto report = index->refresh(catalog, home(), {});
    ASSERT_OK(report);
    EXPECT_EQ(report->indexed, 3);
    report = index->refresh(catalog, home(), {});
    EXPECT_EQ(report->indexed, 0);
    EXPECT_EQ(report->unchanged, 3);
    QFile::remove(home(".codex/sessions/2026/01/03/rollout-2026-01-03T00-00-00-bbbb.jsonl"));
    report = index->refresh(catalog, home(), {});
    EXPECT_EQ(report->removed, 1);
    EXPECT_ERROR(index->find("bbbb"), ErrorCode::NotFound);
    EXPECT_FALSE(QFileInfo(paths.sessionIndexFile()).permissions() & QFile::ReadGroup);
}

TEST_F(SessionTest, SearchFiltersAndFullText) {
    ASSERT_OK(index->refresh(catalog, home(), {}));
    const auto ids = [&](const SessionFilter& filter) {
        QStringList list;
        const auto found = index->search(filter);
        EXPECT_TRUE(found.has_value()) << (found ? "" : found.error().describe().toStdString());
        for (const SessionSummary& s : found.value_or(std::vector<SessionSummary>{})) list << s.id;
        return list;
    };
    EXPECT_EQ(ids({}), (QStringList{"bbbb-2222", "aaaa-1111"}));
    SessionFilter filter;
    filter.text = "termine succ"; // Accents are ignored, words are prefixes.
    EXPECT_EQ(ids(filter), QStringList{"aaaa-1111"});
    EXPECT_TRUE(index->search(filter)->front().excerpt.contains("«"));
    for (const char* hostile : {"\"", "AND OR NOT", "a* NEAR(", "'; DROP TABLE sessions; --", "body:x"}) {
        filter.text = hostile;
        ids(filter);
    }
    filter = {};
    filter.effort = "low";
    EXPECT_EQ(ids(filter), QStringList{"aaaa-1111"});
    filter = {};
    filter.directory = "/home/old";
    EXPECT_EQ(ids(filter), QStringList{"aaaa-1111"});
    filter.directory = "/home/ol";
    EXPECT_TRUE(ids(filter).isEmpty());
    filter = {};
    filter.from = QDateTime::fromString("2026-01-03T00:00:00Z", Qt::ISODate).toMSecsSinceEpoch();
    EXPECT_EQ(ids(filter), QStringList{"bbbb-2222"});
    filter = {};
    filter.to = QDateTime::fromString("2026-01-02T00:00:00Z", Qt::ISODate).toMSecsSinceEpoch();
    EXPECT_EQ(ids(filter), QStringList{"aaaa-1111"});
}

TEST(SessionSearch, PositionsReferToTheOriginalText) {
    const QString decomposed = QStringLiteral("un re\u0301sume\u0301 ici");
    const std::vector<SessionMessage> messages = {{"user", QStringLiteral("Le résumé, puis RESUME"), 0}, {"tool", "Bash: resume", 0}, {"assistant", decomposed, 0}};
    const auto matches = findInMessages(messages, " Résumé ");
    ASSERT_EQ(matches.size(), 4U);
    const auto text = [&](const TextMatch& m) { return messages[static_cast<std::size_t>(m.message)].text.mid(m.start, m.length); };
    EXPECT_EQ(text(matches[0]), QStringLiteral("résumé"));
    EXPECT_EQ(text(matches[1]), QStringLiteral("RESUME"));
    EXPECT_EQ(text(matches[3]), QStringLiteral("re\u0301sume\u0301"));
    ASSERT_EQ(findInMessages(messages, "resume", "tool").size(), 1U);
    EXPECT_EQ(findInMessages(messages, "resume", "tool")[0].message, 1);
}

TEST(SessionSearch, IsLiteralAndHandlesEveryScript) {
    const std::vector<SessionMessage> messages = {{"user", QStringLiteral("a.b* 100%\n(x)\u00a0y aaaa"), 0}, {"user", QStringLiteral("한국어 검색 Поиск 検索 😀 end"), 0}, {"user", {}, 0}};
    EXPECT_EQ(findInMessages(messages, "b* 100% (x) y").size(), 1U); // Line break and no-break space.
    EXPECT_EQ(findInMessages(messages, "a?b").size(), 0U);
    EXPECT_EQ(findInMessages(messages, "aa").size(), 2U); // Without overlap.
    EXPECT_EQ(findInMessages(messages, QStringLiteral("검색")).size(), 1U);
    EXPECT_EQ(findInMessages(messages, QStringLiteral("거색")).size(), 0U);
    EXPECT_EQ(findInMessages(messages, QStringLiteral("поиск 検索 😀")).size(), 1U);
    EXPECT_TRUE(findInMessages(messages, "  ").empty());
    EXPECT_TRUE(findInMessages({}, "x").empty());
}

TEST_F(SessionTest, StatisticsIncludeSubagentsOnce) {
    ASSERT_OK(index->refresh(catalog, home(), {}));
    const auto totals = index->totals({});
    ASSERT_OK(totals);
    EXPECT_EQ(totals->sessions, 2);
    EXPECT_EQ(totals->usage.input, 11 + 1000 + 160);
    const auto models = index->usage(UsageGrouping::Model, {});
    ASSERT_OK(models);
    EXPECT_EQ(models->size(), 4u);
    const auto products = index->usage(UsageGrouping::Product, {});
    EXPECT_EQ(products->front().key, QString("claude-code"));
    EXPECT_EQ(products->front().sessions, 1);
    EXPECT_GE(index->usage(UsageGrouping::Day, {})->size(), 3u);
    SessionFilter day;
    day.from = QDateTime::fromString("2026-01-02T00:00:00Z", Qt::ISODate).toMSecsSinceEpoch();
    day.to = day.from + 86'400'000;
    EXPECT_EQ(index->totals(day)->usage.output, 2); // Tokens follow the date of the turn.
    EXPECT_EQ(index->toolUsage({})->front().first, QString("Edit"));
}

TEST_F(SessionTest, DetailsAndExports) {
    ASSERT_OK(index->refresh(catalog, home(), {}));
    const auto details = index->details(index->find("aaaa")->rowId);
    ASSERT_OK(details);
    EXPECT_EQ(details->subagents.size(), 1u);
    EXPECT_EQ(details->files.size(), 1);
    EXPECT_TRUE(sessionToMarkdown(*details).contains("# Parser fix"));
    EXPECT_TRUE(sessionToJson(*details).contains("\"cacheRead\": 100"));
    EXPECT_EQ(summariesToCsv(*index->search({})).count('\n'), 3);
    EXPECT_ERROR(index->details(999), ErrorCode::NotFound);
    EXPECT_ERROR(index->find(""), ErrorCode::InvalidArgument);
}

TEST_F(SessionTest, ResumeCommands) {
    Settings settings;
    const ResumeService resume(catalog, settings, home());
    SessionSummary session;
    session.id = "aaaa-1111";
    session.productId = "claude-code";
    session.directory = "/my project";
    EXPECT_EQ(*resume.shellCommand(session, false), QString("cd '/my project' && claude --resume aaaa-1111"));
    EXPECT_EQ(*resume.shellCommand(session, true), QString("cd '/my project' && claude --resume aaaa-1111 --fork-session"));
    EXPECT_TRUE(resume.webArguments(session)->contains("--remote-control"));
    EXPECT_EQ(*resume.webUrl(session), QUrl("https://claude.ai/chat/aaaa-1111"));
    put(".claude/policy-limits.json", R"({"restrictions": {"allow_remote_control": {"allowed": false}}})");
    EXPECT_ERROR(resume.webArguments(session), ErrorCode::PolicyViolation);
    ASSERT_OK(resume.arguments(session, false)); // The terminal is not concerned.
    put(".claude/policy-limits.json", R"({"restrictions": {"allow_remote_control": {"allowed": true}}})");
    ASSERT_OK(resume.webArguments(session));
    session.productId = "gemini-cli";
    EXPECT_ERROR(resume.webArguments(session), ErrorCode::Unsupported);
    EXPECT_ERROR(resume.arguments(session, true), ErrorCode::Unsupported);
    session.id = "--dangerously-skip-permissions";
    EXPECT_ERROR(resume.webUrl(session), ErrorCode::InvalidArgument);
    EXPECT_ERROR(resume.arguments(session, false), ErrorCode::InvalidArgument);
    session.id = "agent-x";
    session.parentId = "aaaa-1111";
    EXPECT_ERROR(resume.arguments(session, false), ErrorCode::Unsupported);
}

class BackupTest : public SessionTest {
protected:
    void SetUp() override {
        SessionTest::SetUp();
        put(".claude/CLAUDE.md", "Be brief. key sk-" + QByteArray(24, 'a'));
        put(".claude/skills/review/SKILL.md", "---\nname: review\ndescription: d\n---\n");
        put(".claude/settings.json", R"({"model":"opus","env":{"MY_TOKEN":"supersecretvalue"},"hooks":{"Stop":[{"hooks":[{"type":"command","command":"echo done"}]}]}})");
        put(".claude.json", R"({"oauthAccount":{"email":"me@example.com"},"mcpServers":{"x":{"command":"npx","env":{"API_KEY":"abc","PLAIN":"v"}}}})");
        other = Paths::under(home("new-home"));
        QDir().mkpath(other.home);
    }
    Result<ImportPreview> roundTrip(BackupOptions options, const QHash<QString, QString>& map = {}) {
        HookManager hooks(catalog, runner, paths);
        const auto manifest = BackupManager(catalog, hooks, policy, paths).exportTo(home("b.zip"), options, {}, {});
        if (!manifest) return std::unexpected(manifest.error());
        return target().preview(home("b.zip"), options.passphrase, map, {});
    }
    BackupManager target() { return BackupManager(catalog, otherHooks, policy, other); }

    FakeRunner runner;
    Policy policy;
    Paths other;
    HookManager otherHooks{catalog, runner, Paths::under(directory.path() + "/new-home")};
};

TEST_F(BackupTest, MovesTheEnvironmentWithoutSecrets) {
    BackupOptions options;
    options.sessions = true;
    const auto preview = roundTrip(options, {{"/home/old", "/srv/me"}});
    ASSERT_OK(preview);
    auto manager = target();
    const auto report = manager.import(*preview, ConflictPolicy::Keep, {});
    ASSERT_OK(report);
    EXPECT_EQ(report->hooks, 1);
    EXPECT_EQ(get("new-home/.claude/CLAUDE.md"), QByteArray("Be brief. key [REDACTED]"));
    const QByteArray settings = get("new-home/.claude/settings.json");
    EXPECT_TRUE(settings.contains("opus"));
    EXPECT_FALSE(settings.contains("supersecret"));
    EXPECT_FALSE(settings.contains("echo done"));
    EXPECT_FALSE(otherHooks.list({})->front().enabled);
    const QByteArray mcp = get("new-home/.claude.json");
    EXPECT_FALSE(mcp.contains("me@example.com"));
    EXPECT_FALSE(mcp.contains("abc"));
    EXPECT_TRUE(mcp.contains("PLAIN"));
    const QByteArray session = get("new-home/.claude/projects/-srv-me-project/aaaa-1111.jsonl");
    EXPECT_TRUE(session.contains("\"cwd\":\"/srv/me/project\""));
    EXPECT_FALSE(session.contains("/home/old"));
}

TEST_F(BackupTest, IncludesEverythingUsefulAndNoCredential) {
    const QStringList useful = {"settings.local.json", "keybindings.json", "plans/a.md", "output-styles/s.md", "hooks/check.py", "statusline.sh", "plugins/installed_plugins.json",
                                "plugins/marketplaces/m/plugin/x.json", "history.jsonl", "file-history/aaaa/f@v1", "paste-cache/p.txt", "projects/-home-old-project/aaaa-1111/tool-results/r.txt",
                                "projects/-home-old-project/memory/note.md"};
    for (const QString& file : useful) put(".claude/" + file, "{}");
    const QStringList secret = {".credentials.json", "sessions/1.key", "daemon/control.key", "projects/-p/x.key", "skills/review/.env", "skills/review/auth.json", "plugins/marketplaces/m/.git/config"};
    for (const QString& file : secret) put(".claude/" + file, "private");
    put(".claude/cache/c", "x");
    QFile::setPermissions(home(".claude/statusline.sh"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    put(".claude/settings.json", QJsonDocument(QJsonObject{{"hooks", QJsonObject{{"Stop", QJsonArray{QJsonObject{{"hooks", QJsonArray{QJsonObject{{"type", "command"}, {"command", "sh ~/bin/outside.sh"}}}}}}}}}}).toJson());
    put("bin/outside.sh", "#!/bin/sh");
    QStringList messages;
    BackupOptions options;
    options.sessions = true;
    HookManager hooks(catalog, runner, paths);
    ASSERT_OK(BackupManager(catalog, hooks, policy, paths).exportTo(home("b.zip"), options, {}, TaskContext([&](const QString& line) { messages << line; })));
    EXPECT_TRUE(messages.join(u'\n').contains("~/bin/outside.sh")) << messages.join(u'\n').toStdString();
    const auto preview = target().preview(home("b.zip"), {}, {{"/home/old", "/home/old"}}, {});
    ASSERT_OK(preview);
    EXPECT_TRUE(preview->warnings.isEmpty()) << preview->warnings.join(u'\n').toStdString();
    ASSERT_OK(target().import(*preview, ConflictPolicy::Keep, {}));
    for (const QString& file : useful) EXPECT_TRUE(QFileInfo::exists(home("new-home/.claude/" + file))) << file.toStdString();
    for (const QString& file : secret) EXPECT_FALSE(QFileInfo::exists(home("new-home/.claude/" + file))) << file.toStdString();
    EXPECT_FALSE(QFileInfo::exists(home("new-home/.claude/cache/c")));
    EXPECT_TRUE(QFileInfo(home("new-home/.claude/statusline.sh")).isExecutable());
    EXPECT_FALSE(QFileInfo(home("new-home/.claude/plans/a.md")).isExecutable());

    options.sessions = false;
    options.memories = false;
    const auto small = roundTrip(options);
    ASSERT_OK(small);
    for (const ImportItem& item : small->items)
        EXPECT_FALSE(item.target.contains("/projects/") || item.target.contains("history") || item.target.contains("/plans/")) << item.target.toStdString();
}

TEST_F(BackupTest, DetectsAnArchiveReplacedAfterThePreview) {
    const auto preview = roundTrip({});
    ASSERT_OK(preview);
    put(".claude/CLAUDE.md", "something else");
    HookManager hooks(catalog, runner, paths);
    ASSERT_OK(BackupManager(catalog, hooks, policy, paths).exportTo(home("b.zip"), {}, {}, {}));
    EXPECT_ERROR(target().import(*preview, ConflictPolicy::Keep, {}), ErrorCode::Integrity);
}

TEST_F(BackupTest, ConflictsAreKeptOrBackedUp) {
    put("new-home/.claude/CLAUDE.md", "local");
    put("new-home/.claude/settings.json", R"({"theme":"dark","env":{"MY_TOKEN":"local-secret"}})");
    const auto preview = roundTrip({});
    ASSERT_OK(preview);
    auto manager = target();
    ASSERT_OK(manager.import(*preview, ConflictPolicy::Keep, {}));
    EXPECT_EQ(get("new-home/.claude/CLAUDE.md"), QByteArray("local"));
    ASSERT_OK(manager.import(*preview, ConflictPolicy::Overwrite, {}));
    EXPECT_NE(get("new-home/.claude/CLAUDE.md"), QByteArray("local"));
    EXPECT_EQ(QDir(home("new-home/.claude")).entryList({"CLAUDE.md.aam-backup-*"}).size(), 1);
    const QByteArray settings = get("new-home/.claude/settings.json");
    EXPECT_TRUE(settings.contains("dark"));
    EXPECT_TRUE(settings.contains("local-secret")); // The masked value does not erase the local one.
    EXPECT_TRUE(settings.contains("opus"));
}

TEST_F(BackupTest, Encryption) {
    BackupOptions options;
    options.passphrase = "correct horse";
    ASSERT_OK(roundTrip(options));
    EXPECT_FALSE(get("b.zip").contains("name: review"));
    EXPECT_ERROR(target().preview(home("b.zip"), "wrong", {}, {}), ErrorCode::Authentication);
    EXPECT_ERROR(target().preview(home("b.zip"), {}, {}, {}), ErrorCode::Authentication);
}

TEST_F(BackupTest, TarGzArchive) {
    HookManager hooks(catalog, runner, paths);
    BackupManager source(catalog, hooks, policy, paths);
    const QString file = home(BackupManager::fileName("tar.gz", "my host", QDateTime({2026, 12, 23}, {17, 5, 9})));
    EXPECT_TRUE(file.endsWith("/ai-agents-my-host-20261223-170509.tar.gz")) << file.toStdString();
    ASSERT_OK(source.exportTo(file, {}, {}, {}));
    ASSERT_OK(ProcessRunner().runChecked({"tar", {"-tzf", file}})); // A standard tool can read it.
    const auto preview = target().preview(file, {}, {}, {});
    ASSERT_OK(preview);
    ASSERT_OK(target().import(*preview, ConflictPolicy::Keep, {}));
    EXPECT_EQ(get("new-home/.claude/CLAUDE.md"), QByteArray("Be brief. key [REDACTED]"));
    BackupOptions encrypted;
    encrypted.passphrase = "x";
    EXPECT_ERROR(source.exportTo(file, encrypted, {}, {}), ErrorCode::Unsupported);
    EXPECT_ERROR(source.exportTo(home("backup.rar"), {}, {}, {}), ErrorCode::InvalidArgument);
}

TEST_F(BackupTest, PolicyMayForbidSessions) {
    policy.allowSessionExport = false;
    BackupOptions options;
    options.sessions = true;
    EXPECT_ERROR(roundTrip(options), ErrorCode::PolicyViolation);
    EXPECT_FALSE(QFileInfo::exists(home("b.zip.part")));
}

TEST_F(BackupTest, RejectsHostileArchives) {
    const auto archiveWith = [&](const char* name, unsigned type) {
        archive* a = archive_write_new();
        archive_write_set_format_zip(a);
        archive_write_open_filename(a, home("evil.zip").toUtf8().constData());
        archive_entry* e = archive_entry_new();
        archive_entry_set_pathname(e, name);
        archive_entry_set_filetype(e, type);
        archive_entry_set_perm(e, 0644);
        archive_entry_set_size(e, type == AE_IFREG ? 1 : 0);
        if (type == AE_IFLNK) archive_entry_set_symlink(e, "/etc/passwd");
        archive_write_header(a, e);
        if (type == AE_IFREG) archive_write_data(a, "x", 1);
        archive_entry_free(e);
        archive_write_free(a);
        return target().preview(home("evil.zip"), {}, {}, {});
    };
    EXPECT_ERROR(archiveWith("../../.bashrc", AE_IFREG), ErrorCode::Integrity);
    EXPECT_ERROR(archiveWith("/etc/cron.d/x", AE_IFREG), ErrorCode::Integrity);
    EXPECT_ERROR(archiveWith("home/link", AE_IFLNK), ErrorCode::Integrity);
    EXPECT_ERROR(archiveWith("anything", AE_IFREG), ErrorCode::Parse);
    put("not.zip", "plain text");
    EXPECT_ERROR(target().preview(home("not.zip"), {}, {}, {}), ErrorCode::Integrity);
}

TEST(BackupPaths, RewritesOnBoundariesOnly) {
    const QHash<QString, QString> map = {{"/home/old", "/home/old/new"}, {"/home/old/repo", "/srv/repo"}};
    EXPECT_EQ(BackupManager::rewritePaths("/home/old /home/older /home/old/repo/x \"/home/old\" x/home/old", map),
              QByteArray("/home/old/new /home/older /srv/repo/x \"/home/old/new\" x/home/old"));
    EXPECT_EQ(BackupManager::encodeProjectDirectory("/home/me/my.app_2"), QString("-home-me-my-app-2"));
}

class DiscoveryTest : public HomeTest {
protected:
    void SetUp() override {
        HomeTest::SetUp();
        makeExecutable(home(".local/bin/claude"));
        makeExecutable(home(".local/bin/goose"));
        put(".claude/skills/review/SKILL.md", "---\nname: review\ndescription: d\n---\n");
        put(".claude/.credentials.json", "{\"secret\":\"do-not-read\"}");
        put(".bashrc", "export OPENAI_API_KEY=" + QByteArray(20, 'k') + "\nalias x=y\n");
        put(".aider.conf.yml", "x");
        runner.handler = [](const Command&) { return ProcessOutput{0, "1.2.3\n", {}}; };
        ASSERT_OK(ide.load(QStringLiteral(AAM_SOURCE_DIR "/catalog/ide/ide.json")));
    }
    Discovery discovery() { return Discovery({catalog, agents, hooks, mcp, ide, runner}, paths); }
    static bool has(const Inventory& inventory, const QString& category, const QString& id) {
        return std::ranges::any_of(inventory.items, [&](const InventoryItem& i) { return i.category == category && i.id == id; });
    }

    FakeRunner runner;
    FakeHttp http;
    MemorySecretStore secrets;
    Policy policy;
    Settings settings;
    Paths p{Paths::under(directory.path())};
    InstallStore store{p.installsFile()};
    AuditLog audit{p.auditFile()};
    AuthManager auth{secrets, http, policy, p.config + "/licenses.json"};
    AgentManager agents{{runner, http, store, auth, policy, audit, settings}, p, {}};
    HookManager hooks{catalog, runner, p};
    McpManager mcp{policy, p};
    IdeManager ide{runner, p};
};

TEST_F(DiscoveryTest, FindsWhatIsAlreadyInstalled) {
    const Inventory inventory = discovery().scan({}, {});
    EXPECT_TRUE(has(inventory, "agent", "claude-code"));
    EXPECT_TRUE(has(inventory, "agent", "goose"));
    EXPECT_TRUE(has(inventory, "skill", "review"));
    EXPECT_TRUE(has(inventory, "login", "claude-code"));
    EXPECT_TRUE(has(inventory, "variable", "OPENAI_API_KEY"));
    EXPECT_TRUE(has(inventory, "configuration", "Aider"));
    const QByteArray json = QJsonDocument(inventory.toJson()).toJson();
    EXPECT_FALSE(json.contains("do-not-read"));
    EXPECT_FALSE(json.contains("kkkk"));
}

TEST_F(DiscoveryTest, ReportsManualChanges) {
    const Discovery service = discovery();
    auto report = service.synchronize({}, {});
    ASSERT_OK(report);
    EXPECT_TRUE(report->firstRun);
    EXPECT_TRUE(report->changes.empty());
    report = service.synchronize({}, {});
    EXPECT_FALSE(report->firstRun);
    EXPECT_TRUE(report->changes.empty());

    QFile::remove(home(".local/bin/goose"));
    makeExecutable(home(".local/bin/aider"));
    runner.handler = [](const Command&) { return ProcessOutput{0, "1.3.0\n", {}}; };
    report = service.synchronize({}, {});
    ASSERT_OK(report);
    const auto count = [&](InventoryChange::Kind kind) { return std::ranges::count(report->changes, kind, &InventoryChange::kind); };
    EXPECT_EQ(count(InventoryChange::Kind::Added), 1);
    EXPECT_EQ(count(InventoryChange::Kind::Removed), 1);
    EXPECT_EQ(count(InventoryChange::Kind::Modified), 1);
}

TEST_F(DiscoveryTest, CancelledScanKeepsTheSnapshot) {
    ASSERT_OK(discovery().synchronize({}, {}));
    const TaskContext task;
    task.cancel();
    EXPECT_ERROR(discovery().synchronize({}, task), ErrorCode::Cancelled);
    EXPECT_TRUE(discovery().synchronize({}, {})->changes.empty());
}

TEST(DiscoverySource, GuessesTheOrigin) {
    const QString home = "/home/u";
    const std::vector<std::pair<QString, QString>> cases = {
        {"/home/u/.local/pipx/venvs/x/bin/x", "pipx"}, {"/home/u/.local/share/uv/tools/x/bin/x", "uv"}, {"/home/u/.nvm/versions/node/v20/lib/node_modules/x/cli.js", "npm (nvm)"},
        {"/usr/lib/node_modules/x/cli.js", "npm"}, {"/usr/bin/x", "distribution package"}, {"/home/u/.local/share/claude/versions/2", "vendor installer"}, {"/snap/x/1/x", "snap"}, {"/opt/x", "unknown"}};
    for (const auto& [path, expected] : cases)
        EXPECT_EQ(Discovery::installSource(path, home), expected) << path.toStdString();
}

TEST_F(DiscoveryTest, SuggestsRepositoriesFromSessions) {
    QDir().mkpath(home("work/app/.git"));
    QDir().mkpath(home("work/app/src"));
    const auto index = SessionIndex::open(paths.sessionIndexFile());
    ASSERT_OK(index);
    Session session;
    session.id = "s";
    session.productId = "codex";
    session.directory = home("work/app/src");
    ASSERT_OK((*index)->put(session, 1, 1));
    EXPECT_EQ(discovery().suggestRepositories(**index), QStringList{home("work/app")});
}

TEST_F(DiscoveryTest, IdeExtensionsAndSettings) {
    runner.executables = {{"codium", "/usr/bin/codium"}};
    runner.handler = [](const Command&) { return ProcessOutput{0, "Anthropic.claude-code@2.0.30\nother.ext@1\n", {}}; };
    const auto editors = ide.detect();
    const auto codium = *std::ranges::find(editors, QString("vscodium"), &IdeEditor::id);
    EXPECT_EQ(codium.path, QString("/usr/bin/codium"));
    EXPECT_EQ(ide.installed(codium)->value("anthropic.claude-code"), QString("2.0.30"));
    const auto& extensions = ide.extensions();
    const auto copilot = *std::ranges::find(extensions, QString("github.copilot-chat"), &IdeExtension::id);
    const auto claude = *std::ranges::find(extensions, QString("anthropic.claude-code"), &IdeExtension::id);
    EXPECT_ERROR(ide.install(codium, copilot, {}), ErrorCode::Unsupported); // Not on Open VSX.
    ASSERT_OK(ide.install(codium, claude, {}));
    EXPECT_ERROR(ide.settings(codium, claude), ErrorCode::NotFound);
    put(".vscode-oss/extensions/anthropic.claude-code-2.0.30-linux-x64/package.json", R"({"contributes":{"configuration":{"properties":{"claudeCode.autosave":{"type":"boolean","default":true,"description":"%d%"},"claudeCode.old":{"type":"string","deprecationMessage":"x"}}}}})");
    put(".vscode-oss/extensions/anthropic.claude-code-2.0.30-linux-x64/package.nls.json", R"({"d":"Save first"})");
    put(".config/VSCodium/User/settings.json", "{\n  // mine\n  \"editor.fontSize\": 14,\n}\n");
    ASSERT_OK(ide.setSetting(codium, "claudeCode.autosave", false));
    const auto settingsList = ide.settings(codium, claude);
    ASSERT_OK(settingsList);
    ASSERT_EQ(settingsList->size(), 1u);
    EXPECT_EQ(settingsList->front().description, QString("Save first"));
    EXPECT_FALSE(settingsList->front().value.toBool(true));
    EXPECT_TRUE(get(".config/VSCodium/User/settings.json").contains("// mine"));
    ASSERT_OK(ide.recommend(home("r"), {"a.b"}));
    ASSERT_OK(ide.recommend(home("r"), {"a.b", "c.d"}));
    EXPECT_EQ(toStringList(readJsonObject(home("r/.vscode/extensions.json"))->value("recommendations")).size(), 2);
}

TEST_F(HomeTest, LocalModels) {
    qunsetenv("OLLAMA_MODELS");
    qunsetenv("HF_HOME");
    put(".ollama/models/manifests/registry.ollama.ai/library/qwen/7b", R"({"layers":[{"size":100},{"size":23}]})");
    put(".cache/huggingface/hub/models--org--model/snapshots/abcdef0123456789/model.bin", "12345");
    put("models/llama-3-Q4_K_M.gguf", "123");
    const auto models = ModelInventory(home()).scan();
    ASSERT_EQ(models.size(), 3u);
    EXPECT_EQ(models[0].name, QString("llama-3"));
    EXPECT_EQ(models[0].version, QString("Q4_K_M"));
    EXPECT_EQ(models[1].name, QString("org/model"));
    EXPECT_EQ(models[2].sizeBytes, 123);
    EXPECT_FALSE(models[2].installedAt.isEmpty());
}

class ChangeWatcherTest : public DiscoveryTest {
protected:
    [[nodiscard]] ChangeWatcher watcher() { return ChangeWatcher({catalog, documents, hooks, mcp, ide}, paths); }
    /// Changes since @p before, as "area kind name".
    QStringList since(const WatchSnapshot& before, qint64 now = QDateTime::currentMSecsSinceEpoch() + 2 * ChangeWatcher::kQuietMs) {
        QStringList result;
        for (const WatchChange& c : ChangeWatcher::compare(before, watcher().capture({home("repo")}), now))
            result << QStringLiteral("%1 %2 %3").arg(static_cast<int>(c.key.area)).arg(static_cast<int>(c.kind)).arg(c.key.name.section(u'/', -2));
        return result;
    }
    DocumentStore documents{catalog, p};
};

TEST_F(ChangeWatcherTest, SeesEveryKindOfFile) {
    put(".claude/projects/-p/one.jsonl", "{}\n");
    put(".claude.json", R"({"counter":1,"mcpServers":{"files":{"command":"npx","env":{"TOKEN":"do-not-keep"}}}})");
    const WatchSnapshot before = watcher().capture({home("repo")});
    EXPECT_TRUE(since(before).isEmpty());

    put(".claude.json", R"({"counter":2,"mcpServers":{"files":{"command":"npx","env":{"TOKEN":"do-not-keep"}}}})");
    EXPECT_TRUE(since(before).isEmpty()) << "Claude Code rewrites this file all the time";

    put(".claude/projects/-p/two.jsonl", "{}\n");
    put(".claude/projects/-p/one/subagents/agent.jsonl", "{}\n");
    put(".claude/skills/review/SKILL.md", "---\nname: review\ndescription: longer\n---\n");
    put("repo/CLAUDE.md", "x");
    put(".claude.json", R"({"mcpServers":{"files":{"command":"uvx"},"web":{"command":"npx"}}})");
    makeExecutable(home(".local/bin/claude"), "#!/bin/sh\necho 2\n");
    put("models/new.gguf", "x");
    QDir().mkpath(home(".vscode/extensions/anthropic.claude-code-2.0.0"));
    ASSERT_OK(hooks.add({}, {"claude-code", "PreToolUse", "Bash", "echo hi", 30, true, "test"}));
    const QStringList changes = since(before);
    for (const char* expected : {"0 1 claude-code", "1 0 extensions/anthropic.claude-code", "2 0 models/new.gguf", "3 0 -p/two.jsonl", "4 1 review/SKILL.md",
                                 "4 0 repo/CLAUDE.md", "6 1 claude-code/files", "6 0 claude-code/web"})
        EXPECT_TRUE(changes.contains(QLatin1String(expected))) << expected << " not in " << changes.join(", ").toStdString();
    EXPECT_EQ(changes.filter(QRegularExpression("^5 0 ")).size(), 1);
    EXPECT_TRUE(changes.filter("agent.jsonl").isEmpty());

    QFile::remove(home(".claude/projects/-p/one.jsonl"));
    EXPECT_TRUE(since(before).contains("3 2 -p/one.jsonl"));
}

TEST_F(ChangeWatcherTest, ARunningSessionIsReportedOnceQuiet) {
    put(".claude/projects/-p/one.jsonl", "{}\n");
    const WatchSnapshot before = watcher().capture({});
    put(".claude/projects/-p/one.jsonl", "{}\n{}\n");
    const qint64 written = QFileInfo(home(".claude/projects/-p/one.jsonl")).lastModified().toMSecsSinceEpoch();
    EXPECT_TRUE(since(before, written + 1000).isEmpty());
    EXPECT_EQ(since(before, written + ChangeWatcher::kQuietMs), QStringList{"3 1 -p/one.jsonl"});
}

TEST_F(ChangeWatcherTest, KeepsTheSnapshotWithoutSecrets) {
    EXPECT_FALSE(watcher().load());
    put(".claude.json", R"({"mcpServers":{"files":{"command":"npx","env":{"TOKEN":"do-not-keep"}}}})");
    const WatchSnapshot snapshot = watcher().capture({});
    ASSERT_OK(watcher().save(snapshot));
    ASSERT_TRUE(watcher().load());
    EXPECT_EQ(watcher().load()->entries, snapshot.entries);
    EXPECT_FALSE(readFile(paths.data + "/watch.json")->contains("do-not-keep"));
}

TEST_F(ChangeWatcherTest, AbsorbsOnlyTheNewestChanges) {
    WatchSnapshot baseline = watcher().capture({});
    put(".claude/commands/theirs.md", "x"); // Another program, seen by a check.
    const WatchSnapshot seen = watcher().capture({});
    put(".claude/commands/ours.md", "x"); // The application.
    put(".claude/projects/-p/one.jsonl", "{}\n"); // Still to be indexed.
    baseline.absorb(seen, watcher().capture({}));
    EXPECT_EQ(since(baseline), (QStringList{"3 0 -p/one.jsonl", "4 0 commands/theirs.md"}));
}

class WorkFilesTest : public HomeTest {
protected:
    void SetUp() override {
        HomeTest::SetUp();
        root = paths.temporary + QStringLiteral("/claude-%1").arg(::getuid());
        journal("aaaa", "111");
        journal("bbbb", "222");
        write("s/111/scratchpad/build/big.o", QByteArray(300'000, 'x'));
        write("s/111/scratchpad/notes.txt", "notes");
        write("s/222/scratchpad/a.txt", "a");
        write("s/333/scratchpad/orphan.txt", "?");
        write("-p/aaaa/tasks/1.output", "done");
        write("bundled-skills/shared.md", "shared by the running sessions");
    }
    void journal(const QString& id, const QString& folder) const {
        put(".claude/projects/-p/" + id + ".jsonl", R"({"type":"attachment","attachment":{"snapshot":{"scratchpadDirectory":")" + (root + "/s/" + folder + "/scratchpad").toUtf8() + "\"}}}\n");
    }
    /// Old enough not to be protected.
    void write(const QString& relative, const QByteArray& content) const {
        const QString path = root + u'/' + relative;
        ASSERT_OK(writeFile(path, content));
        const timeval past{QDateTime::currentSecsSinceEpoch() - 3600, 0};
        const timeval times[] = {past, past};
        ASSERT_EQ(::utimes(QFile::encodeName(path).constData(), times), 0);
    }
    void running(const QString& id, qint64 pid, const QByteArray& start = {}) const {
        put(".claude/sessions/1.json", "{\"pid\":" + QByteArray::number(pid) + ",\"sessionId\":\"" + id.toUtf8() + "\",\"procStart\":\"" + start + "\",\"startedAt\":" + QByteArray::number(QDateTime::currentMSecsSinceEpoch()) + "}");
    }
    [[nodiscard]] WorkSession session(const QString& folder) const {
        const auto sessions = work().scan({});
        EXPECT_TRUE(sessions.has_value());
        for (const WorkSession& s : *sessions)
            if (s.folders.contains(root + u'/' + folder)) return s;
        ADD_FAILURE() << "not listed: " << folder.toStdString();
        return {};
    }
    [[nodiscard]] WorkFiles work() const { return {catalog, paths}; }
    [[nodiscard]] bool exists(const QString& relative) const { return QFileInfo::exists(root + u'/' + relative); }

    QString root;
};

TEST_F(WorkFilesTest, GroupsTheFoldersBySession) {
    const auto sessions = work().scan({});
    ASSERT_OK(sessions);
    ASSERT_EQ(sessions->size(), 3u); // The shared directory is not listed.
    const WorkSession& first = sessions->front();
    EXPECT_EQ(first.sessionId, QString("aaaa"));
    EXPECT_EQ(first.productId, QString("claude-code"));
    EXPECT_EQ(first.folders, (QStringList{root + "/s/111", root + "/-p/aaaa"}));
    EXPECT_EQ(first.size.files, 3);
    EXPECT_GE(first.size.bytes, 300'000);
    EXPECT_FALSE(first.inUse);
    EXPECT_TRUE(session("s/333").sessionId.isEmpty());

    const auto entries = work().list(root + "/s/111/scratchpad", {});
    ASSERT_OK(entries);
    ASSERT_EQ(entries->size(), 2u);
    EXPECT_EQ(entries->front().name, QString("build"));
    EXPECT_TRUE(entries->front().directory);
    EXPECT_FALSE(work().list(home(".claude"), {}).has_value());
    EXPECT_FALSE(work().list(root + "/s/../../..", {}).has_value());
}

TEST_F(WorkFilesTest, NothingToShowWithoutTheDirectory) {
    paths.temporary = home("nowhere");
    const auto sessions = work().scan({});
    ASSERT_OK(sessions);
    EXPECT_TRUE(sessions->empty());
}

TEST_F(WorkFilesTest, DeletesTheSelectionOnly) {
    const auto report = work().remove({root + "/s/111/scratchpad/build", root + "/s/222"}, {});
    ASSERT_OK(report);
    EXPECT_TRUE(report->failures.isEmpty());
    EXPECT_EQ(report->files, 2);
    EXPECT_GE(report->bytes, 300'000);
    EXPECT_FALSE(exists("s/111/scratchpad/build"));
    EXPECT_FALSE(exists("s/222"));
    EXPECT_TRUE(exists("s/111/scratchpad/notes.txt"));
    EXPECT_TRUE(exists("s/333/scratchpad/orphan.txt"));
    EXPECT_NE(get(".claude/projects/-p/bbbb.jsonl"), QByteArray("<missing>"));
}

TEST_F(WorkFilesTest, RunningSessionsAreProtected) {
    running("aaaa", ::getpid());
    EXPECT_TRUE(session("s/111").inUse);
    EXPECT_FALSE(session("s/222").inUse);
    // One refusal protects the whole request.
    EXPECT_ERROR(work().remove({root + "/s/222", root + "/s/111/scratchpad/build"}, {}), ErrorCode::PermissionDenied);
    EXPECT_TRUE(exists("s/222"));
    EXPECT_TRUE(exists("s/111/scratchpad/build"));

    running("aaaa", ::getpid(), "1"); // Same number, another process.
    EXPECT_FALSE(session("s/111").inUse);
    running("cccc", ::getpid()); // Its journal does not exist yet: the unknown folder may be its own.
    EXPECT_FALSE(session("s/111").inUse);
    EXPECT_TRUE(session("s/333").inUse);
}

TEST_F(WorkFilesTest, OpenAndRecentFilesAreProtected) {
    {
        QFile open(root + "/s/222/scratchpad/a.txt");
        ASSERT_TRUE(open.open(QIODevice::ReadOnly));
        EXPECT_TRUE(session("s/222").inUse);
    }
    EXPECT_FALSE(session("s/222").inUse);
    ASSERT_OK(writeFile(root + "/s/222/scratchpad/new.txt", "x"));
    EXPECT_TRUE(session("s/222").inUse);
    EXPECT_ERROR(work().remove({root + "/s/222"}, {}), ErrorCode::PermissionDenied);
}

TEST_F(WorkFilesTest, NeverLeavesTheWorkingFolders) {
    put("project/main.cpp", "precious");
    ASSERT_TRUE(QFile::link(home("project"), root + "/s/222/scratchpad/link"));
    for (const QString& path : {home("project"), root, root + "/s", root + "/-p", root + "/bundled-skills", root + "/s/222/../../../../project",
                                root + "/s/222/scratchpad/link/main.cpp", QString(), QStringLiteral("/")})
        EXPECT_ERROR(work().remove({path}, {}), ErrorCode::InvalidArgument);
    ASSERT_OK(work().remove({root + "/s/222"}, {})); // The link disappears, not its target.
    EXPECT_FALSE(exists("s/222"));
    EXPECT_EQ(get("project/main.cpp"), QByteArray("precious"));

    ASSERT_TRUE(QDir().rename(root, home("elsewhere")));
    ASSERT_TRUE(QFile::link(home("elsewhere"), root));
    EXPECT_ERROR(work().scan({}), ErrorCode::PermissionDenied);
}

TEST_F(WorkFilesTest, DeletesReadOnlyDirectories) {
    ASSERT_EQ(::chmod(QFile::encodeName(root + "/s/111/scratchpad/build").constData(), 0500), 0);
    const auto report = work().remove({root + "/s/111"}, {});
    ASSERT_OK(report);
    EXPECT_TRUE(report->failures.isEmpty()) << report->failures.join(u' ').toStdString();
    EXPECT_FALSE(exists("s/111"));
}
