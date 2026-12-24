// SPDX-License-Identifier: MIT
/// @file main.cpp
/// @brief `aamctl`: command-line access to every service, also used by the agent launchers.
#include "app/AppContext.h"
#include "core/FileUtil.h"
#include "core/Logger.h"

#include <QCoreApplication>
#include <QDir>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QProcess>
#include <QTemporaryFile>
#include <QTextStream>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <map>
#include <unistd.h>

using namespace aam;

namespace {

QTextStream& out() {
    static QTextStream stream(stdout);
    return stream;
}

int failWith(const Error& error) {
    QTextStream(stderr) << "aamctl: " << error.describe() << '\n';
    return error.code == ErrorCode::InvalidArgument ? 2 : 1;
}

int finish(const Status& status) { return status ? 0 : failWith(status.error()); }

const TaskContext kProgress([](const QString& line) { QTextStream(stderr) << "  " << line << '\n'; });

/// Parsed command line: positional words and `--name[=value]` options.
struct Arguments {
    QStringList words;
    QHash<QString, QString> options;
    QStringList rest; ///< After "--".

    static Arguments parse(const QStringList& raw, const QStringList& valued) {
        Arguments result;
        for (qsizetype i = 0; i < raw.size(); ++i) {
            if (raw[i] == u"--") {
                result.rest = raw.mid(i + 1);
                break;
            }
            if (!raw[i].startsWith(QStringLiteral("--"))) {
                result.words << raw[i];
                continue;
            }
            const QString name = raw[i].mid(2).section(u'=', 0, 0);
            if (raw[i].contains(u'='))
                result.options.insert(name, raw[i].section(u'=', 1));
            else if (valued.contains(name) && i + 1 < raw.size())
                result.options.insert(name, raw[++i]);
            else
                result.options.insert(name, {});
        }
        return result;
    }
    [[nodiscard]] bool has(const char* name) const { return options.contains(QLatin1String(name)); }
    [[nodiscard]] QString value(const char* name) const { return options.value(QLatin1String(name)); }
};

Result<const Product*> findProduct(const AppContext& app, const Arguments& args, int index = 1) {
    const QString id = args.words.value(index);
    if (const Product* product = app.catalog.product(id))
        return product;
    return fail(ErrorCode::InvalidArgument, QStringLiteral("Unknown product '%1'").arg(id), {}, QStringLiteral("Run 'aamctl list --all'"));
}

int list(AppContext& app, const Arguments& args) {
    for (const Provider& provider : app.catalog.providers())
        for (const Product& product : provider.products) {
            const auto status = app.agents.status(product);
            const bool installed = status && status->installed;
            if (!installed && !args.has("all"))
                continue;
            out() << product.id.leftJustified(24) << (installed ? status->version : QStringLiteral("-")).leftJustified(16)
                  << (installed ? (status->managed ? toString(status->record->mode) : QStringLiteral("external")) : product.isInstallable() ? QStringLiteral("available") : toString(product.type)).leftJustified(12)
                  << provider.name << " / " << product.name << '\n';
        }
    return 0;
}

int install(AppContext& app, const Arguments& args) {
    const auto product = findProduct(app, args);
    if (!product) return failWith(product.error());
    const auto mode = installModeFromString(args.has("mode") ? args.value("mode") : app.settings.defaultInstallMode);
    if (!mode) return failWith({ErrorCode::InvalidArgument, "Unknown mode: use isolated, user or global", {}, {}});
    return finish(app.agents.install(**product, {*mode, args.has("sandbox"), args.value("version")}, kProgress));
}

int uninstall(AppContext& app, const Arguments& args) {
    const auto product = findProduct(app, args);
    return product ? finish(app.agents.uninstall(**product, kProgress)) : failWith(product.error());
}

int rollback(AppContext& app, const Arguments& args) {
    const auto product = findProduct(app, args);
    return product ? finish(app.agents.rollback(**product)) : failWith(product.error());
}

/// Replaces this process with the agent: signals, terminal and exit code are the agent's own.
int run(AppContext& app, const Arguments& args) {
    const auto product = findProduct(app, args);
    if (!product) return failWith(product.error());
    const auto command = app.agents.launchCommand(**product, args.rest, QDir::currentPath());
    if (!command) return failWith(command.error());
    for (auto it = command->environment.cbegin(); it != command->environment.cend(); ++it)
        qputenv(it.key().toUtf8().constData(), it.value().toUtf8());
    std::vector<QByteArray> storage{command->program.toUtf8()};
    for (const QString& argument : command->arguments)
        storage.push_back(argument.toUtf8());
    std::vector<char*> argv;
    for (QByteArray& argument : storage)
        argv.push_back(argument.data());
    argv.push_back(nullptr);
    std::signal(SIGPIPE, SIG_DFL);
    execvp(argv[0], argv.data());
    return failWith({ErrorCode::ProcessFailed, "Cannot start the agent", QString::fromLocal8Bit(strerror(errno)), {}});
}

int updates(AppContext& app, const Arguments& args) {
    int available = 0;
    for (const Product* product : app.catalog.installable()) {
        const auto info = app.updates.check(*product, {});
        if (!info) {
            if (info.error().code != ErrorCode::NotFound)
                QTextStream(stderr) << product->id << ": " << info.error().describe() << '\n';
            continue;
        }
        if (info->installed.isEmpty())
            continue;
        out() << product->id.leftJustified(24) << info->installed << (info->updateAvailable ? " -> " + info->available : QStringLiteral(" (up to date)")) << '\n';
        out().flush();
        if (!info->updateAvailable)
            continue;
        ++available;
        if (args.has("changelog"))
            if (const auto text = app.updates.changelog(*product, info->installed, {}))
                out() << *text << '\n';
        if (args.has("apply") && info->managed) {
            const auto record = app.installs.find(product->id);
            if (record && *record)
                if (const Status status = app.agents.install(*product, {(*record)->mode, (*record)->sandboxed, info->available}, kProgress); !status)
                    return failWith(status.error());
        }
    }
    return available > 0 && args.has("exit-code") ? 10 : 0;
}

int check(AppContext& app, const Arguments& args) {
    std::vector<CheckResult> results;
    const auto add = [&](std::vector<CheckResult> more) { results.insert(results.end(), more.begin(), more.end()); };
    if (args.words.size() < 2) {
        add(app.sanity.checkSystem(app.secrets));
        for (const Product* product : app.catalog.installable())
            if (const auto status = app.agents.status(*product); !status || status->installed || status->managed)
                add(app.sanity.checkAgent(*product));
        for (const QString& repository : app.settings.repositories)
            add(app.sanity.checkRepository(repository, app.catalog));
    } else if (const auto product = findProduct(app, args)) {
        add(app.sanity.checkAgent(**product));
    } else {
        add(app.sanity.checkRepository(QDir(args.words[1]).absolutePath(), app.catalog));
    }
    bool failed = false;
    for (const CheckResult& r : results) {
        failed |= r.severity == Severity::Failure;
        out() << toString(r.severity).leftJustified(8) << r.subject.leftJustified(20) << r.check.leftJustified(16) << r.message << (r.hint.isEmpty() ? QString() : " - " + r.hint) << '\n';
    }
    return failed ? 1 : 0;
}

int scan(AppContext& app, const Arguments& args) {
    const auto report = app.discovery.synchronize(app.settings.repositories, kProgress);
    if (!report) return failWith(report.error());
    if (args.has("json")) {
        out() << QJsonDocument(report->current.toJson()).toJson();
        return 0;
    }
    QString category;
    for (const InventoryItem& item : report->current.items) {
        if (item.category != category)
            out() << '\n' << (category = item.category).toUpper() << '\n';
        out() << "  " << QStringList{item.name, item.version, item.source, item.path, item.note}.filter(QRegularExpression(".")).join("  |  ") << '\n';
    }
    out() << "\nChanges since the last scan: " << (report->firstRun ? QStringLiteral("first scan") : QString::number(report->changes.size())) << '\n';
    for (const InventoryChange& change : report->changes) {
        const InventoryItem& item = change.kind == InventoryChange::Kind::Removed ? change.before : change.after;
        out() << (change.kind == InventoryChange::Kind::Added ? "  + " : change.kind == InventoryChange::Kind::Removed ? "  - " : "  ~ ") << item.category << ' ' << item.name << ' '
              << (change.kind == InventoryChange::Kind::Modified ? change.before.version + " -> " : QString()) << item.version << "  " << item.path << '\n';
    }
    return 0;
}

Result<SessionFilter> filterFrom(const Arguments& args) {
    SessionFilter filter;
    filter.productId = args.value("agent");
    filter.directory = args.value("directory");
    filter.model = args.value("model");
    filter.effort = args.value("effort");
    filter.branch = args.value("branch");
    for (const auto& [name, target] : {std::pair{"from", &filter.from}, std::pair{"to", &filter.to}}) {
        if (!args.has(name))
            continue;
        const QDateTime time = QDateTime::fromString(args.value(name), Qt::ISODate);
        if (!time.isValid())
            return fail(ErrorCode::InvalidArgument, QStringLiteral("Invalid --%1: use 2026-12-23 or 2026-12-23T10:00:00").arg(QLatin1String(name)));
        *target = time.toMSecsSinceEpoch();
    }
    return filter;
}

int sessions(AppContext& app, const Arguments& args) {
    auto index = SessionIndex::open(app.paths.sessionIndexFile());
    if (!index) return failWith(index.error());
    if (!args.has("no-refresh"))
        if (const auto refreshed = (*index)->refresh(app.catalog, app.paths.home, kProgress); !refreshed)
            return failWith(refreshed.error());
    const QString verb = args.words.value(1, "list");
    if (verb == u"list" || verb == u"search") {
        auto filter = filterFrom(args);
        if (!filter) return failWith(filter.error());
        filter->text = args.words.mid(2).join(u' ');
        filter->limit = args.has("limit") ? args.value("limit").toInt() : 50;
        const auto found = (*index)->search(*filter);
        if (!found) return failWith(found.error());
        if (args.has("csv")) {
            out() << summariesToCsv(*found);
            return 0;
        }
        for (const SessionSummary& s : *found)
            out() << s.id << "  " << QDateTime::fromMSecsSinceEpoch(s.endedAt).toString("yyyy-MM-dd HH:mm") << "  " << s.productId.leftJustified(12) << s.efforts.join(u',').leftJustified(8)
                  << (s.usage.known ? QString::number(s.usage.total()) : QStringLiteral("-")).rightJustified(12) << "  " << s.title.left(70) << (s.excerpt.isEmpty() ? QString() : "\n    " + s.excerpt) << '\n';
        return 0;
    }
    if (verb == u"stats") {
        const auto filter = filterFrom(args);
        if (!filter) return failWith(filter.error());
        static const std::map<QString, UsageGrouping> groups = {{"agent", UsageGrouping::Product}, {"model", UsageGrouping::Model}, {"directory", UsageGrouping::Directory}, {"day", UsageGrouping::Day}, {"effort", UsageGrouping::Effort}};
        const auto group = groups.find(args.has("by") ? args.value("by") : QStringLiteral("agent"));
        if (group == groups.end()) return failWith({ErrorCode::InvalidArgument, "Unknown --by: use agent, model, directory, day or effort", {}, {}});
        const auto rows = (*index)->usage(group->second, *filter);
        if (!rows) return failWith(rows.error());
        out() << QStringLiteral("key").leftJustified(40) << "sessions      input     output    cache-read   cache-write\n";
        for (const UsageRow& r : *rows)
            out() << (r.key.isEmpty() ? QStringLiteral("(not provided)") : r.key).leftJustified(40) << QString::number(r.sessions).rightJustified(8) << QString::number(r.usage.input).rightJustified(11)
                  << QString::number(r.usage.output).rightJustified(11) << QString::number(r.usage.cacheRead).rightJustified(14) << QString::number(r.usage.cacheWrite).rightJustified(14) << '\n';
        return 0;
    }
    const auto session = (*index)->find(args.words.value(2));
    if (!session) return failWith(session.error());
    if (verb == u"show") {
        const auto details = (*index)->details(session->rowId);
        if (!details) return failWith(details.error());
        out() << (args.has("json") ? QString::fromUtf8(sessionToJson(*details)) : sessionToMarkdown(*details));
        return 0;
    }
    if (verb == u"resume") {
        const auto resume = args.has("web") ? app.resume.webArguments(*session) : app.resume.arguments(*session, args.has("fork"));
        if (!resume) return failWith(resume.error());
        if (args.has("print")) {
            const auto command = app.resume.shellCommand(*session, args.has("fork"));
            if (!command) return failWith(command.error());
            out() << *command << '\n';
            return 0;
        }
        if (!session->directory.isEmpty() && !QDir::setCurrent(session->directory))
            return failWith({ErrorCode::NotFound, "The directory of the session no longer exists", session->directory, {}});
        index->reset();
        Arguments launch;
        launch.words = {"run", session->productId};
        launch.rest = *resume;
        return run(app, launch);
    }
    return failWith({ErrorCode::InvalidArgument, "Unknown sessions command", verb, {}});
}

int exportBackup(AppContext& app, const Arguments& args) {
    // Without a file name, the archive is named after the computer and the time.
    QString file = args.words.value(1, QDir::currentPath());
    if (QFileInfo(file).isDir())
        file += u'/' + BackupManager::fileName(args.has("format") ? args.value("format") : QStringLiteral("zip"), QSysInfo::machineHostName(), QDateTime::currentDateTime());
    BackupOptions options;
    options.sessions = args.has("sessions");
    options.passphrase = qEnvironmentVariable("AAM_PASSPHRASE");
    if (args.has("agent")) options.products = args.value("agent").split(u',');
    const auto manifest = app.backup.exportTo(file, options, app.installedAgents(), kProgress);
    app.audit.record("export", file, manifest ? Status{} : Status(std::unexpected(manifest.error())));
    if (!manifest) return failWith(manifest.error());
    out() << manifest->fileCount << " files exported to " << file << '\n';
    return 0;
}

int importBackup(AppContext& app, const Arguments& args) {
    QHash<QString, QString> map;
    if (args.has("map"))
        for (const QString& pair : args.value("map").split(u','))
            map.insert(pair.section(u':', 0, 0), pair.section(u':', 1));
    const auto preview = app.backup.preview(args.words.value(1), qEnvironmentVariable("AAM_PASSPHRASE"), map, kProgress);
    if (!preview) return failWith(preview.error());
    for (const ImportItem& item : preview->items)
        out() << (item.state == ImportItem::State::New ? "new       " : item.state == ImportItem::State::Conflict ? "conflict  " : "identical ") << item.target << '\n';
    for (const QString& warning : preview->warnings)
        QTextStream(stderr) << warning << '\n';
    if (!args.has("yes")) {
        out() << "Nothing was written. Add --yes to import, and --overwrite to replace the conflicting files.\n";
        return 0;
    }
    const auto report = app.backup.import(*preview, args.has("overwrite") ? ConflictPolicy::Overwrite : ConflictPolicy::Keep, kProgress);
    app.audit.record("import", args.words.value(1), report ? Status{} : Status(std::unexpected(report.error())));
    if (!report) return failWith(report.error());
    out() << report->written << " written, " << report->kept << " kept, " << report->hooks << " hooks imported (disabled)\n";
    return 0;
}

int repository(AppContext& app, const Arguments& args) {
    const QString verb = args.words.value(1);
    const auto report = app.scanner.scan(args.words.value(2, "."), {});
    if (!report) return failWith(report.error());
    if (verb == u"scan") {
        out() << report->path << "\nbranch: " << report->branch << "\nbuild: " << report->buildSystems.join(", ") << "\nci: " << report->ci.join(", ") << "\nagents: " << report->agents.join(", ") << '\n';
        for (const auto& [name, share] : report->languages) out() << "  " << name << ' ' << QString::number(share, 'f', 1) << "%\n";
        out() << "readiness: " << report->score() << "/100\n";
        for (const ReadinessItem& item : report->readiness) out() << (item.met ? "  [x] " : "  [ ] ") << item.title << '\n';
        return 0;
    }
    if (verb == u"setup") {
        QStringList features = args.value("features").split(u',', Qt::SkipEmptyParts);
        if (features.isEmpty())
            for (const SetupFeature& feature : RepoConfigurator::features())
                if (feature.recommended) features << feature.id;
        const QStringList agents = args.has("agents") ? args.value("agents").split(u',') : QStringList{"claude-code"};
        const auto plan = app.configurator.plan(*report, features, agents);
        if (!plan) return failWith(plan.error());
        for (const FileChange& file : plan->files) out() << (file.before.isEmpty() ? "create " : "modify ") << file.path << '\n';
        for (const Hook& hook : plan->hooks) out() << "hook   " << hook.productId << ' ' << hook.event << ": " << hook.description << '\n';
        for (const QString& note : plan->notes) out() << "note   " << note << '\n';
        if (!args.has("yes")) {
            out() << "Nothing was written. Add --yes to apply.\n";
            return 0;
        }
        const Status status = app.configurator.apply(report->path, *plan);
        app.audit.record("repository.setup", report->path, status, features.join(u','));
        return finish(status);
    }
    if (verb == u"deploy-hooks") {
        const Status status = app.hooks.deployGitHooks(report->path);
        app.audit.record("hook.deploy", report->path, status);
        return finish(status);
    }
    return failWith({ErrorCode::InvalidArgument, "Unknown repository command", verb, {}});
}

/// Called by the hooks of the agents: answers at once, and works in a detached process.
int announce(AppContext& app, const Arguments& args) {
    const auto kind = Announcer::kindOf(args.words.value(1));
    if (!kind)
        return failWith({ErrorCode::InvalidArgument, "Unknown announcement: use sound, notification or speech", args.words.value(1), {}});
    Announcement announcement{*kind, args.value("agent"), args.value("language"), args.value("engine")};
    if (args.has("say"))
        announcement.parts = Announcer::knownParts(args.value("say"));
    if (args.has("event-file")) {
        const QString file = args.value("event-file");
        const QJsonObject event = readJsonObjectOrEmpty(file).value_or(QJsonObject());
        QFile::remove(file);
        const Status status = app.announcer.announce(announcement, event, {});
        if (!status)
            logWarning("announce", status.error().describe());
        return finish(status);
    }
    QJsonObject event;
    if (::isatty(STDIN_FILENO) == 0) {
        QFile input;
        if (input.open(stdin, QIODevice::ReadOnly))
            event = QJsonDocument::fromJson(input.read(16 * 1024 * 1024)).object();
    }
    if (app.announcer.alreadyAnnounced(announcement, event))
        return 0;
    if (args.has("wait"))
        return finish(app.announcer.announce(announcement, event, {}));
    // The answer of the agent goes through a private file: the arguments of a process are public.
    QTemporaryFile file(QDir::tempPath() + "/aam-event-XXXXXX.json");
    file.setAutoRemove(false);
    if (!file.open() || file.write(QJsonDocument(event).toJson(QJsonDocument::Compact)) < 0)
        return failWith({ErrorCode::Io, "Cannot write a temporary file", file.errorString(), {}});
    file.close();
    QStringList arguments = QCoreApplication::arguments().mid(1);
    arguments << "--event-file" << file.fileName();
    QProcess child;
    child.setProgram(QCoreApplication::applicationFilePath());
    child.setArguments(arguments);
    child.setWorkingDirectory("/");
    // An agent may wait until its pipes are closed.
    child.setStandardInputFile(QProcess::nullDevice());
    child.setStandardOutputFile(QProcess::nullDevice());
    child.setStandardErrorFile(QProcess::nullDevice());
    if (!child.startDetached()) {
        QFile::remove(file.fileName());
        return failWith({ErrorCode::ProcessFailed, "Cannot start the announcement", child.errorString(), {}});
    }
    return 0;
}

int auditLog(AppContext& app, const Arguments&) {
    const auto entries = app.audit.entries();
    if (!entries) return failWith(entries.error());
    for (const AuditEntry& e : *entries) out() << e.timestamp << "  " << e.action.leftJustified(18) << e.outcome.leftJustified(18) << e.target << "  " << e.detail << '\n';
    const auto broken = app.audit.verify();
    if (broken && *broken >= 0) return failWith({ErrorCode::Integrity, "The audit trail was modified", QStringLiteral("entry %1").arg(*broken + 1), {}});
    return 0;
}

constexpr const char* kHelp = R"(aamctl - manage AI agents from the command line

Usage: aamctl <command> [options]

Agents
  list [--all]                         Installed agents, or the whole catalog
  install <product> [--mode isolated|user|global] [--version V] [--sandbox]
  uninstall <product>                  Remove an agent installed by this application
  rollback <product>                   Return to the previous version
  run <product> -- [arguments]         Start an agent with its credentials and settings
  updates [--changelog] [--apply] [--exit-code]
  check [<product>|<repository>]       Health checks
  scan [--json]                        Inventory of this computer and manual changes

Sessions
  sessions list [text] [--agent A] [--directory D] [--branch B] [--model M] [--effort E]
                [--from DATE] [--to DATE] [--limit N] [--csv]
  sessions stats [--by agent|model|directory|day|effort] [--from DATE] [--to DATE]
  sessions show <id> [--json]
  sessions resume <id> [--fork] [--web] [--print]

Repositories
  repository scan [path]
  repository setup [path] [--features a,b] [--agents a,b] [--yes]
  repository deploy-hooks [path]

Migration
  export [file|directory] [--format zip|tar.gz] [--sessions] [--agent a,b]
  import <file.zip> [--map OLD:NEW,...] [--overwrite] [--yes]
                                       AAM_PASSPHRASE encrypts or decrypts the archive
Other
  audit                                Audit trail
  announce sound|notification|speech [--agent A] [--language L] [--engine piper|kokoro|espeak]
           [--say agent,project,session,summary] [--wait]
                                       End of a task; used by the hooks, which give the event on stdin
  --version, --help

Every command accepts --debug, which writes detailed messages on the error output and in the log.

Exit codes: 0 success, 1 failure, 2 invalid usage, 10 updates available (--exit-code).
)";

} // namespace

