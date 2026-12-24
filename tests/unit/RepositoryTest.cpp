// SPDX-License-Identifier: MIT
#include "TestSupport.h"
#include "announce/Announcer.h"
#include "core/Jsonc.h"
#include "editor/DocumentStore.h"
#include "repo/McpManager.h"
#include "repo/RepoConfigurator.h"

#include <algorithm>

using namespace aam;
using namespace aam::test;

/// Uses the real git and sh on a temporary repository.
class RepoTest : public HomeTest {
protected:
    void SetUp() override {
        HomeTest::SetUp();
        qputenv("GIT_CONFIG_GLOBAL", "/dev/null");
        qputenv("GIT_CONFIG_SYSTEM", "/dev/null");
        repo = home("project");
        QDir().mkpath(repo);
        git({"init", "-q", "-b", "main"});
        git({"config", "user.email", "test@example.com"});
        git({"config", "user.name", "Test"});
        hooks = std::make_unique<HookManager>(catalog, runner, paths);
    }
    ProcessOutput git(QStringList arguments) {
        Command command{"git", QStringList{"-C", repo} + arguments};
        return runner.run(command).value_or(ProcessOutput{-1, {}, "cannot run git"});
    }
    static Hook claudeHook(const QString& command = "echo hi") { return {"claude-code", "PreToolUse", "Bash", command, 30, true, "test"}; }

    ProcessRunner runner;
    QString repo;
    std::unique_ptr<HookManager> hooks;
};

TEST_F(RepoTest, HookLifecycleKeepsForeignSettings) {
    put("project/.claude/settings.json", R"({
    // team settings
    "model": "opus",
    "hooks": {"PreToolUse": [{"matcher": "Bash", "hooks": [{"type": "command", "command": "existing"}, {"type": "prompt", "prompt": "p"}]}]}
})");
    ASSERT_OK(hooks->add(repo, claudeHook()));
    auto list = hooks->list(repo);
    ASSERT_OK(list);
    ASSERT_EQ(list->size(), 2u);
    EXPECT_ERROR(hooks->add(repo, claudeHook()), ErrorCode::AlreadyExists);

    ASSERT_OK(hooks->setEnabled(repo, claudeHook(), false));
    EXPECT_FALSE(get("project/.claude/settings.json").contains("echo hi"));
    EXPECT_TRUE(get("project/.aam/hooks.json").contains("echo hi"));
    list = hooks->list(repo);
    const auto parked = std::ranges::find(*list, false, &Hook::enabled);
    ASSERT_NE(parked, list->end());

    ASSERT_OK(hooks->setEnabled(repo, *parked, true));
    EXPECT_TRUE(get("project/.claude/settings.json").contains("echo hi"));
    ASSERT_OK(hooks->remove(repo, claudeHook()));
    const QByteArray text = get("project/.claude/settings.json");
    EXPECT_TRUE(text.contains("// team settings"));
    EXPECT_TRUE(text.contains("existing"));
    EXPECT_TRUE(text.contains("prompt"));
    EXPECT_ERROR(hooks->remove(repo, claudeHook()), ErrorCode::NotFound);
}

TEST_F(RepoTest, FlatDialectAndTimeoutUnits) {
    ASSERT_OK(hooks->add(repo, {"copilot-cli", "preToolUse", {}, "check", 12, true, {}}));
    ASSERT_OK(hooks->add(repo, {"gemini-cli", "BeforeTool", "run_shell_command", "check", 12, true, {}}));
    const auto copilot = readJsonObject(repo + "/.github/hooks/aam.json");
    ASSERT_OK(copilot);
    EXPECT_EQ(copilot->value("version").toInt(), 1);
    EXPECT_EQ(copilot->value("hooks").toObject().value("preToolUse").toArray()[0].toObject().value("timeoutSec").toInt(), 12);
    EXPECT_TRUE(get("project/.gemini/settings.json").contains("12000"));
    const auto list = hooks->list(repo);
    ASSERT_OK(list);
    for (const Hook& hook : *list)
        EXPECT_EQ(hook.timeoutSeconds, 12);
}

