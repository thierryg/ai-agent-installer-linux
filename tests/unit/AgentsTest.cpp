// SPDX-License-Identifier: MIT
#include "TestSupport.h"
#include "agents/SanityCheck.h"
#include "updates/UpdateManager.h"

using namespace aam;
using namespace aam::test;

TEST_F(HomeTest, CatalogDescribesEveryRequestedProvider) {
    for (const char* id : {"openai", "anthropic", "google", "microsoft", "aws", "meta", "xai", "mistral", "deepseek", "cohere", "ai21", "inflection", "moonshot", "zai", "minimax", "alibaba", "tencent", "bytedance", "naver", "github"}) {
        const Provider* provider = catalog.provider(id);
        ASSERT_NE(provider, nullptr) << id;
        EXPECT_TRUE(QFileInfo::exists(QStringLiteral(AAM_SOURCE_DIR "/assets/logos/") + provider->logo)) << id;
        for (const Product& item : provider->products)
            EXPECT_TRUE(item.isInstallable() || !item.install.note.isEmpty()) << item.id.toStdString() << " must explain why it is not installable";
    }
    EXPECT_GE(catalog.agents().size(), 7u);
    EXPECT_EQ(catalog.product("nope"), nullptr);
}

TEST(CatalogTest, RejectsDangerousEntries) {
    const auto parse = [](const QJsonObject& product) { return Catalog::parseProvider({{"id", "p"}, {"name", "P"}, {"products", QJsonArray{product}}}); };
    const QJsonObject base{{"id", "x"}, {"name", "X"}, {"type", "cli"}};
    const auto with = [&](const char* key, const QJsonValue& value) { QJsonObject o = base; o.insert(QLatin1String(key), value); return o; };
    ASSERT_OK(parse(base));
    EXPECT_ERROR(parse(with("install", QJsonObject{{"kind", "npm"}, {"package", "--registry=http://evil"}})), ErrorCode::Parse);
    EXPECT_ERROR(parse(with("install", QJsonObject{{"kind", "pypi"}, {"package", "a b"}})), ErrorCode::Parse);
    EXPECT_ERROR(parse(with("install", QJsonObject{{"kind", "curl"}})), ErrorCode::Parse);
    EXPECT_ERROR(parse(with("install", QJsonObject{{"kind", "npm"}, {"package", "a"}, {"binary", "../sh"}})), ErrorCode::Parse);
    EXPECT_ERROR(parse(with("files", QJsonObject{{"home", "../../etc"}})), ErrorCode::Parse);
    EXPECT_ERROR(parse(with("homepage", "http://x")), ErrorCode::Parse);
    EXPECT_ERROR(parse(with("type", "robot")), ErrorCode::Parse);
    EXPECT_ERROR(parse(with("auth", QJsonObject{{"testUrl", "http://x"}})), ErrorCode::Parse);
    EXPECT_ERROR(Catalog::parseProvider({{"id", "p"}, {"name", "P"}}), ErrorCode::Parse);
    EXPECT_ERROR(Catalog::load("/nonexistent"), ErrorCode::NotFound);
}

class AgentTest : public HomeTest {
protected:
    void SetUp() override {
        HomeTest::SetUp();
        makeExecutable(home("node/bin/node"));
        makeExecutable(home("node/bin/npm"));
        runner.executables = {{"node", home("node/bin/node")}, {"bwrap", "/usr/bin/bwrap"}, {"python3", "/usr/bin/python3"}, {"git", "/usr/bin/git"}, {"tar", "/usr/bin/tar"}};
        runner.handler = [this](const Command& c) { return answer(c); };
        build();
    }
    void build() {
        store = std::make_unique<InstallStore>(paths.installsFile());
        audit = std::make_unique<AuditLog>(paths.auditFile());
        auth = std::make_unique<AuthManager>(secrets, http, policy, paths.config + "/licenses.json");
        system.architecture = "x86_64";
        agents = std::make_unique<AgentManager>(AgentManager::Services{runner, http, *store, *auth, policy, *audit, settings}, paths, system);
    }
    /// Behaves like node, npm and the installed agent.
    Result<ProcessOutput> answer(const Command& c) {
        if (c.program.endsWith("/node"))
            return ProcessOutput{0, nodeVersion, {}};
        if (c.program.endsWith("/npm") && c.arguments.value(0) == u"install") {
            if (npmFails)
                return ProcessOutput{1, {}, "npm ERR! network"};
            const QString prefix = c.arguments[c.arguments.indexOf("--prefix") + 1];
            makeExecutable(prefix + "/node_modules/.bin/claude");
            makeExecutable(prefix + "/node_modules/.bin/codex");
            return ProcessOutput{0, "added 1 package\n", {}};
        }
        if (c.arguments == QStringList{"--version"})
            return agentVersion.isEmpty() ? ProcessOutput{1, {}, "crash"} : ProcessOutput{0, agentVersion, {}};
        return ProcessOutput{};
    }
    QString prefixOf(const char* id) { return (**store->find(QLatin1String(id))).prefix; }

