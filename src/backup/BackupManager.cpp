// SPDX-License-Identifier: MIT
#include "backup/BackupManager.h"

#include "core/FileUtil.h"
#include "core/Jsonc.h"
#include "core/Redactor.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <archive.h>
#include <archive_entry.h>
#include <algorithm>
#include <functional>
#include <memory>

namespace aam {
namespace {

const QString kMask = QStringLiteral("[REDACTED]");
const QString kHomePrefix = QStringLiteral("home/");
const QString kLibraryPrefix = QStringLiteral("library/");
constexpr qint64 kMaxFile = 512LL * 1024 * 1024;
constexpr qint64 kMaxTotal = 8LL * 1024 * 1024 * 1024;

QString digest(const QByteArray& data) { return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex()); }

/// RAII ZIP writer.
class ArchiveWriter {
public:
    explicit ArchiveWriter(const QString& path, bool zip, const QString& passphrase) : m_archive(archive_write_new()) {
        if (zip) {
            archive_write_set_format_zip(m_archive);
        } else {
            m_ok = archive_write_set_format_pax_restricted(m_archive) == ARCHIVE_OK && archive_write_add_filter_gzip(m_archive) == ARCHIVE_OK;
        }
        if (!passphrase.isEmpty()) {
            m_ok = m_ok && archive_write_set_options(m_archive, "zip:encryption=aes256") == ARCHIVE_OK &&
                   archive_write_set_passphrase(m_archive, passphrase.toUtf8().constData()) == ARCHIVE_OK;
        }
        m_ok = m_ok && archive_write_open_filename(m_archive, path.toUtf8().constData()) == ARCHIVE_OK;
    }
    ~ArchiveWriter() { archive_write_free(m_archive); }
    ArchiveWriter(const ArchiveWriter&) = delete;
    ArchiveWriter& operator=(const ArchiveWriter&) = delete;

