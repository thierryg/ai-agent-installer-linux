// SPDX-License-Identifier: MIT
#include "enterprise/AuditLog.h"

#include "core/FileUtil.h"
#include "core/Logger.h"
#include "core/Redactor.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLockFile>

namespace aam {

QString AuditLog::hashOf(const AuditEntry& e, const QString& previous) {
    const QJsonArray fields{previous, e.timestamp, e.action, e.target, e.outcome, e.detail};
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(fields).toJson(QJsonDocument::Compact),
                                                        QCryptographicHash::Sha256).toHex());
}

void AuditLog::record(const QString& action, const QString& target, const Status& status, const QString& detail) {
    const QMutexLocker lock(&m_mutex);
    QDir().mkpath(QFileInfo(m_path).absolutePath());
    QLockFile fileLock(m_path + ".lock"); // The CLI and the tray may write at the same time.
    fileLock.tryLock(2000);
    const auto existing = entries();
    AuditEntry entry{QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs), action, redactSecrets(target),
                     status ? QStringLiteral("success") : toString(status.error().code),
                     redactSecrets(status ? detail : status.error().describe()), {}};
    entry.hash = hashOf(entry, existing && !existing->empty() ? existing->back().hash : QString());
    const QJsonObject object{{"timestamp", entry.timestamp}, {"action", entry.action}, {"target", entry.target},
                             {"outcome", entry.outcome}, {"detail", entry.detail}, {"hash", entry.hash}};
    if (const Status written = appendLine(m_path, QJsonDocument(object).toJson(QJsonDocument::Compact)); !written)
        logError("audit", written.error().describe());
}

Result<std::vector<AuditEntry>> AuditLog::entries() const {
    std::vector<AuditEntry> result;
    if (!QFileInfo::exists(m_path))
        return result;
    const auto data = readFile(m_path);
    if (!data)
        return std::unexpected(data.error());
    for (const QByteArray& line : data->split('\n')) {
        if (line.trimmed().isEmpty())
            continue;
        const QJsonObject o = QJsonDocument::fromJson(line).object();
        result.push_back({o.value("timestamp").toString(), o.value("action").toString(), o.value("target").toString(),
                          o.value("outcome").toString(), o.value("detail").toString(), o.value("hash").toString()});
    }
    return result;
}

Result<int> AuditLog::verify() const {
    const auto all = entries();
    if (!all)
        return std::unexpected(all.error());
    QString previous;
    for (std::size_t i = 0; i < all->size(); ++i) {
        if (hashOf((*all)[i], previous) != (*all)[i].hash)
            return static_cast<int>(i);
        previous = (*all)[i].hash;
    }
    return -1;
}

QString csvField(const QString& text) {
    QString value = text;
    if (!value.isEmpty() && QStringLiteral("=+-@\t\r").contains(value.front()))
        value.prepend(u'\'');
    value.replace(u'"', QStringLiteral("\"\""));
    return u'"' + value + u'"';
}

Status AuditLog::exportCsv(const QString& path) const {
    const auto all = entries();
    if (!all)
        return std::unexpected(all.error());
    QString csv = QStringLiteral("timestamp,action,target,outcome,detail\n");
    for (const AuditEntry& e : *all)
        csv += QStringList{csvField(e.timestamp), csvField(e.action), csvField(e.target), csvField(e.outcome),
                           csvField(e.detail)}.join(u',') + u'\n';
    return writeFile(path, csv.toUtf8(), true);
}

} // namespace aam