    FakeRunner runner;
    FakeHttp http;
    MemorySecretStore secrets;
    Policy policy;
    Settings settings;
    SystemInfo system;
    std::unique_ptr<InstallStore> store;
    std::unique_ptr<AuditLog> audit;
    std::unique_ptr<AuthManager> auth;
    std::unique_ptr<AgentManager> agents;
    QString nodeVersion{"v24.1.0"};
    QString agentVersion{"2.1.0 (Claude Code)"};
    bool npmFails{false};
};

TEST_F(AgentTest, InstallsInUserModeWithLauncher) {
    ASSERT_OK(agents->install(product("claude-code"), {InstallMode::User, false, {}}, {}));
    const auto status = agents->status(product("claude-code"));
    ASSERT_OK(status);
    EXPECT_TRUE(status->installed);
    EXPECT_TRUE(status->managed);
    EXPECT_EQ(status->version, QString("2.1.0"));
    EXPECT_TRUE(QFileInfo(paths.userBinDir() + "/claude").isExecutable());
    EXPECT_TRUE(get(".local/bin/claude").contains("run claude-code -- \"$@\""));
    EXPECT_TRUE(runner.ran("@anthropic-ai/claude-code@latest"));
}

TEST_F(AgentTest, FailedInstallLeavesNothing) {
    npmFails = true;
    EXPECT_ERROR(agents->install(product("codex"), {InstallMode::User, false, {}}, {}), ErrorCode::ProcessFailed);
    EXPECT_TRUE(QDir(paths.agentDir("codex")).isEmpty());
    EXPECT_FALSE(QFileInfo::exists(paths.userBinDir() + "/codex"));
    EXPECT_FALSE(store->find("codex")->has_value());
    EXPECT_EQ(audit->entries()->back().outcome, QString("process-failed"));
}

TEST_F(AgentTest, FailedUpdateKeepsTheActiveVersion) {
    ASSERT_OK(agents->install(product("codex"), {InstallMode::User, false, {}}, {}));
    const QString before = prefixOf("codex");
    agentVersion.clear(); // The new version does not start.
    EXPECT_ERROR(agents->install(product("codex"), {InstallMode::User, false, {}}, {}), ErrorCode::ProcessFailed);
    EXPECT_EQ(prefixOf("codex"), before);
    EXPECT_TRUE(QFileInfo::exists(before));
    EXPECT_EQ(QDir(paths.agentDir("codex")).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), 1);
}

TEST_F(AgentTest, UpdateThenRollback) {
    ASSERT_OK(agents->install(product("codex"), {InstallMode::User, false, {}}, {}));
    const QString first = prefixOf("codex");
    EXPECT_ERROR(agents->rollback(product("codex")), ErrorCode::NotFound);
    agentVersion = "2.2.0";
    ASSERT_OK(agents->install(product("codex"), {InstallMode::User, false, {}}, {}));
    EXPECT_EQ(agents->status(product("codex"))->version, QString("2.2.0"));
    ASSERT_OK(agents->rollback(product("codex")));
    const auto status = agents->status(product("codex"));
    EXPECT_EQ(status->version, QString("2.1.0"));
    EXPECT_TRUE(status->binaryPath.startsWith(first));
    EXPECT_TRUE(status->installed);
}

TEST_F(AgentTest, KeepsOnlyOnePreviousVersion) {
    for (int i = 0; i < 4; ++i)
        ASSERT_OK(agents->install(product("codex"), {InstallMode::User, false, {}}, {}));
    EXPECT_EQ(QDir(paths.agentDir("codex")).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), 2);
}