    Status add(const QString& name, const QByteArray& data, bool executable = false) {
        if (!m_ok)
            return error();
        archive_entry* entry = archive_entry_new();
        archive_entry_set_pathname_utf8(entry, name.toUtf8().constData());
        archive_entry_set_size(entry, data.size());
        archive_entry_set_filetype(entry, AE_IFREG);
        archive_entry_set_perm(entry, executable ? 0700 : 0600);
        archive_entry_set_mtime(entry, QDateTime::currentSecsSinceEpoch(), 0);
        const bool written = archive_write_header(m_archive, entry) == ARCHIVE_OK && archive_write_data(m_archive, data.constData(), static_cast<size_t>(data.size())) == data.size();
        archive_entry_free(entry);
        return written ? Status{} : error();
    }
    Status close() { return m_ok && archive_write_close(m_archive) == ARCHIVE_OK ? Status{} : error(); }

private:
    Status error() const {
        const char* text = archive_error_string(m_archive);
        return fail(ErrorCode::Io, QStringLiteral("Cannot write the archive"), QString::fromUtf8(text != nullptr ? text : "encryption is not available"));
    }
    archive* m_archive;
    bool m_ok{true};
};

struct ArchiveItem {
    QString name;
    QByteArray data;
    bool executable{false};
};

/// Gives the regular files accepted by @p wanted, one at a time: an archive may be larger than
/// the memory. Links, devices, unsafe names and oversized entries are rejected.
Status readArchive(const QString& path, const QString& passphrase, const TaskContext& task, const std::function<bool(const QString&)>& wanted,
                   const std::function<Status(ArchiveItem)>& visit) {
    const std::unique_ptr<archive, decltype(&archive_read_free)> reader(archive_read_new(), &archive_read_free);
    archive_read_support_format_zip(reader.get());
    archive_read_support_format_tar(reader.get());
    archive_read_support_filter_gzip(reader.get());
    if (!passphrase.isEmpty())
        archive_read_add_passphrase(reader.get(), passphrase.toUtf8().constData());
    const auto broken = [&](const QString& what) {
        const QString detail = QString::fromUtf8(archive_error_string(reader.get()));
        if (detail.contains(QStringLiteral("assphrase")))
            return fail(ErrorCode::Authentication, QStringLiteral("The archive is encrypted: the passphrase is missing or wrong"));
        return fail(ErrorCode::Integrity, what, detail);
    };
    if (archive_read_open_filename(reader.get(), path.toUtf8().constData(), 65536) != ARCHIVE_OK)
        return broken(QStringLiteral("Cannot open the archive"));
    qint64 total = 0;
    archive_entry* entry = nullptr;
    while (true) {
        if (task.isCancelled())
            return fail(ErrorCode::Cancelled, QStringLiteral("Operation cancelled"));
        const int rc = archive_read_next_header(reader.get(), &entry);
        if (rc == ARCHIVE_EOF)
            return {};
        if (rc != ARCHIVE_OK)
            return broken(QStringLiteral("The archive is damaged"));
        const char* raw = archive_entry_pathname_utf8(entry);
        const QString name = QString::fromUtf8(raw != nullptr ? raw : archive_entry_pathname(entry));
        if (archive_entry_filetype(entry) != AE_IFREG)
            return fail(ErrorCode::Integrity, QStringLiteral("The archive holds an unexpected type of entry"), name);
        if (name.startsWith(u'/') || name.contains(u'\\') || name.split(u'/').contains(QStringLiteral("..")))
            return fail(ErrorCode::Integrity, QStringLiteral("The archive holds an unsafe path"), name);
        if (!wanted(name))
            continue;
        QByteArray data;
        char buffer[65536];
        la_ssize_t count = 0;
        while ((count = archive_read_data(reader.get(), buffer, sizeof buffer)) > 0) {
            data.append(buffer, count);
            total += count;
            // The announced size cannot be trusted: count what is really extracted.
            if (data.size() > kMaxFile || total > kMaxTotal)
                return fail(ErrorCode::Integrity, QStringLiteral("The archive is too large"), name);
        }
        if (count < 0)
            return broken(QStringLiteral("The archive is damaged"));
        if (const Status status = visit({name, std::move(data), (archive_entry_perm(entry) & 0100) != 0}); !status)
            return status;
    }
}

/// Credentials and private keys, whatever the directory. Never exported, never imported.
bool isPrivate(const QString& path) {
    static const QSet<QString> names = {".credentials.json", "auth.json", "oauth_creds.json", "google_accounts.json", ".env", "id_rsa", "id_ed25519", "id_ecdsa"};
    const QStringList parts = path.split(u'/');
    const QString& name = parts.last();
    return names.contains(name) || name.endsWith(QStringLiteral(".key")) || name.endsWith(QStringLiteral(".p12")) || parts.contains(QStringLiteral(".git"));
}

bool matches(const QString& entry, const QString& relative) {
    if (entry.endsWith(u'/'))
        return relative.startsWith(entry);
    const qsizetype star = entry.indexOf(u'*');
    if (star < 0)
        return relative == entry;
    return relative.size() >= entry.size() && relative.startsWith(entry.left(star)) && relative.endsWith(entry.mid(star + 1)) && relative.indexOf(u'/', star) < 0;
}

/// Settings are merged with the local ones; every other file is replaced as a whole.
bool isSettings(const Catalog& catalog, const QString& relative) {
    if (!relative.endsWith(QStringLiteral(".json")))
        return false;
    for (const Product* product : catalog.agents())
        if (relative == product->files.userSettings || relative == product->files.userMcp || product->backup.value("settings").contains(relative))
            return true;
    return false;
}

/// Files of the home directory named in a hook command.
QStringList scriptsOf(const QString& command, const QString& home) {
    static const QRegularExpression token(QStringLiteral("(?:~|\\$HOME|\\$\\{HOME\\}|/)[^\\s\"';|&<>()]*"));
    QStringList result;
    for (auto it = token.globalMatch(command); it.hasNext();) {
        QString path = it.next().captured();
        path.replace(QRegularExpression(QStringLiteral("^(?:~|\\$HOME|\\$\\{HOME\\})")), home);
        if (path.startsWith(home + u'/') && QFileInfo(path).isFile())
            result << path.mid(home.size() + 1);
    }
    return result;
}

/// Fills the values masked at export time with the ones already present on this computer.
QJsonValue restoreMasked(const QJsonValue& incoming, const QJsonValue& local) {
    if (incoming.isString())
        return incoming.toString().contains(kMask) ? local : incoming; // Undefined when absent: the member is dropped.
    if (incoming.isObject()) {
        QJsonObject result;
        const QJsonObject source = incoming.toObject();
        for (auto it = source.begin(); it != source.end(); ++it)
            if (const QJsonValue value = restoreMasked(it.value(), local.toObject().value(it.key())); !value.isUndefined())
                result.insert(it.key(), value);
        return result;
    }
    if (incoming.isArray()) {
        QJsonArray result;
        for (const QJsonValue& item : incoming.toArray())
            if (const QJsonValue value = restoreMasked(item, QJsonValue(QJsonValue::Undefined)); !value.isUndefined())
                result.append(value);
        return result;
    }
    return incoming;
}

} // namespace

