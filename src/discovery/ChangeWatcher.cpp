// SPDX-License-Identifier: MIT
#include "discovery/ChangeWatcher.h"

#include "core/FileUtil.h"
#include "discovery/Discovery.h"
#include "models/ModelInventory.h"
#include "sessions/SessionReader.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <algorithm>
#include <tuple>

namespace aam {
namespace {

/// "<modification time>:<size>"
QString stamp(const QFileInfo& info) {
    return QString::number(info.lastModified().toMSecsSinceEpoch()) + u':' + QString::number(info.size());
}

/// The definitions may hold credentials: only a digest is kept.
QString digest(const QJsonObject& object) {
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(object).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}

} // namespace

QJsonObject WatchSnapshot::toJson() const {
    QJsonArray array;
    for (auto it = entries.cbegin(); it != entries.cend(); ++it)
        array.append(QJsonArray{static_cast<int>(it.key().area), it.key().scope, it.key().name, it.value()});
    return {{"schema", 1}, {"entries", array}};
}

WatchSnapshot WatchSnapshot::fromJson(const QJsonObject& object) {
    WatchSnapshot snapshot;
    for (const QJsonValue& value : object.value("entries").toArray()) {
        const QJsonArray entry = value.toArray();
        const int area = entry.at(0).toInt(-1);
        if (entry.size() == 4 && area >= 0 && area <= static_cast<int>(WatchArea::Mcp))
            snapshot.entries.insert({static_cast<WatchArea>(area), entry.at(1).toString(), entry.at(2).toString()}, entry.at(3).toString());
    }
    return snapshot;
}

void WatchSnapshot::replaceArea(WatchArea area, const WatchSnapshot& other) {
    entries.removeIf([area](const auto& it) { return it.key().area == area; });
    for (auto it = other.entries.cbegin(); it != other.entries.cend(); ++it)
        if (it.key().area == area)
            entries.insert(it.key(), it.value());
}

void WatchSnapshot::absorb(const WatchSnapshot& before, const WatchSnapshot& after) {
    for (auto it = after.entries.cbegin(); it != after.entries.cend(); ++it)
        if (it.key().area != WatchArea::Sessions && before.entries.value(it.key()) != it.value())
            entries.insert(it.key(), it.value());
    for (auto it = before.entries.cbegin(); it != before.entries.cend(); ++it)
        if (it.key().area != WatchArea::Sessions && !after.entries.contains(it.key()))
            entries.remove(it.key());
}

WatchSnapshot ChangeWatcher::capture(const QStringList& repositories) const {
    WatchSnapshot snapshot;
    const auto add = [&](WatchArea area, const QString& scope, const QString& name, const QString& fingerprint) { snapshot.entries.insert({area, scope, name}, fingerprint); };

    const QStringList directories = Discovery::binaryDirectories(m_paths);
    for (const Product* product : m_services.catalog.detectable()) {
        if (product->install.binary.isEmpty())
            continue;
        QStringList copies;
        for (const QString& directory : directories) {
            // The target of a link changes when a vendor tool updates itself.
            const QFileInfo real(QFileInfo(directory + u'/' + product->install.binary).canonicalFilePath());
            if (real.isFile() && real.isExecutable())
                copies << real.filePath() + u':' + stamp(real);
        }
        copies.removeDuplicates();
        copies.sort(); // The order of PATH depends on how the application was started.
        if (!copies.isEmpty())
            add(WatchArea::Agents, {}, product->id, copies.join(u'|'));
    }
    for (const IdeEditor& editor : m_services.ide.editors()) {
        if (editor.extensions.isEmpty())
            continue;
        // One directory by extension and version.
        const QString root = m_paths.home + u'/' + editor.extensions;
        const QStringList names = QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const IdeExtension& extension : m_services.ide.extensions())
            if (const QStringList versions = names.filter(QRegularExpression(u'^' + QRegularExpression::escape(extension.id) + QStringLiteral("-\\d"), QRegularExpression::CaseInsensitiveOption)); !versions.isEmpty())
                add(WatchArea::Editors, {}, root + u'/' + extension.id, versions.join(u'|'));
    }
    for (const LocalModel& model : ModelInventory(m_paths.home).scan())
        add(WatchArea::Models, {}, model.path, model.installedAt + u':' + QString::number(model.sizeBytes));

    for (const Product* product : m_services.catalog.agents())
        if (const auto reader = makeSessionReader(product->sessions.format))
            for (const QString& path : reader->files(m_paths.home + u'/' + product->sessions.directory))
                if (!path.contains(QStringLiteral("/subagents/"))) // Their parent changes too.
                    add(WatchArea::Sessions, {}, path, stamp(QFileInfo(path)));

    for (const Document& document : m_services.documents.list(repositories)) {
        const Product* product = m_services.catalog.product(document.productId);
        // Compared by content below: the agents rewrite these files for other reasons.
        const bool parsed = document.kind == DocumentKind::Hooks || (document.kind == DocumentKind::Mcp && product && McpManager::supports(*product));
        if (document.exists && !parsed)
            add(WatchArea::Documents, document.scope == u"user" ? QString() : document.scope, document.path, stamp(QFileInfo(document.path)));
    }
    for (const QString& scope : QStringList{QString()} + repositories) {
        if (const auto hooks = m_services.hooks.list(scope))
            for (const Hook& hook : *hooks)
                add(WatchArea::Hooks, scope, hook.productId + u'/' + hook.event + u'/' + hook.key(), digest(hook.toJson()));
        for (const Product* product : m_services.catalog.agents())
            if (McpManager::supports(*product))
                if (const auto servers = m_services.mcp.list(*product, scope))
                    for (const McpServer& server : *servers)
                        add(WatchArea::Mcp, scope, product->id + u'/' + server.name, digest(server.definition));
    }
    return snapshot;
}

std::optional<WatchSnapshot> ChangeWatcher::load() const {
    const auto object = readJsonObject(file());
    return object ? std::optional(WatchSnapshot::fromJson(*object)) : std::nullopt;
}

Status ChangeWatcher::save(const WatchSnapshot& snapshot) const { return writeJsonObject(file(), snapshot.toJson(), true); }

std::vector<WatchChange> ChangeWatcher::compare(const WatchSnapshot& before, const WatchSnapshot& after, qint64 now) {
    std::vector<WatchChange> changes;
    for (auto it = after.entries.cbegin(); it != after.entries.cend(); ++it) {
        const auto old = before.entries.constFind(it.key());
        if (old == before.entries.cend()) {
            changes.push_back({it.key(), WatchChange::Kind::Added});
        } else if (*old != it.value()) {
            const qint64 age = now - it.value().section(u':', 0, 0).toLongLong();
            if (it.key().area != WatchArea::Sessions || age < 0 || age >= kQuietMs)
                changes.push_back({it.key(), WatchChange::Kind::Modified});
        }
    }
    for (auto it = before.entries.cbegin(); it != before.entries.cend(); ++it)
        if (!after.entries.contains(it.key()))
            changes.push_back({it.key(), WatchChange::Kind::Removed});
    std::ranges::sort(changes, {}, [](const WatchChange& c) { return std::tuple(c.key.area, c.kind, c.key.scope, c.key.name); });
    return changes;
}

} // namespace aam