TEST_F(AgentTest, NeverReplacesAForeignCommand) {
    makeExecutable(home(".local/bin/claude"), "#!/bin/sh\necho mine\n");
    EXPECT_ERROR(agents->install(product("claude-code"), {InstallMode::User, false, {}}, {}), ErrorCode::AlreadyExists);
    EXPECT_TRUE(get(".local/bin/claude").contains("mine"));
    EXPECT_ERROR(agents->uninstall(product("claude-code"), {}), ErrorCode::NotFound);
    EXPECT_TRUE(QFileInfo::exists(home(".local/bin/claude")));
}

TEST_F(AgentTest, DetectsExternalInstallations) {
    makeExecutable(home(".local/bin/claude"));
    const auto status = agents->status(product("claude-code"));
    ASSERT_OK(status);
    EXPECT_TRUE(status->installed);
    EXPECT_FALSE(status->managed);
    EXPECT_FALSE(status->installedAt.isEmpty());
    EXPECT_ERROR(agents->uninstall(product("claude-code"), {}), ErrorCode::NotFound);
}

TEST_F(AgentTest, UninstallOnlyDeletesItsOwnFiles) {
    ASSERT_OK(agents->install(product("codex"), {InstallMode::User, false, {}}, {}));
    auto record = **store->find("codex");
    put("precious.txt", "data");
    record.createdPaths << home("precious.txt") << home(".local/bin/../../precious.txt");
    ASSERT_OK(store->put(record));
    ASSERT_OK(agents->uninstall(product("codex"), {}));
    EXPECT_TRUE(QFileInfo::exists(home("precious.txt")));
    EXPECT_FALSE(QFileInfo::exists(paths.agentDir("codex")));
    EXPECT_FALSE(QFileInfo::exists(home(".local/bin/codex")));
}

TEST_F(AgentTest, RefusesInvalidRequests) {
    EXPECT_ERROR(agents->install(product("chatgpt"), {}, {}), ErrorCode::Unsupported);
    EXPECT_ERROR(agents->install(product("codex"), {InstallMode::User, false, "1.0; rm -rf /"}, {}), ErrorCode::InvalidArgument);
    ASSERT_OK(agents->install(product("codex"), {InstallMode::User, false, "1.2.3"}, {}));
    EXPECT_TRUE(runner.ran("@openai/codex@1.2.3"));
    EXPECT_ERROR(agents->install(product("codex"), {InstallMode::Isolated, false, {}}, {}), ErrorCode::AlreadyExists);
    EXPECT_ERROR(agents->install(product("claude-code"), {InstallMode::Global, false, {}}, {}), ErrorCode::Unsupported);
}

TEST_F(AgentTest, PolicyIsEnforced) {
    policy.blockedProducts = {"codex"};
    policy.minimumVersions = {{"claude-code", "3.0.0"}};
    EXPECT_ERROR(agents->install(product("codex"), {InstallMode::User, false, {}}, {}), ErrorCode::PolicyViolation);
    EXPECT_ERROR(agents->install(product("claude-code"), {InstallMode::User, false, {}}, {}), ErrorCode::PolicyViolation);
    EXPECT_FALSE(store->find("claude-code")->has_value());
}

TEST_F(AgentTest, LaunchInjectsTheKeyOnlyInApiKeyMode) {
    ASSERT_OK(agents->install(product("claude-code"), {InstallMode::User, false, {}}, {}));
    settings.httpProxy = "http://proxy:3128";
    settings.caBundle = "/etc/ca.pem";
    ASSERT_OK(auth->storeApiKey(product("claude-code"), " sk-test-key "));
    auto command = agents->launchCommand(product("claude-code"), {"--resume", "x"}, "/work");
    ASSERT_OK(command);
    EXPECT_EQ(command->environment.value("ANTHROPIC_API_KEY"), QString("sk-test-key"));
    EXPECT_EQ(command->environment.value("HTTPS_PROXY"), QString("http://proxy:3128"));
    EXPECT_EQ(command->environment.value("NODE_EXTRA_CA_CERTS"), QString("/etc/ca.pem"));
    EXPECT_FALSE(command->display().contains("sk-test-key"));
    ASSERT_OK(auth->setProfile(product("claude-code"), {"team", "ACME"}));
    command = agents->launchCommand(product("claude-code"), {}, "/work");
    EXPECT_FALSE(command->environment.contains("ANTHROPIC_API_KEY"));
    EXPECT_ERROR(agents->launchCommand(product("codex"), {}, "/"), ErrorCode::NotFound);
}

