// SPDX-License-Identifier: MIT
#include "TestSupport.h"
#include "core/Jsonc.h"
#include "core/Logger.h"
#include "core/Redactor.h"
#include "core/Version.h"
#include "enterprise/AuditLog.h"

using namespace aam;
using namespace aam::test;

struct VersionCase { const char* text; const char* expected; };
class VersionParse : public ::testing::TestWithParam<VersionCase> {};
TEST_P(VersionParse, FindsTheFirstVersion) {
    const auto version = Version::parse(GetParam().text);
    ASSERT_TRUE(version);
    EXPECT_EQ(version->toString(), QString(GetParam().expected));
}
INSTANTIATE_TEST_SUITE_P(Formats, VersionParse, ::testing::Values(
    VersionCase{"2.1.357 (Claude Code)", "2.1.357"}, VersionCase{"codex-cli 0.180.0", "0.180.0"}, VersionCase{"v1.0.0-beta.2", "1.0.0-beta.2"},
    VersionCase{"Python 3.14.5", "3.14.5"}, VersionCase{"## [1.2] - 2026", "1.2"}, VersionCase{"3.0.0rc1", "3.0.0rc1"}, VersionCase{"1.2.3+build.5", "1.2.3+build.5"}));

TEST(Version, RejectsTextWithoutVersion) {
    for (const char* text : {"", "latest", "12", "99999999999.1"})
        EXPECT_FALSE(Version::parse(text)) << text;
}

TEST(Version, OrdersReleasesAndPrereleases) {
    const QStringList ascending = {"0.9", "1.0.0-alpha", "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta.2", "1.0.0-beta.11", "1.0.0", "1.0.1", "1.10.0", "2.0"};
    for (qsizetype i = 1; i < ascending.size(); ++i)
        EXPECT_LT(*Version::parse(ascending[i - 1]), *Version::parse(ascending[i])) << ascending[i].toStdString();
    EXPECT_EQ(*Version::parse("1.0"), *Version::parse("1.0.0"));
}

TEST(Redactor, MasksCredentials) {
    // Built at run time, so that secret scanners do not flag this file.
    const QString body(24, u'a');
    for (const QString& secret : {"sk-" + body, "ghp_" + body, "AKIA" + QString(16, u'B'), "xai-" + body, "AIza" + QString(35, u'c')}) {
        const QString text = QStringLiteral("before %1 after").arg(secret);
        EXPECT_EQ(redactSecrets(text), QString("before [REDACTED] after"));
        EXPECT_TRUE(containsSecret(text));
    }
    EXPECT_EQ(redactSecrets("OPENAI_API_KEY=abcdef1234567890"), QString("OPENAI_API_KEY=[REDACTED]"));
    EXPECT_EQ(redactSecrets("Authorization: Bearer abcdefghijklmnop1234"), QString("Authorization: Bearer [REDACTED]"));
    EXPECT_EQ(redactSecrets("https://user:hunter2@host/x"), QString("https://user:[REDACTED]@host/x"));
    EXPECT_FALSE(redactSecrets("-----BEGIN RSA PRIVATE KEY-----\nabc\n-----END RSA PRIVATE KEY-----").contains("abc"));
}