TEST_F(RepoTest, ValidatesHooks) {
    EXPECT_ERROR(hooks->add(repo, {"claude-code", "NoSuchEvent", {}, "x", 1, true, {}}), ErrorCode::InvalidArgument);
    EXPECT_ERROR(hooks->add(repo, {"mistral-vibe", "PreToolUse", {}, "x", 1, true, {}}), ErrorCode::Unsupported);
    EXPECT_ERROR(hooks->add(repo, claudeHook("  ")), ErrorCode::InvalidArgument);
    EXPECT_ERROR(hooks->add({}, {Hook::kGit, "pre-commit", {}, "true", 1, true, {}}), ErrorCode::InvalidArgument);
    // A failed replacement leaves the original in place.
    ASSERT_OK(hooks->add(repo, claudeHook()));
    EXPECT_ERROR(hooks->replace(repo, claudeHook(), claudeHook("")), ErrorCode::InvalidArgument);
    EXPECT_EQ(hooks->list(repo)->size(), 1u);
}

TEST_F(RepoTest, GitHooksRunReceiveArgumentsAndChain) {
    makeExecutable(repo + "/.git/hooks/pre-commit", "#!/bin/sh\necho native >> \"$(git rev-parse --show-toplevel)/log\"\n");
    ASSERT_OK(hooks->add(repo, {Hook::kGit, "pre-commit", {}, "echo 'managed one' >> log", 10, true, {}}));
    ASSERT_OK(hooks->add(repo, {Hook::kGit, "commit-msg", {}, "cat \"$1\" >> log", 10, true, {}}));
    EXPECT_TRUE(hooks->gitHooksActive(repo));
    put("project/a.txt", "a");
    git({"add", "a.txt"});
    EXPECT_EQ(git({"commit", "-qm", "feat: one"}).exitCode, 0);
    EXPECT_EQ(get("project/log"), QByteArray("native\nmanaged one\nfeat: one\n"));

    ASSERT_OK(hooks->add(repo, {Hook::kGit, "pre-commit", {}, "exit 7", 10, true, {}}));
    put("project/a.txt", "b");
    EXPECT_NE(git({"commit", "-qam", "feat: two"}).exitCode, 0);
}

TEST_F(RepoTest, GitHooksDeployOnAnotherClone) {
    ASSERT_OK(hooks->add(repo, {Hook::kGit, "pre-commit", {}, "true", 10, true, {}}));
    git({"config", "--unset", "core.hooksPath"}); // State of a fresh clone.
    EXPECT_FALSE(hooks->gitHooksActive(repo));
    ASSERT_OK(hooks->deployGitHooks(repo));
    EXPECT_TRUE(hooks->gitHooksActive(repo));
    ASSERT_OK(hooks->remove(repo, hooks->list(repo)->front()));
    EXPECT_FALSE(hooks->gitHooksActive(repo));
}

TEST_F(RepoTest, RespectsAnotherHookManager) {
    git({"config", "core.hooksPath", ".husky"});
    EXPECT_ERROR(hooks->add(repo, {Hook::kGit, "pre-commit", {}, "true", 10, true, {}}), ErrorCode::AlreadyExists);
    EXPECT_EQ(git({"config", "core.hooksPath"}).standardOutput.trimmed(), QString(".husky"));
}

TEST_F(RepoTest, ImportedHooksAreDisabled) {
    ASSERT_OK(hooks->add(repo, claudeHook()));
    const auto exported = hooks->exportHooks(repo);
    ASSERT_OK(exported);
    const QString other = home("other");
    QDir().mkpath(other);
    EXPECT_EQ(*hooks->importHooks(other, *exported), 1);
    EXPECT_EQ(*hooks->importHooks(other, *exported), 0);
    EXPECT_FALSE(hooks->list(other)->front().enabled);
    EXPECT_FALSE(QFileInfo::exists(other + "/.claude/settings.json"));
    EXPECT_ERROR(hooks->importHooks(other, {}), ErrorCode::Parse);
}

TEST_F(RepoTest, TestsAHookWithASampleEvent) {
    const auto output = hooks->test(repo, claudeHook("cat"), {});
    ASSERT_OK(output);
    EXPECT_TRUE(output->standardOutput.contains("\"tool_name\":\"Bash\""));
}