QString BackupManager::encodeProjectDirectory(const QString& path) {
    static const QRegularExpression other(QStringLiteral("[^A-Za-z0-9]"));
    return QString(path).replace(other, QStringLiteral("-"));
}

QByteArray BackupManager::rewritePaths(QByteArray content, const QHash<QString, QString>& pathMap) {
    // Longest first: a repository inside the home directory wins over the home directory.
    QStringList sources = pathMap.keys();
    std::ranges::sort(sources, [](const QString& a, const QString& b) { return a.size() > b.size(); });
    // Two passes through unique markers avoid rewriting a path that was just inserted.
    for (qsizetype i = 0; i < sources.size(); ++i) {
        const QByteArray from = sources[i].toUtf8();
        const QByteArray marker = "\x01" + QByteArray::number(i) + "\x02";
        if (from.isEmpty())
            continue;
        QByteArray out;
        qsizetype last = 0;
        for (qsizetype at = content.indexOf(from); at >= 0; at = content.indexOf(from, at + from.size())) {
            const char next = at + from.size() < content.size() ? content[at + from.size()] : '\0';
            const char previous = at > 0 ? content[at - 1] : '\0';
            if (isalnum(static_cast<unsigned char>(next)) || next == '-' || next == '_' || next == '.' || isalnum(static_cast<unsigned char>(previous)))
                continue;
            out += content.mid(last, at - last) + marker;
            last = at + from.size();
        }
        if (last > 0)
            content = out + content.mid(last);
    }
    for (qsizetype i = 0; i < sources.size(); ++i)
        content.replace("\x01" + QByteArray::number(i) + "\x02", pathMap.value(sources[i]).toUtf8());
    return content;
}

QJsonValue BackupManager::withoutSecrets(const QJsonValue& value) {
    static const QRegularExpression sensitive(QStringLiteral("(?i)(key|token|secret|password|authorization|credential|cookie)$"));
    if (value.isString())
        return redactSecrets(value.toString());
    if (value.isArray()) {
        QJsonArray result;
        for (const QJsonValue& item : value.toArray())
            result.append(withoutSecrets(item));
        return result;
    }
    if (value.isObject()) {
        QJsonObject result;
        const QJsonObject source = value.toObject();
        for (auto it = source.begin(); it != source.end(); ++it) {
            // "${VARIABLE}" is a reference, not a secret.
            const bool hide = it.value().isString() && !it.value().toString().isEmpty() && !it.value().toString().startsWith(QStringLiteral("${")) && sensitive.match(it.key()).hasMatch();
            result.insert(it.key(), hide ? QJsonValue(kMask) : withoutSecrets(it.value()));
        }
        return result;
    }
    return value;
}

