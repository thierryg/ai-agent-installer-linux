// SPDX-License-Identifier: MIT
#include "repo/RepoConfigurator.h"

#include "agents/Transaction.h"
#include "announce/Announcer.h"
#include "core/FileUtil.h"
#include "core/Jsonc.h"

#include <QFileInfo>
#include <algorithm>

namespace aam {
namespace {

QString skill(const QString& name, const QString& description, const QString& body) {
    return QStringLiteral("---\nname: %1\ndescription: %2\n---\n\n%3").arg(name, description, body);
}

const QString kSecretScan = QStringLiteral(
    "if git diff --cached -U0 | grep -E '^\\+' | grep -qE "
    "'(sk-[A-Za-z0-9_-]{20,}|AKIA[A-Z0-9]{16}|gh[pousr]_[A-Za-z0-9]{30,}|-----BEGIN [A-Z ]*PRIVATE KEY-----)'; "
    "then echo 'Commit refused: a credential was detected in the staged changes.' >&2; exit 1; fi");
const QString kConventional = QStringLiteral(
    "head -n1 \"$1\" | grep -qE '^(feat|fix|docs|style|refactor|perf|test|build|ci|chore|revert)(\\([^)]+\\))?!?: .+|^(Merge|Revert) ' "
    "|| { echo 'Commit refused: use the form type(scope): summary.' >&2; exit 1; }");
/// Exit code 2 tells the agent that the action is blocked; the reason is read from stderr.
const QString kGuard = QStringLiteral(
    "if grep -qE 'rm -(rf|fr) +(/|~|\\$HOME)([ \"*]|$)|mkfs\\.|dd [^|]*of=/dev/|git push ([^\"]* )?(--force|-f)( |\"|$)'; "
    "then echo 'Blocked by the repository guard hook: destructive command.' >&2; exit 2; fi");

} // namespace

const std::vector<SetupFeature>& RepoConfigurator::features() {
    static const std::vector<SetupFeature> list = {
        {"instructions", "Instructions", "Agent instructions", "Writes AGENTS.md from the analysis (build, tests, layout) and links the file of each selected agent to it.", true},
        {"permissions", "Security", "Protect sensitive files", "Forbids Claude Code from reading .env files, keys and secrets directories.", true},
        {"gitignore", "Security", "Ignore local files", "Adds environment files and personal agent settings to .gitignore.", true},
        {"guard", "Agent hooks", "Block destructive commands", "Before a shell command runs, refuses recursive deletion of system paths, disk formatting and forced pushes.", true},
        {"stop-tests", "Agent hooks", "Run the tests when the agent stops", "Runs the test command detected by the analysis at the end of each turn.", false},
        {"done-sound", "Agent hooks", "Soft sound at the end of a task", "Plays a short, quiet sound on this computer.", false},
        {"done-notification", "Agent hooks", "Notification at the end of a task", "Shows a desktop notification with a short summary.", false},
        {"done-speech", "Agent hooks", "Voice at the end of a task", "Says \"task completed\" and a short summary, in the language of the application. The Hooks page offers other languages and voices.", false},
        {"git-secrets", "Git hooks", "Refuse commits containing credentials", "Searches the staged changes for API keys and private keys.", true},
        {"git-conventional", "Git hooks", "Enforce Conventional Commits", "Checks the first line of the commit message.", false},
        {"git-tests", "Git hooks", "Run the tests before pushing", "Runs the detected test command before git push.", false},
        {"skill-review", "Skills", "Code review skill", "Teaches the agents a review procedure adapted to this repository.", true},
        {"skill-tests", "Skills", "Unit test skill", "Teaches the agents how to write and run tests here.", false},
        {"skill-release", "Skills", "Release notes skill", "Writes release notes from the Git history.", false},
        {"mcp", "Integrations", "MCP server file", "Creates the shared MCP configuration file, ready to receive servers.", false},
        {"ide", "Integrations", "Editor recommendations", "Recommends the extensions of the selected agents to VS Code and VSCodium users.", false},
    };
    return list;
}

QString RepoConfigurator::instructions(const RepoReport& r) {
    const auto joined = [](const QStringList& list) { return list.isEmpty() ? QStringLiteral("not detected") : list.join(QStringLiteral(", ")); };
    QStringList languages;
    for (const auto& [name, share] : r.languages)
        if (share >= 5.0)
            languages << QStringLiteral("%1 (%2%)").arg(name).arg(qRound(share));
    QString text = QStringLiteral("# %1\n\n## Overview\n\n- Languages: %2\n- Build system: %3\n- Continuous integration: %4\n\n## Commands\n\n")
                       .arg(QFileInfo(r.path).fileName(), joined(languages), joined(r.buildSystems), joined(r.ci));
    if (!r.buildCommand.isEmpty())
        text += QStringLiteral("- Build: `%1`\n").arg(r.buildCommand);
    if (!r.testCommand.isEmpty())
        text += QStringLiteral("- Test: `%1`\n").arg(r.testCommand);
    if (r.buildCommand.isEmpty() && r.testCommand.isEmpty())
        text += QStringLiteral("- Document the build and test commands here.\n");
    text += QStringLiteral("\n## Rules\n\n"
                           "- Run the tests before declaring a task complete, and report failures as they are.\n"
                           "- Keep changes limited to the request; follow the style of the surrounding code.\n"
                           "- Never commit credentials, and never read `.env` files.\n"
                           "- Update the documentation when the behavior changes.\n");
    return text;
}

Result<SetupPlan> RepoConfigurator::plan(const RepoReport& report, const QStringList& selected, const QStringList& agentIds) const {
    SetupPlan plan;
    std::vector<const Product*> agents;
    for (const QString& id : agentIds) {
        const Product* product = m_catalog.product(id);
        if (product == nullptr || !product->isAgent())
            return fail(ErrorCode::InvalidArgument, QStringLiteral("Unknown agent"), id);
        agents.push_back(product);
    }
    const auto wants = [&](const char* id) { return selected.contains(QLatin1String(id)); };
    const auto current = [&](const QString& relative) -> QString {
        const auto pending = std::ranges::find(plan.files, relative, &FileChange::path);
        if (pending != plan.files.end())
            return pending->after;
        return QString::fromUtf8(readFile(report.path + u'/' + relative).value_or(QByteArray()));
    };
    const auto change = [&](const QString& relative, const QString& after) {
        const auto pending = std::ranges::find(plan.files, relative, &FileChange::path);
        if (pending != plan.files.end())
            pending->after = after;
        else if (const QString before = current(relative); before != after)
            plan.files.push_back({relative, before, after});
    };
    const auto createOnly = [&](const QString& relative, const QString& content) {
        const bool pending = std::ranges::find(plan.files, relative, &FileChange::path) != plan.files.end();
        if (pending)
            return;
        if (QFileInfo::exists(report.path + u'/' + relative))
            plan.notes << QStringLiteral("%1 already exists and is kept").arg(relative);
        else
            change(relative, content);
    };

    if (wants("instructions")) {
        createOnly("AGENTS.md", instructions(report));
        for (const Product* agent : agents) {
            const QString file = agent->files.projectInstructions;
            if (file.isEmpty() || file == u"AGENTS.md")
                continue;
            // Claude Code, Gemini CLI and Qwen Code import files with "@path".
            const bool imports = file != u".github/copilot-instructions.md";
            createOnly(file, imports ? QStringLiteral("@AGENTS.md\n") : QStringLiteral("Follow the instructions of the AGENTS.md file at the root of this repository.\n"));
        }
    }
    if (wants("permissions")) {
        if (!agentIds.contains("claude-code")) {
            plan.notes << QStringLiteral("File protection applies to Claude Code only");
        } else {
            const QString file = QStringLiteral(".claude/settings.json");
            const auto root = jsonc::parse(current(file).toUtf8());
            if (!root)
                return fail(root.error().code, root.error().message, file);
            QJsonObject permissions = root->value("permissions").toObject();
            QStringList deny = toStringList(permissions.value("deny"));
            deny << "Read(./.env)" << "Read(./.env.*)" << "Read(./secrets/**)" << "Read(./**/*.pem)" << "Read(./**/id_rsa*)";
            deny.removeDuplicates();
            permissions.insert("deny", QJsonArray::fromStringList(deny));
            const auto text = jsonc::setMember(current(file).toUtf8(), QStringLiteral("permissions"), permissions);
            if (!text)
                return std::unexpected(text.error());
            change(file, QString::fromUtf8(*text));
        }
    }
    if (wants("gitignore")) {
        QString text = current(".gitignore");
        const QStringList lines = text.split(u'\n');
        QString added;
        for (const char* entry : {".env", ".env.*", "!.env.example", ".claude/settings.local.json", ".github/copilot/settings.local.json"})
            if (!lines.contains(QLatin1String(entry)))
                added += QLatin1String(entry) + u'\n';
        if (!added.isEmpty()) {
            if (!text.isEmpty() && !text.endsWith(u'\n'))
                text += u'\n';
            change(".gitignore", text + QStringLiteral("\n# Local environment and personal agent settings\n") + added);
        }
    }
    const auto agentHook = [&](const QString& description, const QStringList& events, const QString& matcher, const QString& command, int timeout) {
        for (const Product* agent : agents) {
            const auto event = std::ranges::find_if(events, [&](const QString& e) { return agent->hooks.events.contains(e); });
            if (event == events.end()) {
                plan.notes << QStringLiteral("%1 has no equivalent hook event").arg(agent->name);
                continue;
            }
            const QString filter = agent->hooks.dialect == u"flat" ? QString() : agent->id == u"gemini-cli" && !matcher.isEmpty() ? QStringLiteral("run_shell_command")
                                   : agent->id == u"qwen-code" && !matcher.isEmpty() ? QStringLiteral("run_shell_command") : matcher;
            plan.hooks.push_back({agent->id, *event, filter, command, timeout, true, description});
        }
    };
    if (wants("guard"))
        agentHook("Block destructive commands", {"PreToolUse", "BeforeTool", "preToolUse"}, "Bash", kGuard, 10);
    if (wants("stop-tests") || wants("git-tests")) {
        if (report.testCommand.isEmpty()) {
            plan.notes << QStringLiteral("No test command was detected: the test hooks are skipped");
        } else {
            if (wants("stop-tests"))
                agentHook("Run the tests", {"Stop", "AfterAgent", "agentStop"}, {}, report.testCommand, 600);
            if (wants("git-tests"))
                plan.hooks.push_back({Hook::kGit, "pre-push", {}, report.testCommand, 1800, true, "Run the tests"});
        }
    }
    for (const AnnouncementKind kind : Announcer::kinds()) {
        const QString id = "done-" + Announcer::toString(kind);
        if (!selected.contains(id))
            continue;
        const auto feature = std::ranges::find(features(), id, &SetupFeature::id);
        for (const Product* agent : agents) {
            if (const QString event = Announcer::endEvent(*agent); event.isEmpty())
                plan.notes << QStringLiteral("%1 has no equivalent hook event").arg(agent->name);
            else
                plan.hooks.push_back({agent->id, event, {}, Announcer::command({kind, agent->id, {}, {}}), 10, true, feature->title});
        }
    }
    if (wants("git-secrets"))
        plan.hooks.push_back({Hook::kGit, "pre-commit", {}, kSecretScan, 60, true, "Refuse credentials"});
    if (wants("git-conventional"))
        plan.hooks.push_back({Hook::kGit, "commit-msg", {}, kConventional, 10, true, "Conventional Commits"});

    const QString test = report.testCommand.isEmpty() ? QStringLiteral("the project test command") : u'`' + report.testCommand + u'`';
    const auto addSkill = [&](const QString& name, const QString& description, const QString& body) {
        for (const Product* agent : agents)
            if (!agent->files.projectSkills.isEmpty())
                createOnly(agent->files.projectSkills + u'/' + name + "/SKILL.md", skill(name, description, body));
    };
    if (wants("skill-review"))
        addSkill("code-review", "Reviews the current changes of this repository. Use when asked for a code review or before a merge.",
                 QStringLiteral("# Code review\n\n1. Read the complete diff with `git diff` against the target branch.\n2. Look for defects first: wrong results, missing error handling, races, security issues.\n"
                                "3. Check that the changed behavior is tested, then run %1.\n4. Report findings by severity with the file, the line and a concrete failure scenario.\n5. Do not report style issues that a formatter fixes.\n").arg(test));
    if (wants("skill-tests"))
        addSkill("write-tests", "Writes and runs unit tests for this repository. Use when adding or changing behavior.",
                 QStringLiteral("# Unit tests\n\n1. Find the existing tests closest to the change and follow their structure.\n2. Cover the nominal case, the limits and each error path.\n"
                                "3. Check that a new test fails without the change.\n4. Run %1 and report the actual result.\n").arg(test));
    if (wants("skill-release"))
        addSkill("release-notes", "Writes release notes from the Git history. Use when preparing a release.",
                 QStringLiteral("# Release notes\n\n1. List the commits since the last tag: `git log $(git describe --tags --abbrev=0)..HEAD --oneline`.\n"
                                "2. Group them into Added, Changed, Fixed and Security.\n3. Describe the effect for the user, not the implementation.\n4. Mention breaking changes first.\n"));
    if (wants("mcp"))
        for (const Product* agent : agents)
            if (!agent->files.projectMcp.isEmpty() && agent->files.projectMcp != agent->files.projectSettings)
                createOnly(agent->files.projectMcp, QStringLiteral("{\n    \"%1\": {}\n}\n").arg(agent->files.mcpKey));
    if (wants("ide")) {
        static const QHash<QString, QString> extensions = {
            {"claude-code", "anthropic.claude-code"}, {"codex", "openai.chatgpt"}, {"gemini-cli", "google.gemini-cli-vscode-ide-companion"},
            {"copilot-cli", "github.copilot-chat"}, {"qwen-code", "qwenlm.qwen-code-vscode-ide-companion"}, {"opencode", "sst-dev.opencode"}};
        const QString file = QStringLiteral(".vscode/extensions.json");
        const auto root = jsonc::parse(current(file).toUtf8());
        if (!root)
            return fail(root.error().code, root.error().message, file);
        QStringList ids = toStringList(root->value("recommendations"));
        for (const QString& id : agentIds)
            if (extensions.contains(id))
                ids << extensions.value(id);
        ids.removeDuplicates();
        const auto text = jsonc::setMember(current(file).toUtf8(), QStringLiteral("recommendations"), QJsonArray::fromStringList(ids));
        if (!text)
            return std::unexpected(text.error());
        change(file, QString::fromUtf8(*text));
    }

    // Hooks already present are not proposed again.
    const auto existing = m_hooks.list(report.path);
    if (!existing)
        return std::unexpected(existing.error());
    std::erase_if(plan.hooks, [&](const Hook& hook) {
        return std::ranges::any_of(*existing, [&](const Hook& other) { return other.key() == hook.key(); });
    });
    plan.notes.removeDuplicates();
    return plan;
}

Status RepoConfigurator::apply(const QString& repository, const SetupPlan& plan) {
    Transaction transaction;
    for (const FileChange& item : plan.files) {
        const QString path = repository + u'/' + item.path;
        const bool existed = QFileInfo::exists(path);
        const QString onDisk = QString::fromUtf8(readFile(path).value_or(QByteArray()));
        if (onDisk != item.before)
            return fail(ErrorCode::AlreadyExists, QStringLiteral("The file changed since the preview"), item.path, QStringLiteral("Compute the preview again"));
        transaction.onRollback([path, existed, before = item.before] {
            if (existed)
                (void)writeFile(path, before.toUtf8());
            else
                QFile::remove(path);
        });
        if (const Status status = writeFile(path, item.after.toUtf8()); !status)
            return status;
    }
    for (const Hook& hook : plan.hooks) {
        if (const Status status = m_hooks.add(repository, hook); !status)
            return status;
        transaction.onRollback([this, repository, hook] { (void)m_hooks.remove(repository, hook); });
    }
    transaction.commit();
    return {};
}

} // namespace aam