TEST_F(RepoTest, ScansAndScores) {
    put("project/CMakeLists.txt", "project(x)");
    put("project/src/main.cpp", QByteArray(900, 'x'));
    put("project/tools/a.py", QByteArray(100, 'x'));
    put("project/tests/test_a.cpp", "");
    put("project/node_modules/x.js", QByteArray(9000, 'x'));
    put("project/.gitignore", "node_modules/\n");
    put("project/.gitlab-ci.yml", "");
    git({"remote", "add", "origin", "https://user:secretpass@host/x.git"});
    const RepoScanner scanner(catalog, runner);
    const auto report = scanner.scan(repo + "/src", {});
    ASSERT_OK(report);
    EXPECT_EQ(report->languages.front().first, QString("C++"));
    EXPECT_NEAR(report->languages.front().second, 90.0, 0.1);
    EXPECT_EQ(report->buildSystems, QStringList{"CMake"});
    EXPECT_EQ(report->ci, QStringList{"GitLab CI"});
    EXPECT_FALSE(report->remote.contains("secretpass"));
    EXPECT_TRUE(report->testCommand.startsWith("ctest"));
    const int before = report->score();
    put("project/AGENTS.md", "x");
    EXPECT_GT(scanner.scan(repo, {})->score(), before);
    EXPECT_ERROR(scanner.scan(home(), {}), ErrorCode::InvalidArgument);
}

class AnnouncerTest : public RepoTest {
protected:
    void SetUp() override {
        RepoTest::SetUp();
        announcer = std::make_unique<Announcer>(Announcer::Services{catalog, fake, http, *hooks, settings, system}, paths);
        fake.executables = {{"aamctl", "/usr/bin/aamctl"}, {"paplay", "/usr/bin/paplay"}, {"espeak-ng", "/usr/bin/espeak-ng"}};
        fake.handler = [this](const Command& command) -> Result<ProcessOutput> {
            // Every engine writes the file that it was asked for, and reads the text from a file.
            for (const QString& argument : command.arguments) {
                if (argument.endsWith(".wav") && !QFileInfo::exists(argument)) (void)writeFile(argument, QByteArray(100, 'w'));
                if (argument.endsWith("text.txt")) spoken = QString::fromUtf8(readFile(argument).value_or(QByteArray())).trimmed();
            }
            return ProcessOutput{};
        };
    }
    FakeRunner fake;
    FakeHttp http;
    Settings settings;
    SystemInfo system;
    QString spoken;
    std::unique_ptr<Announcer> announcer;
};

TEST_F(AnnouncerTest, CommandsAreReadBack) {
    for (const Announcement& a : {Announcement{AnnouncementKind::Sound, "codex", {}, {}}, Announcement{AnnouncementKind::Speech, "claude-code", {}, {}},
                                  Announcement{AnnouncementKind::Speech, "claude-code", "zh-Hant", "piper", {"agent", "session"}}}) {
        const auto parsed = Announcer::parse(Announcer::command(a));
        ASSERT_TRUE(parsed.has_value()) << Announcer::command(a).toStdString();
        EXPECT_EQ(*parsed, a);
        EXPECT_EQ(*Announcer::parse(Announcer::command(a, "/opt/my apps/aamctl")), a);
    }
    const Announcement phraseOnly{AnnouncementKind::Speech, "codex", {}, {}, {}};
    EXPECT_EQ(*Announcer::parse(Announcer::command(phraseOnly)), phraseOnly);
    EXPECT_FALSE(Announcer::parse("echo done").has_value());
    // Exit code 2 or a text would disturb the agent, even where the program is missing.
    const auto output = runner.run({"sh", {"-c", Announcer::command(phraseOnly, "/nowhere/aamctl")}});
    ASSERT_OK(output);
    EXPECT_EQ(output->exitCode, 0);
    EXPECT_TRUE((output->standardOutput + output->standardError).isEmpty());
}