std::vector<BackupManager::Source> BackupManager::collect(const BackupOptions& options) const {
    std::vector<Source> sources;
    QSet<QString> seen;
    const auto add = [&](const QString& relative, Source::Kind kind, const QString& mcpKey = {}) {
        const QFileInfo info(m_paths.home + u'/' + relative);
        if (relative.isEmpty() || seen.contains(relative) || !info.isFile() || isPrivate(relative) || isPrivate(info.canonicalFilePath()))
            return;
        seen.insert(relative);
        sources.push_back({kHomePrefix + relative, info.filePath(), kind, mcpKey, info.isExecutable()});
    };
    const QDir home(m_paths.home);
    const auto addTree = [&](const QString& relative, const QStringList& patterns, Source::Kind kind) {
        if (relative.isEmpty())
            return;
        // Skills are often links to a shared directory.
        QDirIterator it(home.filePath(relative), patterns, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories | QDirIterator::FollowSymlinks);
        while (it.hasNext())
            add(home.relativeFilePath(it.next()), kind);
    };
    const auto addGroup = [&](const Product& product, const QString& group) {
        for (const QString& entry : product.backup.value(group)) {
            const QString name = entry.section(u'/', -1);
            if (name.contains(u'*')) {
                const QString directory = entry.section(u'/', 0, -2);
                for (const QString& file : QDir(home.filePath(directory)).entryList({name}, QDir::Files | QDir::Hidden))
                    add(directory + u'/' + file, Source::Kind::Text);
            } else if (!name.isEmpty()) {
                add(entry, entry.endsWith(QStringLiteral(".jsonl")) ? Source::Kind::Session : isSettings(m_catalog, entry) ? Source::Kind::Json : Source::Kind::Text);
            } else {
                QDirIterator it(home.filePath(entry), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
                while (it.hasNext()) {
                    const QString file = home.relativeFilePath(it.next());
                    // The memories next to the sessions have their own choice.
                    if (group != u"sessions" || !file.contains(QStringLiteral("/memory/")))
                        add(file, file.endsWith(QStringLiteral(".jsonl")) ? Source::Kind::Session : Source::Kind::Text);
                }
            }
        }
    };
    for (const Product* product : m_catalog.agents()) {
        if (!options.products.isEmpty() && !options.products.contains(product->id))
            continue;
        const FileSpec& f = product->files;
        if (options.instructions) {
            add(f.userInstructions, Source::Kind::Text);
            for (const QString& directory : {f.userSkills, f.userCommands, f.userAgents})
                addTree(directory, {"*"}, Source::Kind::Text);
            addGroup(*product, "instructions");
        }
        if (options.settings) {
            // ~/.claude.json also holds the account and the history: only its server list is exported.
            if (f.userSettings.endsWith(QStringLiteral(".json")))
                add(f.userSettings, Source::Kind::Json);
            else
                add(f.userSettings, Source::Kind::Text);
            if (f.userMcp != f.userSettings)
                add(f.userMcp, Source::Kind::McpSubset, f.mcpKey);
            addGroup(*product, "settings");
        }
        if (options.hooks)
            addGroup(*product, "hooks");
        if (options.memories)
            addGroup(*product, "memories");
        if (options.memories && product->id == u"claude-code") {
            QDirIterator it(m_paths.home + "/.claude/projects", QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext())
                if (const QString path = it.next(); path.contains(QStringLiteral("/memory/")))
                    add(home.relativeFilePath(path), Source::Kind::Text);
        }
        if (options.sessions) {
            if (product->sessions.format == u"opencode")
                continue; // A live SQLite database cannot be copied file by file.
            addTree(product->sessions.directory, {"*.jsonl", "session-*.json", "meta.json"}, Source::Kind::Session);
            addGroup(*product, "sessions");
        }
    }
    if (options.instructions) {
        const QDir library(m_paths.libraryDir());
        QDirIterator it(library.path(), QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            sources.push_back({kLibraryPrefix + library.relativeFilePath(path), path, Source::Kind::Text, {}, it.fileInfo().isExecutable()});
        }
    }
    return sources;
}

QString BackupManager::fileName(const QString& extension, const QString& host, const QDateTime& time) {
    static const QRegularExpression unsafe(QStringLiteral("[^A-Za-z0-9._-]+"));
    QString name = host;
    name.replace(unsafe, QStringLiteral("-"));
    return QStringLiteral("ai-agents-%1-%2.%3").arg(name.isEmpty() ? QStringLiteral("computer") : name, time.toString(QStringLiteral("yyyyMMdd-HHmmss")), extension);
}

Result<BackupManifest> BackupManager::exportTo(const QString& file, const BackupOptions& options, const QJsonObject& agents, const TaskContext& task) {
    if (options.sessions)
        if (const Status status = m_policy.checkSessionExport(); !status)
            return std::unexpected(status.error());
    const bool zip = file.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive);
    if (!zip && !file.endsWith(QStringLiteral(".tar.gz"), Qt::CaseInsensitive))
        return fail(ErrorCode::InvalidArgument, QStringLiteral("The archive name must end with .zip or .tar.gz"), file);
    if (!zip && !options.passphrase.isEmpty())
        return fail(ErrorCode::Unsupported, QStringLiteral("A .tar.gz archive cannot be encrypted"), {}, QStringLiteral("Use the ZIP format with a password"));
    if (!QDir().mkpath(QFileInfo(file).absolutePath()))
        return fail(ErrorCode::Io, QStringLiteral("Cannot create directory"), QFileInfo(file).absolutePath());
    BackupManifest manifest;
    manifest.createdAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    manifest.application = QStringLiteral(AAM_VERSION);
    manifest.home = m_paths.home;
    manifest.agents = agents;
    manifest.products = options.products;

    const QString temporary = file + ".part";
    const auto cleanup = std::unique_ptr<const QString, void (*)(const QString*)>(&temporary, [](const QString* path) { QFile::remove(*path); });
    QJsonObject digests;
    {
        ArchiveWriter writer(temporary, zip, options.passphrase);
        const auto store = [&](const QString& name, const QByteArray& data, bool executable = false) {
            digests.insert(name, digest(data));
            return writer.add(name, data, executable);
        };
        if (const Status status = writer.add("README.txt", "Export of AI Agent Manager. Import it with the application or with 'aamctl import'.\nCredentials are not included.\n"); !status)
            return std::unexpected(status.error());
        QFile::setPermissions(temporary, QFile::ReadOwner | QFile::WriteOwner);
        const std::vector<Source> sources = collect(options);
        int done = 0;
        for (const Source& source : sources) {
            task.advance(done++, static_cast<int>(sources.size()));
            if (task.isCancelled())
                return fail(ErrorCode::Cancelled, QStringLiteral("Operation cancelled"));
            auto data = readFile(source.file, kMaxFile);
            if (!data) {
                task.report(data.error().describe());
                continue;
            }
            if (source.kind == Source::Kind::Json || source.kind == Source::Kind::McpSubset) {
                const auto object = jsonc::parse(*data);
                if (!object) {
                    task.report(QStringLiteral("Skipped, invalid JSON: %1").arg(source.file));
                    continue;
                }
                QJsonObject kept = *object;
                if (source.kind == Source::Kind::McpSubset) {
                    if (!object->contains(source.mcpKey))
                        continue;
                    kept = {{source.mcpKey, object->value(source.mcpKey)}};
                }
                if (source.archivePath.endsWith(QStringLiteral(".local.json")) && !kept.value("hooks").toObject().isEmpty())
                    task.report(QStringLiteral("The hooks of this file are not exported: %1").arg(source.file));
                kept.remove("hooks"); // Exported apart, because hooks are imported disabled.
                *data = QJsonDocument(withoutSecrets(kept).toObject()).toJson();
            } else if (source.kind == Source::Kind::Session && source.file.endsWith(QStringLiteral(".jsonl"))) {
                QByteArray clean;
                for (const QByteArray& line : data->split('\n')) {
                    const QByteArray safe = redactSecrets(QString::fromUtf8(line)).toUtf8();
                    // Never write a line that the masking would have made invalid.
                    if (!line.isEmpty() && (safe == line || QJsonDocument::fromJson(safe).isObject()))
                        clean += safe + '\n';
                }
                *data = clean;
            } else if (const QString text = QString::fromUtf8(*data); text.toUtf8() == *data) {
                *data = redactSecrets(text).toUtf8(); // Binary assets of a skill are copied as they are.
            }
            if (const Status status = store(source.archivePath, *data, source.executable); !status)
                return std::unexpected(status.error());
            if (++manifest.fileCount % 25 == 0)
                task.report(QString::number(manifest.fileCount));
        }
        if (options.hooks) {
            const auto hooks = m_hooks.exportHooks({});
            if (!hooks)
                return std::unexpected(hooks.error());
            for (const QJsonValue& hook : hooks->value("hooks").toArray())
                for (const QString& script : scriptsOf(hook.toObject().value("command").toString(), m_paths.home))
                    if (!digests.contains(kHomePrefix + script))
                        task.report(QStringLiteral("Used by a hook but outside the directories of the agents, copy it yourself: ~/%1").arg(script));
            if (const Status status = store("hooks.json", QJsonDocument(*hooks).toJson()); !status)
                return std::unexpected(status.error());
        }
        const QJsonObject json{{"schema", manifest.schema}, {"kind", "aam-backup"}, {"createdAt", manifest.createdAt}, {"application", manifest.application}, {"home", manifest.home},
                               {"products", QJsonArray::fromStringList(manifest.products)}, {"agents", agents}, {"sha256", digests}};
        if (const Status status = writer.add("manifest.json", QJsonDocument(json).toJson()); !status)
            return std::unexpected(status.error());
        if (const Status status = writer.close(); !status)
            return std::unexpected(status.error());
    }
    QFile::remove(file);
    if (!QFile::rename(temporary, file))
        return fail(ErrorCode::Io, QStringLiteral("Cannot write file"), file);
    return manifest;
}