TEST_F(AgentTest, SandboxHidesTheHomeDirectory) {
    ASSERT_OK(agents->install(product("claude-code"), {InstallMode::User, true, {}}, {}));
    const auto command = agents->launchCommand(product("claude-code"), {}, home("project"));
    ASSERT_OK(command);
    EXPECT_EQ(command->program, QString("/usr/bin/bwrap"));
    const QString line = command->display();
    EXPECT_TRUE(line.contains("--tmpfs " + home()));
    EXPECT_TRUE(line.contains("--bind " + home("project")));
    EXPECT_LT(line.indexOf("--tmpfs " + home()), line.indexOf("--bind-try " + home(".claude")));
    const auto atHome = agents->launchCommand(product("claude-code"), {}, home());
    EXPECT_FALSE(atHome->display().contains("--bind " + home() + ' '));
}

TEST_F(AgentTest, MandatorySandboxBlocksOtherLaunches) {
    makeExecutable(home(".local/bin/claude"));
    policy.requireSandbox = true;
    EXPECT_ERROR(agents->launchCommand(product("claude-code"), {}, "/work"), ErrorCode::PolicyViolation);
}

TEST_F(AgentTest, ProvisionsNodeWhenTheSystemHasNone) {
    runner.executables.remove("node");
    http.documents = {{"https://nodejs.org/dist/index.json", R"([{"version":"v25.0.0","lts":false},{"version":"v24.2.0","lts":"X"},{"version":"v22.0.0","lts":"Y"}])"}};
    EXPECT_ERROR(agents->install(product("claude-code"), {InstallMode::Isolated, false, {}}, {}), ErrorCode::NotFound);
    EXPECT_EQ(http.requests.back().toString(), QString("https://nodejs.org/dist/v24.2.0/SHASUMS256.txt"));
    http.documents.insert("https://nodejs.org/dist/v24.2.0/SHASUMS256.txt", "abc  other-file\n");
    EXPECT_ERROR(agents->install(product("claude-code"), {InstallMode::Isolated, false, {}}, {}), ErrorCode::Integrity);
}

TEST(RuntimeTest, ReadsChecksums) {
    const QString digest(64, u'A');
    EXPECT_EQ(RuntimeProvider::checksumFor(digest + "  node.tar.xz\n", "node.tar.xz"), digest.toLower());
    EXPECT_EQ(RuntimeProvider::checksumFor("short  node.tar.xz\n", "node.tar.xz"), QString());
}

TEST_F(AgentTest, InstallStoreRejectsUnknownContent) {
    ASSERT_OK(writeFile(paths.installsFile(), R"({"schema":1,"installs":{"x":{"mode":"weird"}}})"));
    EXPECT_ERROR(store->all(), ErrorCode::Parse);
    ASSERT_OK(writeFile(paths.installsFile(), R"({"schema":9})"));
    EXPECT_ERROR(store->all(), ErrorCode::Unsupported);
}

TEST_F(AgentTest, AuthenticationLifecycle) {
    const Product& claude = product("claude-code");
    EXPECT_ERROR(auth->storeApiKey(claude, "a b"), ErrorCode::InvalidArgument);
    EXPECT_ERROR(auth->storeApiKey(product("claude"), "abc"), ErrorCode::Unsupported);
    EXPECT_ERROR(auth->setProfile(product("gemini-cli"), {"team", {}}), ErrorCode::Unsupported);
    EXPECT_ERROR(auth->verifyApiKey(claude, {}), ErrorCode::NotFound);
    ASSERT_OK(auth->storeApiKey(claude, "sk-1"));
    EXPECT_FALSE(readFile(paths.config + "/licenses.json")->contains("sk-1"));
    http.documents = {{"https://api.anthropic.com/v1/models", "{}"}};
    ASSERT_OK(auth->verifyApiKey(claude, {}));
    EXPECT_EQ(http.lastHeaders.value("x-api-key"), QByteArray("sk-1"));
    ASSERT_OK(auth->disconnect(claude));
    EXPECT_FALSE(*auth->hasApiKey(claude));
    EXPECT_TRUE(auth->profile(claude)->method.isEmpty());
    policy.allowedAuthMethods = {"enterprise"};
    EXPECT_ERROR(auth->storeApiKey(claude, "sk-1"), ErrorCode::PolicyViolation);
}