TEST_F(AnnouncerTest, ConfiguresEachAgentAndScopeApart) {
    ASSERT_OK(hooks->add(repo, {"claude-code", "Stop", {}, "make test", 60, true, {}}));
    const Announcement sound{AnnouncementKind::Sound, "claude-code", {}, {}}, voice{AnnouncementKind::Speech, "claude-code", "fr", "piper"};
    ASSERT_OK(announcer->configure(repo, "claude-code", {sound, voice}));
    ASSERT_OK(announcer->configure(repo, "claude-code", {sound, voice})); // Nothing is added twice.
    EXPECT_EQ(announcer->configured(repo)->size(), 2u);
    EXPECT_TRUE(announcer->configured({})->empty());
    for (const char* agent : {"gemini-cli", "codex", "qwen-code", "copilot-cli"}) {
        ASSERT_OK(announcer->configure({}, agent, {{AnnouncementKind::Notification, agent, {}, {}}}));
        EXPECT_FALSE(Announcer::endEvent(product(agent)).isEmpty());
    }
    EXPECT_EQ(announcer->configured({})->size(), 4u);
    EXPECT_TRUE(get(".gemini/settings.json").contains("AfterAgent"));

    Announcement german = voice;
    german.language = "de";
    ASSERT_OK(announcer->configure(repo, "claude-code", {german}));
    ASSERT_EQ(announcer->configured(repo)->size(), 1u);
    EXPECT_EQ(announcer->configured(repo)->front().language, QString("de"));
    ASSERT_OK(announcer->configure(repo, "claude-code", {}));
    ASSERT_EQ(hooks->list(repo)->size(), 1u); // The hook of the user stays.
    EXPECT_EQ(hooks->list(repo)->front().command, QString("make test"));
    EXPECT_ERROR(announcer->configure({}, "mistral-vibe", {}), ErrorCode::Unsupported);
}

TEST_F(AnnouncerTest, SummarizesTheAnswer) {
    EXPECT_EQ(Announcer::summary("## Done\n\nThe **parser** of `main.cpp` works in version 1.2. All tests pass!\n```cpp\nint x;\n```\n| a | b |\n- See [the guide](https://x.y/z)"),
              QString("The parser of main.cpp works in version 1.2. All tests pass! See the guide."));
    const QString longText = Announcer::summary("First sentence. " + QString("word ").repeated(100));
    EXPECT_EQ(longText, QString("First sentence."));
    const QString cut = Announcer::summary(QString("word ").repeated(100));
    EXPECT_LE(cut.size(), 201);
    EXPECT_TRUE(cut.endsWith(u'…'));
    EXPECT_FALSE(Announcer::summary("The key is sk-ant-" + QString(40, u'a')).contains("aaaa"));
    EXPECT_TRUE(Announcer::summary({}).isEmpty());
}

TEST_F(AnnouncerTest, SaysTheChosenParts) {
    put("t.jsonl", R"({"type":"user","sessionId":"s1","timestamp":"2026-01-01T10:00:00.000Z","message":{"role":"user","content":"x"}}
{"type":"assistant","sessionId":"s1","timestamp":"2026-01-01T10:01:00.000Z","message":{"id":"m","model":"o","content":[{"type":"text","text":"Read from the journal"}]}}
{"type":"ai-title","sessionId":"s1","aiTitle":"Corriger le panier"}
)");
    QJsonObject event{{"session_id", "s1"}, {"transcript_path", home("t.jsonl")}, {"cwd", "/work/boutique"}, {"last_assistant_message", "Les tests passent."}};
    Announcement voice{AnnouncementKind::Speech, "claude-code", "fr", {}, Announcer::allParts()};
    ASSERT_OK(announcer->announce(voice, event, {}));
    EXPECT_EQ(spoken, QString("Tâche terminée. Claude Code. Projet boutique. Session: Corriger le panier. Les tests passent."));
    EXPECT_TRUE(fake.ran("espeak-ng"));
    EXPECT_TRUE(fake.ran("paplay"));
    for (const Command& command : fake.commands) EXPECT_FALSE(command.display().contains("tests passent")); // Not in the process list.

    voice.parts.clear();
    ASSERT_OK(announcer->announce(voice, event, {}));
    EXPECT_EQ(spoken, QString("Tâche terminée."));
    voice.parts = {"summary"};
    event.remove("last_assistant_message"); // Copilot does not give it.
    ASSERT_OK(announcer->announce(voice, event, {}));
    EXPECT_EQ(spoken, QString("Tâche terminée. Read from the journal."));
}