int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    QCoreApplication::setApplicationName("ai-agent-manager");
    const Arguments args = Arguments::parse(application.arguments().mid(1), {"mode", "version", "agent", "directory", "branch", "model", "effort", "from", "to", "limit", "by", "map", "features", "agents", "format", "language", "engine", "say", "event-file"});
    const QString command = args.words.value(0);
    if (command.isEmpty() && args.has("version")) {
        out() << "aamctl " AAM_VERSION "\n";
        return 0;
    }
    if (command.isEmpty() || args.has("help") || command == u"help") {
        out() << kHelp;
        return command.isEmpty() && !args.has("help") ? 2 : 0;
    }
    static const std::map<QString, int (*)(AppContext&, const Arguments&)> commands = {
        {"list", list}, {"install", install}, {"uninstall", uninstall}, {"rollback", rollback}, {"run", run}, {"updates", updates}, {"check", check}, {"scan", scan},
        {"sessions", sessions}, {"export", exportBackup}, {"import", importBackup}, {"repository", repository}, {"audit", auditLog}, {"announce", announce}};
    const auto it = commands.find(command);
    if (it == commands.end())
        return failWith({ErrorCode::InvalidArgument, QStringLiteral("Unknown command '%1'").arg(command), {}, "Run 'aamctl --help'"});
    const Paths paths = Paths::forCurrentUser();
    const bool debug = args.has("debug") || qEnvironmentVariableIntValue("AAM_DEBUG") > 0;
    Logger::instance().open(paths.logFile(), debug ? Logger::Level::Debug : Logger::Level::Info);
    if (debug)
        Logger::instance().captureQtMessages();
    const auto app = AppContext::create(paths);
    const int code = app ? it->second(**app, args) : failWith(app.error());
    out().flush();
    return code;
}