bool BackupManager::isAllowedTarget(const QString& relative) const {
    // An archive may only write where an export reads: never ~/.bashrc or ~/.ssh.
    if (isPrivate(relative))
        return false;
    for (const Product* product : m_catalog.agents()) {
        const FileSpec& f = product->files;
        for (const QString& file : {f.userInstructions, f.userSettings, f.userMcp})
            if (relative == file && !file.isEmpty())
                return true;
        for (const QString& directory : {f.userSkills, f.userCommands, f.userAgents, product->sessions.directory})
            if (!directory.isEmpty() && relative.startsWith(directory + u'/'))
                return true;
        for (const QStringList& group : product->backup)
            for (const QString& entry : group)
                if (matches(entry, relative))
                    return true;
    }
    return false;
}

namespace {

/// Content to write: paths of this computer, and local values where the export was masked.
Result<QByteArray> adapt(QByteArray data, bool isJson, const QHash<QString, QString>& pathMap, const QByteArray& local) {
    data = BackupManager::rewritePaths(std::move(data), pathMap);
    if (!isJson)
        return data;
    // Merge at the top level: members that the export does not know are preserved.
    const auto mine = jsonc::parse(local);
    const auto theirs = jsonc::parse(data);
    if (!mine || !theirs)
        return fail(ErrorCode::Parse, QStringLiteral("Invalid JSON"));
    QByteArray merged = local;
    const QJsonObject restored = restoreMasked(*theirs, *mine).toObject();
    for (auto it = restored.begin(); it != restored.end(); ++it)
        if (mine->value(it.key()) != it.value())
            merged = jsonc::setMember(merged, it.key(), it.value()).value_or(merged);
    return merged;
}

} // namespace