TEST_F(AnnouncerTest, FallsBackToAnInstalledEngine) {
    const Announcement voice{AnnouncementKind::Speech, "codex", "fr", "piper"};
    EXPECT_EQ(announcer->status("piper", "fr"), Announcer::Engine::Installable);
    EXPECT_EQ(announcer->status("kokoro", "de"), Announcer::Engine::Unsupported);
    ASSERT_OK(announcer->announce(voice, {}, {}));
    EXPECT_FALSE(fake.ran("piper_tts"));
    makeExecutable(paths.data + "/speech/piper/bin/python");
    put(".local/share/ai-agent-manager/speech/voices/fr_FR-siwis-medium.onnx", "x");
    EXPECT_EQ(announcer->status("piper", "fr"), Announcer::Engine::Ready);
    EXPECT_EQ(announcer->status("piper", "de"), Announcer::Engine::Installable);
    ASSERT_OK(announcer->announce(voice, {}, {}));
    EXPECT_TRUE(fake.ran("piper_tts"));
    fake.executables.clear();
    EXPECT_ERROR(announcer->announce({AnnouncementKind::Speech, "codex", "de", {}}, {}, {}), ErrorCode::DependencyMissing);
    EXPECT_ERROR(announcer->announce({AnnouncementKind::Sound, "codex", {}, {}}, {}, {}), ErrorCode::DependencyMissing);
}

TEST_F(AnnouncerTest, NotifiesAndAnnouncesOnce) {
    const Announcement notice{AnnouncementKind::Notification, "codex", {}, {}};
    ASSERT_OK(announcer->announce(notice, {{"cwd", "/work/shop"}, {"last_assistant_message", "a < b"}}, {}));
    EXPECT_EQ(fake.commands.back().arguments.mid(3), (QStringList{"Task completed – Codex CLI – shop", "a &lt; b."}));
    const QJsonObject event{{"session_id", "s1"}};
    EXPECT_FALSE(announcer->alreadyAnnounced(notice, event));
    EXPECT_TRUE(announcer->alreadyAnnounced(notice, event)); // Computer and repository ask for the same.
    EXPECT_FALSE(announcer->alreadyAnnounced({AnnouncementKind::Sound, "codex", {}, {}}, event));
    EXPECT_FALSE(announcer->alreadyAnnounced(notice, {{"session_id", "s2"}}));
}

class SetupTest : public RepoTest {
protected:
    Result<SetupPlan> plan(const QStringList& features, const QStringList& agents = {"claude-code", "gemini-cli", "copilot-cli"}) {
        put("project/Makefile", "test:\n\ttrue\n");
        put("project/tests/test_x.sh", "");
        return RepoConfigurator(catalog, *hooks).plan(*RepoScanner(catalog, runner).scan(repo, {}), features, agents);
    }
};

TEST_F(SetupTest, EveryFeatureAppliesAndIsIdempotent) {
    QStringList all;
    for (const SetupFeature& feature : RepoConfigurator::features())
        all << feature.id;
    RepoConfigurator configurator(catalog, *hooks);
    const auto first = plan(all);
    ASSERT_OK(first);
    ASSERT_OK(configurator.apply(repo, *first));
    EXPECT_TRUE(get("project/AGENTS.md").contains("`make test`"));
    EXPECT_EQ(get("project/CLAUDE.md"), QByteArray("@AGENTS.md\n"));
    EXPECT_TRUE(jsonc::parse(get("project/.claude/settings.json"))->contains("permissions"));
    EXPECT_TRUE(jsonc::parse(get("project/.claude/settings.json"))->contains("hooks"));
    EXPECT_TRUE(DocumentStore::validate(DocumentKind::Skill, repo + "/.claude/skills/code-review/SKILL.md", get("project/.claude/skills/code-review/SKILL.md")).empty());
    const auto second = plan(all);
    ASSERT_OK(second);
    EXPECT_TRUE(second->files.empty()) << second->files.front().path.toStdString();
    EXPECT_TRUE(second->hooks.empty());
}