TEST(Redactor, KeepsOrdinaryTextAndIsIdempotent) {
    for (const char* text : {"the token count is 1234", "task-force", "see https://example.com/a@b", R"({"url":"https://a.b:1","mail":"x@y.z"})"})
        EXPECT_EQ(redactSecrets(text), QString(text));
    const QString once = redactSecrets("API_KEY=abcdef1234567890");
    EXPECT_EQ(redactSecrets(once), once);
}

TEST(Jsonc, ParsesCommentsAndTrailingCommas) {
    const auto object = jsonc::parse("// head\n{ \"a\": 1, /* x */ \"url\": \"http://x//y\", \"list\": [1, 2,], }");
    ASSERT_OK(object);
    EXPECT_EQ(object->value("url").toString(), QString("http://x//y"));
    EXPECT_EQ(object->value("list").toArray().size(), 2);
    EXPECT_ERROR(jsonc::parse("{ \"a\": }"), ErrorCode::Parse);
    EXPECT_ERROR(jsonc::parse("[1]"), ErrorCode::Parse);
}

TEST(Jsonc, ReplacesOneMemberAndKeepsTheRest) {
    const QByteArray text = "{\n    // keep me\n    \"z\": {\"deep\": [1, {\"a\": 2}]},\n    \"a\": true // tail\n}\n";
    const auto updated = jsonc::setMember(text, "z", 5);
    ASSERT_OK(updated);
    EXPECT_EQ(*updated, QByteArray("{\n    // keep me\n    \"z\": 5,\n    \"a\": true // tail\n}\n"));
}

TEST(Jsonc, AddsAndRemovesMembers) {
    QByteArray text = "{\n    \"a\": 1\n}\n";
    text = *jsonc::setMember(text, "b", QJsonObject{{"c", 2}});
    EXPECT_EQ(jsonc::parse(text)->value("b").toObject().value("c").toInt(), 2);
    EXPECT_EQ(*jsonc::setMember(text, "b", QJsonValue(QJsonValue::Undefined)), QByteArray("{\n    \"a\": 1\n}\n"));
    const auto last = jsonc::setMember("{\"a\": 1, \"b\": 2}", "a", QJsonValue(QJsonValue::Undefined));
    EXPECT_EQ(jsonc::parse(*last)->keys(), QStringList{"b"});
    EXPECT_EQ(jsonc::parse(*jsonc::setMember("", "k", "v"))->value("k").toString(), QString("v"));
    EXPECT_EQ(jsonc::parse(*jsonc::setMember("{}", "k", "v"))->value("k").toString(), QString("v"));
    EXPECT_EQ(jsonc::parse(*jsonc::setMember("{\"a\":1,}", "k", "v"))->size(), 2);
}

class FileTest : public HomeTest {};

TEST_F(FileTest, WritesAtomicallyAndCreatesDirectories) {
    ASSERT_OK(writeFile(home("a/b/c.txt"), "hello", true));
    EXPECT_EQ(get("a/b/c.txt"), QByteArray("hello"));
    EXPECT_FALSE(QFileInfo(home("a/b/c.txt")).permissions() & QFile::ReadGroup);
    EXPECT_ERROR(readFile(home("missing")), ErrorCode::NotFound);
    EXPECT_ERROR(readFile(home("a/b/c.txt"), 3), ErrorCode::Io);
}

TEST_F(FileTest, FollowsSymbolicLinks) {
    put("dotfiles/settings.json", "{}");
    ASSERT_TRUE(QFile::link(home("dotfiles/settings.json"), home("link.json")));
    ASSERT_OK(writeFile(home("link.json"), "{\"a\":1}"));
    EXPECT_TRUE(QFileInfo(home("link.json")).isSymLink());
    EXPECT_EQ(get("dotfiles/settings.json"), QByteArray("{\"a\":1}"));
}

TEST_F(FileTest, UpdatesJsonWithCommentsInPlace) {
    put("s.json", "{\n  // note\n  \"a\": 1\n}\n");
    ASSERT_OK(jsonc::updateFile(home("s.json"), "a", 2));
    EXPECT_EQ(get("s.json"), QByteArray("{\n  // note\n  \"a\": 2\n}\n"));
    put("bad.json", "{ nope");
    EXPECT_ERROR(jsonc::updateFile(home("bad.json"), "a", 2), ErrorCode::Parse);
    EXPECT_EQ(get("bad.json"), QByteArray("{ nope"));
}

TEST_F(FileTest, SettingsRoundTripAndValidation) {
    Settings settings;
    settings.profile = "enterprise";
    settings.language = "fr";
    settings.browser = "firefox";
    settings.updateIntervalHours = 48;
    settings.repositories = {"/a", "/b"};
    ASSERT_OK(settings.save(paths.settingsFile()));
    const auto loaded = Settings::load(paths.settingsFile());
    ASSERT_OK(loaded);
    EXPECT_EQ(loaded->toJson(), settings.toJson());
    EXPECT_EQ(loaded->browser, QString("firefox"));
    const Settings odd = Settings::fromJson({{"theme", "pink"}, {"updateIntervalHours", 0}, {"defaultInstallMode", "root"}});
    EXPECT_EQ(odd.theme, QString("system"));
    EXPECT_EQ(odd.updateIntervalHours, 1);
    EXPECT_EQ(odd.defaultInstallMode, QString("isolated"));
    put("future.json", R"({"schema": 99})");
    EXPECT_ERROR(Settings::load(home("future.json")), ErrorCode::Unsupported);
    ASSERT_OK(Settings::load(home("none.json")));
}

TEST_F(FileTest, ShellQuotingSurvivesTheShell) {
    EXPECT_EQ(shellQuote("plain-1.0/x"), QString("plain-1.0/x"));
    EXPECT_EQ(shellQuote(""), QString("''"));
    ProcessRunner runner;
    for (const QString& nasty : {QString("a b"), QString("it's"), QString("$(id) `id` \"q\" \\ ;&|"), QString("line\nbreak")}) {
        const auto output = runner.run({"sh", {"-c", "printf %s " + shellQuote(nasty)}});
        ASSERT_OK(output);
        EXPECT_EQ(output->standardOutput, nasty);
    }
}

TEST_F(FileTest, AuditChainDetectsTampering) {
    AuditLog log(home("audit.jsonl"));
    log.record("install", "codex", {}, "isolated");
    log.record("run", "codex", fail(ErrorCode::NotFound, "missing sk-abcdefghijklmnopqrstuv"));
    const auto entries = log.entries();
    ASSERT_OK(entries);
    ASSERT_EQ(entries->size(), 2u);
    EXPECT_EQ((*entries)[1].outcome, QString("not-found"));
    EXPECT_FALSE((*entries)[1].detail.contains("sk-abc"));
    EXPECT_EQ(*log.verify(), -1);
    ASSERT_OK(writeFile(home("audit.jsonl"), get("audit.jsonl").replace("isolated", "global")));
    EXPECT_EQ(*log.verify(), 0);
    ASSERT_OK(log.exportCsv(home("a.csv")));
    EXPECT_TRUE(get("a.csv").startsWith("timestamp,"));
}

TEST(Audit, CsvNeutralisesFormulas) {
    EXPECT_EQ(csvField("=1+1"), QString("\"'=1+1\""));
    EXPECT_EQ(csvField("a\"b"), QString("\"a\"\"b\""));
}

TEST_F(FileTest, LoggerRedactsAndFilters) {
    Logger::instance().open(home("log/aam.log"));
    logInfo("test", "key sk-abcdefghijklmnopqrstuv\nsecond line");
    Logger::instance().log(Logger::Level::Debug, "test", "hidden");
    const QByteArray text = get("log/aam.log");
    EXPECT_TRUE(text.contains("[REDACTED] | second line"));
    EXPECT_FALSE(text.contains("hidden"));
    Logger::instance().open({});
}

TEST(Error, DescribesEverything) {
    const Error error{ErrorCode::Timeout, "Too slow", "a\n b", "Retry"};
    EXPECT_EQ(error.describe(), QString("[timeout] Too slow (a b) - Retry"));
}

TEST(PathsTest, IgnoresRelativeXdgValues) {
    qputenv("XDG_CONFIG_HOME", "relative");
    qputenv("XDG_DATA_HOME", "/abs");
    const Paths paths = Paths::forCurrentUser();
    qunsetenv("XDG_CONFIG_HOME");
    qunsetenv("XDG_DATA_HOME");
    EXPECT_TRUE(paths.config.endsWith("/.config/ai-agent-manager"));
    EXPECT_EQ(paths.data, QString("/abs/ai-agent-manager"));
}