TEST(PolicyTest, MostRestrictiveRuleWins) {
    const Policy organisation = *Policy::fromJson({{"allowedProviders", QJsonArray{"anthropic", "mistral"}}, {"minimumVersions", QJsonObject{{"codex", "2.0"}}}, {"requireSandbox", true}});
    const Policy user = *Policy::fromJson({{"allowedProviders", QJsonArray{"openai", "mistral"}}, {"minimumVersions", QJsonObject{{"codex", "1.0"}}}, {"allowSessionExport", false}});
    const Policy merged = Policy::merge(organisation, user);
    EXPECT_EQ(merged.allowedProviders, QStringList{"mistral"});
    EXPECT_EQ(merged.minimumVersions.value("codex"), QString("2.0"));
    EXPECT_TRUE(merged.requireSandbox);
    EXPECT_ERROR(merged.checkSessionExport(), ErrorCode::PolicyViolation);
    Policy a, b;
    a.allowedProviders = {"x"};
    b.allowedProviders = {"y"};
    Product product;
    product.providerId = "z";
    EXPECT_ERROR(Policy::merge(a, b).checkProduct(product), ErrorCode::PolicyViolation); // Disjoint lists allow nothing.
    EXPECT_EQ(Policy::fromJson(merged.toJson())->toJson(), merged.toJson());
}

TEST(PolicyTest, RejectsMistakes) {
    EXPECT_ERROR(Policy::fromJson({{"alowedProviders", QJsonArray{}}}), ErrorCode::Parse);
    EXPECT_ERROR(Policy::fromJson({{"allowedProviders", "anthropic"}}), ErrorCode::Parse);
    EXPECT_ERROR(Policy::fromJson({{"requireSandbox", "yes"}}), ErrorCode::Parse);
    EXPECT_ERROR(Policy::fromJson({{"minimumVersions", QJsonObject{{"x", "new"}}}}), ErrorCode::Parse);
}

TEST_F(HomeTest, UnreadablePolicyIsNotIgnored) {
    put("policy.json", "{ broken");
    EXPECT_ERROR(Policy::load(home("policy.json"), home("none.json")), ErrorCode::Parse);
    ASSERT_OK(Policy::load(home("none.json"), home("none.json")));
}

TEST_F(AgentTest, FindsUpdates) {
    makeExecutable(home(".local/bin/claude"));
    http.documents = {{"https://registry.npmjs.org/-/package/", R"({"latest":"2.2.0","next":"2.3.0-beta.1"})"}};
    UpdateManager updates(http, *agents, settings);
    auto info = updates.check(product("claude-code"), {});
    ASSERT_OK(info);
    EXPECT_TRUE(info->updateAvailable);
    EXPECT_EQ(info->available, QString("2.2.0"));
    EXPECT_FALSE(info->managed);
    settings.channel = "prerelease";
    EXPECT_EQ(updates.check(product("claude-code"), {})->available, QString("2.3.0-beta.1"));
    agentVersion = "9.0.0";
    EXPECT_FALSE(updates.check(product("claude-code"), {})->updateAvailable);
    EXPECT_ERROR(updates.latestVersion(product("claude"), {}), ErrorCode::Unsupported);
}

TEST(Updates, SelectsVersions) {
    const QByteArray pypi = R"({"info":{"version":"1.0"},"releases":{"1.0":[{}],"2.0b1":[{}],"3.0":[]}})";
    EXPECT_EQ(*UpdateManager::selectVersion(InstallKind::Pypi, pypi, false), QString("1.0"));
    EXPECT_EQ(*UpdateManager::selectVersion(InstallKind::Pypi, pypi, true), QString("2.0b1"));
    EXPECT_ERROR(UpdateManager::selectVersion(InstallKind::Npm, "<html>", false), ErrorCode::Parse);
}

