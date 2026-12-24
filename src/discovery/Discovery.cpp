// SPDX-License-Identifier: MIT
#include "discovery/Discovery.h"

#include "core/FileUtil.h"

#include <algorithm>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>

namespace aam {

QJsonObject Inventory::toJson() const {
    QJsonArray array;
    for (const InventoryItem& i : items)
        array.append(QJsonObject{{"category", i.category}, {"id", i.id}, {"name", i.name}, {"version", i.version}, {"path", i.path}, {"source", i.source}, {"note", i.note}});
    return {{"schema", 1}, {"takenAt", takenAt}, {"items", array}};
}

Inventory Inventory::fromJson(const QJsonObject& object) {
    Inventory inventory;
    inventory.takenAt = object.value("takenAt").toString();
    for (const QJsonValue& value : object.value("items").toArray()) {
        const QJsonObject o = value.toObject();
        inventory.items.push_back({o.value("category").toString(), o.value("id").toString(), o.value("name").toString(), o.value("version").toString(),
                                   o.value("path").toString(), o.value("source").toString(), o.value("note").toString()});
    }
    return inventory;
}

std::vector<InventoryItem> Inventory::of(const QString& category) const {
    std::vector<InventoryItem> result;
    for (const InventoryItem& item : items)
        if (item.category == category)
            result.push_back(item);
    return result;
}

QString Discovery::installSource(const QString& path, const QString& home) {
    if (path.startsWith(home + "/.local/share/ai-agent-manager/")) return QStringLiteral("AI Agent Manager");
    if (path.contains(QStringLiteral("/pipx/"))) return QStringLiteral("pipx");
    if (path.contains(QStringLiteral("/uv/tools/"))) return QStringLiteral("uv");
    if (path.contains(QStringLiteral("linuxbrew"))) return QStringLiteral("Homebrew");
    if (path.startsWith(QStringLiteral("/snap/")) || path.contains(QStringLiteral("/snapd/"))) return QStringLiteral("snap");
    if (path.contains(QStringLiteral("/node_modules/"))) return path.contains(QStringLiteral("/.nvm/")) ? QStringLiteral("npm (nvm)") : QStringLiteral("npm");
    if (path.contains(QStringLiteral("/site-packages/")) || path.contains(QStringLiteral("/venv/"))) return QStringLiteral("pip");
    if (path.startsWith(QStringLiteral("/usr/bin/")) || path.startsWith(QStringLiteral("/usr/lib/"))) return QStringLiteral("distribution package");
    if (path.startsWith(home + u'/')) return QStringLiteral("vendor installer");
    return QStringLiteral("unknown");
}

QString Discovery::updateHint(const Product& product, const QString& source) {
    const QString package = product.install.package;
    if (source.startsWith(QStringLiteral("npm"))) return QStringLiteral("npm install -g %1@latest").arg(package);
    if (source == u"pipx") return QStringLiteral("pipx upgrade %1").arg(package);
    if (source == u"uv") return QStringLiteral("uv tool upgrade %1").arg(package);
    if (source == u"Homebrew") return QStringLiteral("brew upgrade %1").arg(product.install.binary);
    if (source == u"vendor installer" && product.id == u"claude-code") return QStringLiteral("claude update");
    return {};
}

QStringList Discovery::binaryDirectories(const Paths& paths) {
    QStringList directories = qEnvironmentVariable("PATH").split(u':', Qt::SkipEmptyParts);
    directories << paths.userBinDir() << paths.home + "/bin" << paths.home + "/.npm-global/bin" << paths.home + "/.bun/bin"
                << paths.home + "/.cargo/bin" << paths.home + "/.opencode/bin" << "/usr/local/bin" << "/home/linuxbrew/.linuxbrew/bin";
    for (const QFileInfo& version : QDir(paths.home + "/.nvm/versions/node").entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
        directories << version.filePath() + "/bin";
    directories.removeDuplicates();
    return directories;
}

void Discovery::scanAgents(Inventory& inventory, const TaskContext& task) const {
    const QStringList directories = binaryDirectories(m_paths);

    // The agents account for the first half of the scan, the other steps for the second half.
    const std::vector<const Product*> products = m_services.catalog.detectable();
    int done = 0;
    for (const Product* product : products) {
        if (task.isCancelled())
            return;
        task.report(product->name);
        task.advance(50 * done++ / static_cast<int>(products.size()), 100);
        const auto status = m_services.agents.status(*product);
        if (status && status->managed)
            inventory.items.push_back({"agent", product->id, product->name, status->version, status->binaryPath.isEmpty() ? status->record->prefix : status->binaryPath,
                                       QStringLiteral("AI Agent Manager"), toString(status->record->mode)});
        if (product->install.binary.isEmpty())
            continue;
        QSet<QString> seen;
        bool first = true;
        for (const QString& directory : directories) {
            const QFileInfo info(directory + u'/' + product->install.binary);
            const QString real = info.canonicalFilePath();
            if (real.isEmpty() || !info.isFile() || !info.isExecutable() || seen.contains(real))
                continue;
            seen.insert(real);
            const auto head = readFile(real, 4096); // Our own launchers are small shell scripts.
            if (head && head->contains("# Generated by AI Agent Manager"))
                continue;
            inventory.items.push_back({"agent", product->id, product->name, m_services.agents.probeVersion(info.filePath(), directory), info.filePath(),
                                       installSource(real, m_paths.home), first ? QString() : QStringLiteral("shadowed by an earlier copy")});
            first = false;
        }
    }
    // Python libraries of the system or user interpreter.
    if (const QString python = m_services.runner.findExecutable("python3"); !python.isEmpty()) {
        const auto output = m_services.runner.run({python, {"-I", "-c", "import importlib.metadata as m\nfor d in m.distributions():\n    print((d.metadata['Name'] or '').lower().replace('_', '-'), d.version, d.locate_file(''))"}});
        QHash<QString, const Product*> libraries;
        for (const Product* product : m_services.catalog.installable())
            if (product->install.kind == InstallKind::Pypi && product->install.binary.isEmpty())
                libraries.insert(product->install.package.toLower(), product);
        for (const QString& line : (output ? output->standardOutput : QString()).split(u'\n'))
            if (const Product* product = libraries.value(line.section(u' ', 0, 0)))
                inventory.items.push_back({"agent", product->id, product->name, line.section(u' ', 1, 1), line.section(u' ', 2), QStringLiteral("pip"), {}});
    }
    // Configuration left by tools that the catalog does not manage in depth.
    static const QHash<QString, QString> traces = {{".aider.conf.yml", "Aider"}, {".continue", "Continue"}, {".cline", "Cline"}, {".roo", "Roo Code"}, {".config/goose", "Goose"},
                                                   {".openhands", "OpenHands"}, {".cursor", "Cursor"}, {".codeium", "Windsurf"}, {".kiro", "Kiro"}, {".junie", "Junie"},
                                                   {".config/amp", "Amp"}, {".config/crush", "Crush"}, {".tabby-client", "Tabby"}, {".augment", "Augment"}, {".grok", "Grok Build"},
                                                   {".kimi", "Kimi Code"}, {".aws/amazonq", "Amazon Q"}, {".config/Claude", "Claude Desktop"}, {".lmstudio", "LM Studio"}, {".ollama", "Ollama"}};
    for (auto it = traces.cbegin(); it != traces.cend(); ++it)
        if (const QString path = m_paths.home + u'/' + it.key(); QFileInfo::exists(path))
            inventory.items.push_back({"configuration", it.value(), it.value(), {}, path, it.value(), QStringLiteral("files found")});
    for (const QString& tool : {QStringLiteral("node"), QStringLiteral("npm"), QStringLiteral("python3"), QStringLiteral("git"), QStringLiteral("uv"),
                                QStringLiteral("pipx"), QStringLiteral("docker"), QStringLiteral("podman"), QStringLiteral("ollama"), QStringLiteral("bwrap")})
        if (const QString path = m_services.runner.findExecutable(tool); !path.isEmpty())
            inventory.items.push_back({"runtime", tool, tool, m_services.agents.probeVersion(path, {}), path, {}, {}});
}

void Discovery::scanScope(Inventory& inventory, const Product& product, const QString& repository) const {
    const bool user = repository.isEmpty();
    const QString root = user ? m_paths.home : repository;
    const FileSpec& f = product.files;
    const auto file = [&](const QString& relative, const QString& name) {
        const QFileInfo info(root + u'/' + relative);
        // The modification time stands for the version, so that a manual edit is reported.
        if (!relative.isEmpty() && info.isFile())
            inventory.items.push_back({"configuration", product.id, name, info.lastModified().toUTC().toString(Qt::ISODate), info.filePath(), product.name, {}});
    };
    file(user ? f.userInstructions : f.projectInstructions, QStringLiteral("instructions"));
    file(user ? f.userSettings : f.projectSettings, QStringLiteral("settings"));
    if (const QString skills = user ? f.userSkills : f.projectSkills; !skills.isEmpty())
        for (const QFileInfo& skill : QDir(root + u'/' + skills).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
            if (const QFileInfo manifest(skill.filePath() + "/SKILL.md"); manifest.exists())
                inventory.items.push_back({"skill", skill.fileName(), skill.fileName(), manifest.lastModified().toUTC().toString(Qt::ISODate), manifest.filePath(), product.name, {}});
    if (McpManager::supports(product))
        if (const auto servers = m_services.mcp.list(product, repository))
            for (const McpServer& server : *servers)
                inventory.items.push_back({"mcp", product.id + u'/' + server.name, server.name, {}, root, product.name, server.summary()});
}

void Discovery::scanVariables(Inventory& inventory) const {
    // Only the names are kept: reading the values would copy secrets into the inventory.
    static const QRegularExpression assignment(QStringLiteral("^\\s*(?:export\\s+|set\\s+-gx\\s+)?([A-Z][A-Z0-9_]*)[= ]"));
    QHash<QString, QString> known;
    for (const Provider& provider : m_services.catalog.providers())
        for (const Product& product : provider.products)
            for (const QString& name : product.auth.apiKeyEnv)
                known.insert(name, provider.name);
    for (auto it = known.cbegin(); it != known.cend(); ++it)
        if (qEnvironmentVariableIsSet(it.key().toLatin1().constData()))
            inventory.items.push_back({"variable", it.key(), it.key(), {}, QStringLiteral("environment"), it.value(), {}});
    for (const char* name : {".bashrc", ".zshrc", ".profile", ".bash_profile", ".zshenv", ".config/fish/config.fish", ".config/environment.d/env.conf"}) {
        const QString path = m_paths.home + u'/' + QLatin1String(name);
        const auto content = readFile(path, 4 * 1024 * 1024);
        if (!content)
            continue;
        QSet<QString> reported;
        for (const QString& line : QString::fromUtf8(*content).split(u'\n'))
            if (const auto match = assignment.match(line); match.hasMatch() && known.contains(match.captured(1)) && !reported.contains(match.captured(1))) {
                reported.insert(match.captured(1));
                inventory.items.push_back({"variable", match.captured(1), match.captured(1), {}, path, known.value(match.captured(1)),
                                           QStringLiteral("stored in clear text: consider moving it to the keyring")});
            }
    }
}

Inventory Discovery::scan(const QStringList& repositories, const TaskContext& task) const {
    Inventory inventory;
    inventory.takenAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    task.report(QStringLiteral("Agents and runtimes"));
    scanAgents(inventory, task);

    task.report(QStringLiteral("Configurations"));
    task.advance(55, 100);
    static const QHash<QString, QStringList> logins = {{"claude-code", {".claude/.credentials.json"}}, {"codex", {".codex/auth.json"}}, {"gemini-cli", {".gemini/oauth_creds.json"}},
                                                       {"qwen-code", {".qwen/oauth_creds.json"}}, {"opencode", {".local/share/opencode/auth.json"}}, {"mistral-vibe", {".vibe/.env"}}};
    for (const Product* product : m_services.catalog.agents()) {
        const QFileInfo home(m_paths.home + u'/' + product->files.home);
        if (home.isDir())
            inventory.items.push_back({"configuration", product->id, QStringLiteral("directory"), {}, home.filePath(), product->name, {}});
        for (const QString& file : logins.value(product->id))
            if (QFileInfo::exists(m_paths.home + u'/' + file))
                inventory.items.push_back({"login", product->id, product->name, {}, m_paths.home + u'/' + file, product->name, QStringLiteral("signed in with the vendor tool")});
        scanScope(inventory, *product, {});
        for (const QString& repository : repositories)
            scanScope(inventory, *product, repository);
    }
    for (const QString& scope : QStringList{QString()} + repositories) {
        if (!scope.isEmpty() && !QFileInfo(scope).isDir())
            continue;
        if (const auto hooks = m_services.hooks.list(scope))
            for (const Hook& hook : *hooks)
                inventory.items.push_back({"hook", hook.key(), hook.event, hook.enabled ? QStringLiteral("enabled") : QStringLiteral("disabled"),
                                           scope.isEmpty() ? m_paths.home : scope, hook.productId, hook.description});
        if (!scope.isEmpty())
            inventory.items.push_back({"repository", scope, QFileInfo(scope).fileName(), {}, scope, {}, {}});
    }
    scanVariables(inventory);

    task.report(QStringLiteral("Editors and extensions"));
    task.advance(70, 100);
    for (const IdeEditor& editor : m_services.ide.detect()) {
        if (editor.path.isEmpty() || task.isCancelled())
            continue;
        inventory.items.push_back({"editor", editor.id, editor.name, {}, editor.path, editor.vendor, {}});
        if (editor.family != u"vscode")
            continue;
        if (const auto installed = m_services.ide.installed(editor))
            for (const IdeExtension& extension : m_services.ide.extensions())
                if (const auto it = installed->constFind(extension.id.toLower()); it != installed->cend())
                    inventory.items.push_back({"extension", extension.id, extension.name, *it, editor.id, editor.name, {}});
    }
    task.report(QStringLiteral("Local models"));
    task.advance(90, 100);
    for (const LocalModel& model : ModelInventory(m_paths.home).scan())
        inventory.items.push_back({"model", model.name, model.name, model.version, model.path, model.engine, model.installedAt});
    task.advance(100, 100);
    // Items of one category stay together, whatever the order in which they were found.
    static const QStringList order = {"agent", "runtime", "configuration", "login", "variable", "skill", "hook", "mcp", "editor", "extension", "model", "repository"};
    std::ranges::stable_sort(inventory.items, {}, [](const InventoryItem& item) { return order.indexOf(item.category); });
    return inventory;
}

std::vector<InventoryChange> Discovery::compare(const Inventory& before, const Inventory& after) {
    QHash<QString, InventoryItem> old;
    for (const InventoryItem& item : before.items)
        old.insert(item.key(), item);
    std::vector<InventoryChange> changes;
    QSet<QString> current;
    for (const InventoryItem& item : after.items) {
        current.insert(item.key());
        const auto it = old.constFind(item.key());
        if (it == old.cend())
            changes.push_back({InventoryChange::Kind::Added, {}, item});
        else if (!(*it == item))
            changes.push_back({InventoryChange::Kind::Modified, *it, item});
    }
    for (const InventoryItem& item : before.items)
        if (!current.contains(item.key()))
            changes.push_back({InventoryChange::Kind::Removed, item, {}});
    return changes;
}

Result<SyncReport> Discovery::synchronize(const QStringList& repositories, const TaskContext& task) const {
    SyncReport report;
    report.firstRun = !QFileInfo::exists(snapshotFile());
    report.current = scan(repositories, task);
    // A partial scan must not replace the snapshot: everything missing would look removed.
    if (task.isCancelled())
        return fail(ErrorCode::Cancelled, QStringLiteral("Operation cancelled"));
    if (!report.firstRun)
        if (const auto previous = readJsonObject(snapshotFile()))
            report.changes = compare(Inventory::fromJson(*previous), report.current);
    if (const Status status = writeJsonObject(snapshotFile(), report.current.toJson(), true); !status)
        return std::unexpected(status.error());
    return report;
}

std::optional<Inventory> Discovery::lastInventory() const {
    const auto object = readJsonObject(snapshotFile());
    return object ? std::optional(Inventory::fromJson(*object)) : std::nullopt;
}

QStringList Discovery::suggestRepositories(const SessionIndex& index) const {
    QStringList result;
    const auto directories = index.directories();
    if (!directories)
        return result;
    for (const QString& directory : *directories) {
        QDir dir(directory);
        while (dir.exists() && dir.path() != m_paths.home && !dir.isRoot()) {
            if (QFileInfo::exists(dir.filePath(".git"))) {
                if (!result.contains(dir.path()))
                    result << dir.path();
                break;
            }
            if (!dir.cdUp())
                break;
        }
    }
    return result;
}

} // namespace aam