TEST_F(SetupTest, NeverOverwritesExistingInstructions) {
    put("project/CLAUDE.md", "mine");
    const auto result = plan({"instructions"});
    ASSERT_OK(result);
    ASSERT_OK(RepoConfigurator(catalog, *hooks).apply(repo, *result));
    EXPECT_EQ(get("project/CLAUDE.md"), QByteArray("mine"));
    EXPECT_FALSE(result->notes.isEmpty());
}

TEST_F(SetupTest, ConcurrentEditCancelsEverything) {
    const auto result = plan({"instructions", "gitignore"});
    ASSERT_OK(result);
    put("project/.gitignore", "changed meanwhile\n");
    EXPECT_ERROR(RepoConfigurator(catalog, *hooks).apply(repo, *result), ErrorCode::AlreadyExists);
    EXPECT_FALSE(QFileInfo::exists(repo + "/AGENTS.md"));
    EXPECT_EQ(get("project/.gitignore"), QByteArray("changed meanwhile\n"));
}

TEST_F(SetupTest, SecretAndMessageHooksWork) {
    const auto result = plan({"git-secrets", "git-conventional"});
    ASSERT_OK(result);
    ASSERT_OK(RepoConfigurator(catalog, *hooks).apply(repo, *result));
    put("project/key.txt", "token = AKIA" + QByteArray(16, 'Z'));
    git({"add", "key.txt"});
    EXPECT_NE(git({"commit", "-qm", "feat: leak"}).exitCode, 0);
    put("project/key.txt", "nothing");
    git({"add", "key.txt"});
    EXPECT_NE(git({"commit", "-qm", "bad message"}).exitCode, 0);
    const auto good = git({"commit", "-qm", "feat(core): good"});
    EXPECT_EQ(good.exitCode, 0) << good.standardError.toStdString();
}

TEST_F(SetupTest, GuardBlocksDestructiveCommands) {
    const auto result = plan({"guard"}, {"claude-code"});
    ASSERT_OK(result);
    ASSERT_EQ(result->hooks.size(), 1u);
    const auto exitCode = [&](const QByteArray& command) {
        Command run{"sh", {"-c", result->hooks[0].command}};
        run.input = "{\"tool_input\":{\"command\":\"" + command + "\"}}";
        return runner.run(run)->exitCode;
    };
    for (const char* bad : {"rm -rf /", "rm -rf ~", "sudo rm -fr / --no-preserve-root", "git push --force origin main", "git push -f", "mkfs.ext4 /dev/sda1", "dd if=x of=/dev/sda"})
        EXPECT_EQ(exitCode(bad), 2) << bad;
    for (const char* good : {"rm -rf /tmp/build", "rm -rf build", "git push origin main", "ls /", "git push origin feature-f"})
        EXPECT_EQ(exitCode(good), 0) << good;
}

TEST_F(HomeTest, McpServers) {
    Policy policy;
    policy.blockedMcpServers = {"evil"};
    McpManager mcp(policy, paths);
    const Product& claude = product("claude-code");
    put(".claude.json", R"({"oauthAccount": {"x": 1}, "mcpServers": {}})");
    ASSERT_OK(mcp.put(claude, {}, {"files", {{"command", "npx"}, {"args", QJsonArray{"-y", "server"}}}}));
    EXPECT_TRUE(get(".claude.json").contains("oauthAccount"));
    EXPECT_EQ(mcp.list(claude, {})->front().summary(), QString("npx -y server"));
    EXPECT_ERROR(mcp.put(claude, {}, {"evil", {{"command", "x"}}}), ErrorCode::PolicyViolation);
    EXPECT_ERROR(mcp.put(claude, {}, {"bad name", {{"command", "x"}}}), ErrorCode::InvalidArgument);
    EXPECT_ERROR(mcp.put(claude, {}, {"x", {{"url", "http://remote"}}}), ErrorCode::InvalidArgument);
    EXPECT_ERROR(mcp.put(claude, {}, {"x", {}}), ErrorCode::InvalidArgument);
    EXPECT_ERROR(mcp.put(claude, home("r"), {"x", {{"command", "x"}, {"env", QJsonObject{{"API_TOKEN", "sk-" + QString(24, u'a')}}}}}), ErrorCode::InvalidArgument);
    ASSERT_OK(mcp.put(claude, home("r"), {"web", {{"url", "https://mcp.example/x"}}}));
    ASSERT_OK(mcp.remove(claude, {}, "files"));
    EXPECT_ERROR(mcp.remove(claude, {}, "files"), ErrorCode::NotFound);
    EXPECT_ERROR(mcp.list(product("codex"), {}), ErrorCode::Unsupported);
}