Result<ImportPreview> BackupManager::preview(const QString& file, const QString& passphrase, const QHash<QString, QString>& pathMap, const TaskContext& task) const {
    ImportPreview preview;
    preview.file = file;
    preview.passphrase = passphrase;
    // The manifest is the last entry, because it holds the checksums of the others.
    QJsonObject manifest;
    const Status found = readArchive(file, passphrase, task, [](const QString& name) { return name == u"manifest.json"; }, [&](ArchiveItem item) -> Status {
        manifest = QJsonDocument::fromJson(item.data).object();
        return {};
    });
    if (!found)
        return std::unexpected(found.error());
    if (manifest.value("kind").toString() != u"aam-backup")
        return fail(ErrorCode::Parse, QStringLiteral("This file is not an export of AI Agent Manager"), file);
    if (manifest.value("schema").toInt() > preview.manifest.schema)
        return fail(ErrorCode::Unsupported, QStringLiteral("The export comes from a newer version"));
    const QJsonObject digests = manifest.value("sha256").toObject();
    preview.manifest.createdAt = manifest.value("createdAt").toString();
    preview.manifest.application = manifest.value("application").toString();
    preview.manifest.home = manifest.value("home").toString();
    preview.manifest.products = toStringList(manifest.value("products"));
    preview.manifest.agents = manifest.value("agents").toObject();
    preview.manifest.fileCount = static_cast<int>(digests.size());

    QHash<QString, QString>& map = preview.pathMap;
    map = pathMap;
    if (!preview.manifest.home.isEmpty() && !map.contains(preview.manifest.home))
        map.insert(preview.manifest.home, m_paths.home);
    map.removeIf([](const auto it) { return it.key() == it.value(); });
    QHash<QString, QString> encodedMap;
    for (auto it = map.cbegin(); it != map.cend(); ++it)
        encodedMap.insert(encodeProjectDirectory(it.key()), encodeProjectDirectory(it.value()));

    qsizetype count = 0;
    const auto isContent = [](const QString& name) { return name != u"manifest.json" && name != u"README.txt"; };
    const Status read = readArchive(file, passphrase, task, isContent, [&](ArchiveItem entry) -> Status {
        task.advance(static_cast<int>(++count), preview.manifest.fileCount);
        const QString& name = entry.name;
        if (digests.value(name).toString() != digest(entry.data))
            return fail(ErrorCode::Integrity, QStringLiteral("A file does not match its checksum"), name);
        if (name == u"hooks.json") {
            preview.hooks = QJsonDocument::fromJson(rewritePaths(entry.data, map)).object();
            return {};
        }
        ImportItem item;
        item.archivePath = name;
        item.digest = digests.value(name).toString().toLatin1();
        item.executable = entry.executable;
        if (name.startsWith(kLibraryPrefix) && !isPrivate(name)) {
            item.target = m_paths.libraryDir() + u'/' + name.mid(kLibraryPrefix.size());
        } else {
            QString relative = name.mid(kHomePrefix.size());
            if (!name.startsWith(kHomePrefix) || !isAllowedTarget(relative)) {
                preview.warnings << QStringLiteral("Ignored, unexpected location: %1").arg(name);
                return {};
            }
            item.isJson = isSettings(m_catalog, relative);
            // .claude/projects/<encoded directory>/... follows the renamed directory.
            const QString projects = QStringLiteral(".claude/projects/");
            if (relative.startsWith(projects)) {
                const QString encoded = relative.section(u'/', 2, 2);
                QString best;
                for (auto it = encodedMap.cbegin(); it != encodedMap.cend(); ++it)
                    if ((encoded == it.key() || encoded.startsWith(it.key() + u'-')) && it.key().size() > best.size())
                        best = it.key();
                if (!best.isEmpty())
                    relative = projects + encodedMap.value(best) + encoded.mid(best.size()) + u'/' + relative.section(u'/', 3);
            }
            item.target = m_paths.home + u'/' + relative;
        }
        const auto local = readFile(item.target, kMaxFile);
        const auto content = adapt(std::move(entry.data), item.isJson, map, local.value_or(QByteArray()));
        if (!content) {
            preview.warnings << QStringLiteral("Ignored, invalid JSON: %1").arg(item.target);
            return {};
        }
        item.state = !QFileInfo::exists(item.target) ? ImportItem::State::New : local && *local == *content ? ImportItem::State::Identical : ImportItem::State::Conflict;
        preview.items.push_back(std::move(item));
        return {};
    });
    if (!read)
        return std::unexpected(read.error());
    if (count != digests.size())
        return fail(ErrorCode::Integrity, QStringLiteral("The archive does not match its manifest"));
    return preview;
}

