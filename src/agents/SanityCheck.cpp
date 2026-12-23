// SPDX-License-Identifier: MIT
#include "agents/SanityCheck.h"

#include "core/FileUtil.h"
#include "core/Redactor.h"

#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QStorageInfo>

namespace aam {

QString toString(Severity severity) {
    switch (severity) {
    case Severity::Ok: return QStringLiteral("ok");
    case Severity::Info: return QStringLiteral("info");
    case Severity::Warning: return QStringLiteral("warning");
    case Severity::Failure: return QStringLiteral("failure");
    }
    return {};
}

std::vector<CheckResult> SanityChecker::checkSystem(ISecretStore& secrets) const {
    const QString subject = QStringLiteral("System");
    std::vector<CheckResult> results;
    const auto tool = [&](const QString& name, Severity ifMissing, const QString& hint) {
        const QString path = m_runner.findExecutable(name);
        results.push_back({subject, name, path.isEmpty() ? ifMissing : Severity::Ok,
                           path.isEmpty() ? QStringLiteral("Not found") : path, path.isEmpty() ? hint : QString()});
    };
    tool("git", Severity::Failure, QStringLiteral("Install the git package"));
    tool("tar", Severity::Failure, QStringLiteral("Install the tar package"));
    tool("python3", Severity::Warning, QStringLiteral("Needed by the agents distributed on PyPI"));
    tool("bwrap", Severity::Info, QStringLiteral("Install the bubblewrap package to use the sandbox"));
    tool("pkexec", Severity::Info, QStringLiteral("Needed by system-wide installations only"));

    const auto keyring = secrets.lookup("aam-self-test", "probe");
    results.push_back({subject, "keyring", keyring ? Severity::Ok : Severity::Warning,
                       keyring ? QStringLiteral("Secret Service reachable") : keyring.error().describe(),
                       keyring ? QString() : keyring.error().hint});
    QDir().mkpath(m_paths.data);
    const QStorageInfo storage(m_paths.data);
    const qint64 freeMiB = storage.bytesAvailable() / (1024 * 1024);
    results.push_back({subject, "disk", freeMiB < 1024 ? Severity::Warning : Severity::Ok,
                       QStringLiteral("%1 MiB available").arg(freeMiB),
                       freeMiB < 1024 ? QStringLiteral("An agent and its runtime need up to 1 GiB") : QString()});
    return results;
}

void SanityChecker::checkJsonFile(std::vector<CheckResult>& results, const QString& subject, const QString& path) const {
    if (!path.endsWith(QStringLiteral(".json")) || !QFileInfo::exists(path))
        return;
    const auto object = readJsonObjectOrEmpty(path);
    results.push_back({subject, "configuration", object ? Severity::Ok : Severity::Failure,
                       object ? path : object.error().describe(), object ? QString() : QStringLiteral("Open the file in the editor to fix it")});
}

std::vector<CheckResult> SanityChecker::checkAgent(const Product& product) const {
    std::vector<CheckResult> results;
    const auto status = m_agents.status(product);
    if (!status)
        return {{product.name, "installation", Severity::Failure, status.error().describe(), status.error().hint}};
    if (!status->installed) {
        if (status->managed)
            results.push_back({product.name, "installation", Severity::Failure, QStringLiteral("Files are missing"), QStringLiteral("Reinstall the agent")});
        else
            results.push_back({product.name, "installation", Severity::Info, QStringLiteral("Not installed"), {}});
        return results;
    }
    results.push_back({product.name, "installation", Severity::Ok,
                       status->managed ? QStringLiteral("Installed (%1)").arg(toString(status->record->mode))
                                       : QStringLiteral("Installed outside this application"), {}});
    if (!status->binaryPath.isEmpty()) {
        const QString version = m_agents.probeVersion(status->binaryPath, status->record ? status->record->runtimeDir : QString());
        results.push_back({product.name, "start", version.isEmpty() ? Severity::Failure : Severity::Ok,
                           version.isEmpty() ? QStringLiteral("The command does not answer to --version") : QStringLiteral("Version %1").arg(version),
                           version.isEmpty() ? QStringLiteral("Reinstall the agent, or roll back to the previous version") : QString()});
    }
    for (const Status& policy : {m_policy.checkProduct(product), m_policy.checkVersion(product, status->version)})
        if (!policy)
            results.push_back({product.name, "policy", Severity::Failure, policy.error().message, policy.error().hint});

    const auto profile = m_auth.profile(product);
    if (profile && profile->method == u"api_key") {
        const auto key = m_auth.hasApiKey(product);
        const bool present = key && *key;
        results.push_back({product.name, "credentials", present ? Severity::Ok : Severity::Failure,
                           present ? QStringLiteral("API key stored in the keyring") : QStringLiteral("The API key is missing"),
                           present ? QString() : QStringLiteral("Enter the key again on the license page")});
    }
    if (product.isAgent()) {
        QSet<QString> files;
        for (const QString& relative : {product.files.userSettings, product.files.userMcp, product.hooks.userFile})
            if (!relative.isEmpty())
                files.insert(m_paths.home + u'/' + relative);
        for (const QString& file : files)
            checkJsonFile(results, product.name, file);
    }
    return results;
}

std::vector<CheckResult> SanityChecker::checkRepository(const QString& path, const Catalog& catalog) const {
    const QString subject = QFileInfo(path).fileName();
    std::vector<CheckResult> results;
    Command command{"git", {"-C", path, "rev-parse", "--is-inside-work-tree"}};
    const auto inside = m_runner.run(command);
    if (!inside || !inside->ok())
        return {{subject, "git", Severity::Failure, QStringLiteral("Not a Git working tree"), path}};
    command.arguments = {"-C", path, "fsck", "--connectivity-only", "--no-dangling"};
    command.timeoutMs = 300'000;
    const auto fsck = m_runner.run(command);
    const bool healthy = fsck && fsck->ok();
    results.push_back({subject, "git", healthy ? Severity::Ok : Severity::Failure,
                       healthy ? QStringLiteral("Object database is consistent") : fsck ? fsck->standardError.trimmed().left(500) : fsck.error().describe(), {}});

    bool instructions = false;
    QSet<QString> seen;
    for (const Product* agent : catalog.agents()) {
        const FileSpec& f = agent->files;
        instructions |= !f.projectInstructions.isEmpty() && QFileInfo::exists(path + u'/' + f.projectInstructions);
        for (const QString& relative : {f.projectSettings, f.projectMcp, agent->hooks.projectFile}) {
            const QString file = path + u'/' + relative;
            if (relative.isEmpty() || seen.contains(file))
                continue;
            seen.insert(file);
            checkJsonFile(results, subject, file);
            // These files are normally committed: a credential here would be published.
            if (const auto content = readFile(file); content && containsSecret(QString::fromUtf8(*content)))
                results.push_back({subject, "secrets", Severity::Failure, QStringLiteral("A credential seems to be stored in %1").arg(relative),
                                   QStringLiteral("Move it to the keyring or to an environment variable, then revoke it")});
        }
    }
    results.push_back({subject, "instructions", instructions ? Severity::Ok : Severity::Warning,
                       instructions ? QStringLiteral("Agent instructions found") : QStringLiteral("No agent instructions file"),
                       instructions ? QString() : QStringLiteral("Use the repository setup page")});
    const QDir hooks(path + "/.git/hooks");
    for (const QFileInfo& hook : hooks.entryInfoList(QDir::Files))
        if (!hook.fileName().contains(u'.') && !hook.isExecutable())
            results.push_back({subject, "hooks", Severity::Warning, QStringLiteral("%1 is not executable, Git ignores it").arg(hook.fileName()), {}});
    return results;
}

} // namespace aam