TEST(DocumentValidation, Skills) {
    const auto errors = [](const QString& text) {
        int count = 0;
        for (const Diagnostic& d : DocumentStore::validate(DocumentKind::Skill, "/s/my-skill/SKILL.md", text)) count += d.error;
        return count;
    };
    EXPECT_EQ(errors(DocumentStore::skeleton(DocumentKind::Skill, "my-skill")), 0);
    EXPECT_EQ(errors("no front matter"), 1);
    EXPECT_EQ(errors("---\nname: my-skill\n"), 1);
    EXPECT_EQ(errors("---\nname: my-skill\n---\n"), 1);
    EXPECT_EQ(errors("---\nname: my-skill\ndescription: |\n  long\n  text\n\tbad tab\nnot yaml\n---\n"), 2);
    EXPECT_EQ(DocumentStore::validate(DocumentKind::Skill, "/s/other/SKILL.md", "---\nname: a\ndescription: b\n---\n```\n").size(), 2u);
    EXPECT_EQ(DocumentStore::validate(DocumentKind::Settings, "/x/settings.json", "{\n\n bad }").front().line, 3);
    EXPECT_TRUE(DocumentStore::validate(DocumentKind::Settings, "/x/config.toml", "a = 1").empty());
}

TEST_F(HomeTest, DocumentsSaveHistoryAndCopy) {
    DocumentStore store(catalog, paths);
    const Product& claude = product("claude-code");
    EXPECT_ERROR(store.create(&claude, DocumentKind::Skill, "../evil", {}), ErrorCode::InvalidArgument);
    EXPECT_ERROR(store.create(&claude, DocumentKind::Settings, "x", {}), ErrorCode::Unsupported);
    const auto document = store.create(&claude, DocumentKind::Skill, "review", {});
    ASSERT_OK(document);
    EXPECT_ERROR(store.save(*document, "broken"), ErrorCode::Parse);
    ASSERT_OK(store.save(*document, DocumentStore::skeleton(DocumentKind::Skill, "review")));
    ASSERT_OK(store.save(*document, "broken", true));
    ASSERT_EQ(store.history(document->path).size(), 1);
    put(".claude/skills/review/scripts/run.sh", "echo");
    const auto copy = store.copySkill(*document, &product("gemini-cli"), {});
    ASSERT_OK(copy);
    EXPECT_TRUE(QFileInfo::exists(home(".gemini/skills/review/scripts/run.sh")));
    EXPECT_ERROR(store.copySkill(*document, &product("gemini-cli"), {}), ErrorCode::AlreadyExists);
    const auto documents = store.list({home("project")});
    EXPECT_TRUE(std::ranges::any_of(documents, [](const Document& d) { return d.kind == DocumentKind::Skill && d.productId == "gemini-cli"; }));
    EXPECT_TRUE(std::ranges::any_of(documents, [&](const Document& d) { return d.path == home("project/CLAUDE.md") && !d.exists; }));
    ASSERT_OK(store.remove(*document));
    EXPECT_FALSE(QFileInfo::exists(document->path));
    EXPECT_EQ(store.history(document->path).size(), 2);
}

TEST(Diff, ReconstructsBothSides) {
    const QString before = "a\nb\nc\nd\ne";
    const QString after = "a\nx\nc\ne\nf";
    QStringList left, right;
    for (const DiffLine& line : diffLines(before, after)) {
        if (line.tag != u'+') left << line.text;
        if (line.tag != u'-') right << line.text;
    }
    EXPECT_EQ(left.join('\n'), before);
    EXPECT_EQ(right.join('\n'), after);
    for (const DiffLine& line : diffLines(before, before)) EXPECT_EQ(line.tag, QChar(u' '));
}