Result<ImportReport> BackupManager::import(const ImportPreview& preview, ConflictPolicy conflicts, const TaskContext& task) {
    ImportReport report;
    QHash<QString, const ImportItem*> selected;
    for (const ImportItem& item : preview.items) {
        if (item.state == ImportItem::State::Identical || (item.state == ImportItem::State::Conflict && conflicts == ConflictPolicy::Keep))
            ++report.kept;
        else
            selected.insert(item.archivePath, &item);
    }
    const auto total = static_cast<int>(selected.size());
    if (total > 0) {
        const Status status = readArchive(preview.file, preview.passphrase, task, [&](const QString& name) { return selected.contains(name); }, [&](ArchiveItem entry) -> Status {
            const ImportItem& item = *selected.value(entry.name);
            if (item.digest != digest(entry.data).toLatin1())
                return fail(ErrorCode::Integrity, QStringLiteral("The archive changed since the preview"), entry.name);
            const auto content = adapt(std::move(entry.data), item.isJson, preview.pathMap, readFile(item.target, kMaxFile).value_or(QByteArray()));
            if (!content)
                return std::unexpected(content.error());
            if (QFileInfo::exists(item.target))
                if (const auto copy = backupFile(item.target); !copy)
                    return std::unexpected(copy.error());
            if (const Status written = writeFile(item.target, *content, true); !written)
                return written;
            if (item.executable)
                QFile::setPermissions(item.target, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            task.advance(++report.written, total);
            return {};
        });
        if (!status) {
            Error error = status.error();
            if (error.code == ErrorCode::Cancelled)
                error.detail = QStringLiteral("%1 files were already imported").arg(report.written);
            return std::unexpected(error);
        }
        if (report.written != total)
            return fail(ErrorCode::Integrity, QStringLiteral("The archive changed since the preview"), preview.file);
    }
    if (!preview.hooks.isEmpty()) {
        const auto count = m_hooks.importHooks({}, preview.hooks);
        if (!count)
            return std::unexpected(count.error());
        report.hooks = *count;
    }
    return report;
}

} // namespace aam
