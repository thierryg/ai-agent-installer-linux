// SPDX-License-Identifier: MIT
#include "agents/InstallStore.h"

#include "core/FileUtil.h"

namespace aam {
namespace {
constexpr int kSchema = 1;
}

QString toString(InstallMode mode) {
    switch (mode) {
    case InstallMode::Isolated: return QStringLiteral("isolated");
    case InstallMode::User: return QStringLiteral("user");
    case InstallMode::Global: return QStringLiteral("global");
    }
    return {};
}

std::optional<InstallMode> installModeFromString(const QString& text) {
    for (const InstallMode mode : {InstallMode::Isolated, InstallMode::User, InstallMode::Global})
        if (toString(mode) == text)
            return mode;
    return std::nullopt;
}

Result<QHash<QString, InstallRecord>> InstallStore::all() const {
    const auto root = readJsonObjectOrEmpty(m_path);
    if (!root)
        return std::unexpected(root.error());
    if (root->value("schema").toInt(kSchema) > kSchema)
        return fail(ErrorCode::Unsupported, QStringLiteral("The install database comes from a newer version"), m_path);
    QHash<QString, InstallRecord> records;
    const QJsonObject installs = root->value("installs").toObject();
    for (auto it = installs.begin(); it != installs.end(); ++it) {
        const QJsonObject o = it.value().toObject();
        const auto mode = installModeFromString(o.value("mode").toString());
        if (!mode)
            return fail(ErrorCode::Parse, QStringLiteral("Unknown install mode"), it.key());
        records.insert(it.key(), InstallRecord{it.key(), *mode, o.value("version").toString(),
                                               o.value("previousVersion").toString(), o.value("prefix").toString(),
                                               o.value("previousPrefix").toString(), o.value("binaryPath").toString(),
                                               o.value("runtimeDir").toString(), toStringList(o.value("createdPaths")),
                                               o.value("installedAt").toString(), o.value("sandboxed").toBool()});
    }
    return records;
}

Result<std::optional<InstallRecord>> InstallStore::find(const QString& productId) const {
    const auto records = all();
    if (!records)
        return std::unexpected(records.error());
    const auto it = records->constFind(productId);
    return it == records->cend() ? std::optional<InstallRecord>() : std::optional(*it);
}

Status InstallStore::save(const QHash<QString, InstallRecord>& records) const {
    QJsonObject installs;
    for (const InstallRecord& r : records)
        installs.insert(r.productId, QJsonObject{{"mode", toString(r.mode)},
                                                 {"version", r.version},
                                                 {"previousVersion", r.previousVersion},
                                                 {"prefix", r.prefix},
                                                 {"previousPrefix", r.previousPrefix},
                                                 {"binaryPath", r.binaryPath},
                                                 {"runtimeDir", r.runtimeDir},
                                                 {"createdPaths", QJsonArray::fromStringList(r.createdPaths)},
                                                 {"installedAt", r.installedAt},
                                                 {"sandboxed", r.sandboxed}});
    return writeJsonObject(m_path, {{"schema", kSchema}, {"installs", installs}}, true);
}

Status InstallStore::put(const InstallRecord& record) {
    const QMutexLocker lock(&m_writes);
    auto records = all();
    if (!records)
        return std::unexpected(records.error());
    records->insert(record.productId, record);
    return save(*records);
}

Status InstallStore::remove(const QString& productId) {
    const QMutexLocker lock(&m_writes);
    auto records = all();
    if (!records)
        return std::unexpected(records.error());
    records->remove(productId);
    return save(*records);
}

} // namespace aam