TEST(Updates, ExtractsChangelogSections) {
    const QString text = "# Changelog\n\n## 2.0.0\n- new\n\n## 1.5.0\n- mid\n\n## 1.0.0\n- old\n";
    EXPECT_EQ(UpdateManager::sectionsSince(text, "1.0.0"), QString("## 2.0.0\n- new\n\n## 1.5.0\n- mid"));
    EXPECT_EQ(UpdateManager::sectionsSince("free text", "1.0.0"), QString("free text"));
    const auto releases = UpdateManager::releasesSince(R"([{"tag_name":"v2.0.0","name":"Two","published_at":"2026-01-02T00:00:00Z","body":"b"},{"tag_name":"v3.0.0","prerelease":true},{"tag_name":"v1.0.0","body":"old"}])", "1.0.0");
    EXPECT_EQ(*releases, QString("## Two (2026-01-02)\n\nb"));
    EXPECT_ERROR(UpdateManager::releasesSince(R"({"message":"rate limited"})", "1"), ErrorCode::Parse);
}

TEST_F(AgentTest, SanityChecksReportProblems) {
    SanityChecker checker(runner, *agents, *auth, policy, paths);
    const auto severity = [](const std::vector<CheckResult>& results, const QString& check) {
        for (const CheckResult& r : results) if (r.check == check) return r.severity;
        return Severity::Info;
    };
    makeExecutable(home(".local/bin/claude"));
    put(".claude/settings.json", "{ broken");
    ASSERT_OK(auth->setProfile(product("claude-code"), {"api_key", {}}));
    auto results = checker.checkAgent(product("claude-code"));
    EXPECT_EQ(severity(results, "configuration"), Severity::Failure);
    EXPECT_EQ(severity(results, "credentials"), Severity::Failure);
    agentVersion.clear();
    EXPECT_EQ(severity(checker.checkAgent(product("claude-code")), "start"), Severity::Failure);
    runner.executables.remove("git");
    EXPECT_EQ(severity(checker.checkSystem(secrets), "git"), Severity::Failure);
    EXPECT_EQ(severity(checker.checkSystem(secrets), "keyring"), Severity::Ok);
    put("repo/.mcp.json", R"({"mcpServers":{"x":{"env":{"T":"ghp_abcdefghijklmnopqrstuvwxyz0123"}}}})");
    EXPECT_EQ(severity(checker.checkRepository(home("repo"), catalog), "secrets"), Severity::Failure);
}

TEST(NodeRuntime, DownloadsTheNewestLtsThenReusesIt) {
    QTemporaryDir root;
    const Paths paths = Paths::under(root.path());
    // A real archive, unpacked by the real tar, with a "node" that prints its version.
    const QString stem = "node-v24.3.0-linux-x64";
    const QString source = root.path() + "/source/" + stem + "/bin/";
    makeExecutable(source + "node", "#!/bin/sh\necho v24.3.0\n");
    makeExecutable(source + "npm");
    ProcessRunner runner;
    const QString archive = root.path() + "/node.tar.gz";
    ASSERT_OK(runner.runChecked({"tar", {"-czf", archive, "-C", root.path() + "/source", stem}}));
    FakeHttp http;
    const QByteArray digest(64, 'a');
    http.documents = {{"https://nodejs.org/dist/index.json", R"([{"version":"v25.1.0","lts":false},{"version":"v24.3.0","lts":"X"},{"version":"v22.9.0","lts":"Y"}])"},
                      {"https://nodejs.org/dist/v24.3.0/SHASUMS256.txt", digest + "  " + stem.toUtf8() + ".tar.gz\n"},
                      {"https://nodejs.org/dist/v24.3.0/node-", *readFile(archive)}};
    SystemInfo system;
    system.architecture = "x86_64";
    RuntimeProvider provider(runner, http, paths, system);
    const auto first = provider.node("22.0.0", false, {});
    ASSERT_OK(first);
    EXPECT_EQ(*first, paths.runtimesDir() + u'/' + stem + "/bin");
    const std::size_t requests = http.requests.size();
    EXPECT_EQ(provider.node("22.0.0", false, {}).value_or(QString()), *first);
    EXPECT_EQ(http.requests.size(), requests) << "the second call must not download again";
    EXPECT_ERROR(provider.node("30.0.0", false, {}), ErrorCode::NotFound);
    system.architecture = "riscv64";
    EXPECT_ERROR(RuntimeProvider(runner, http, Paths::under(root.path() + "/other"), system).node("22.0.0", false, {}), ErrorCode::Unsupported);
}
