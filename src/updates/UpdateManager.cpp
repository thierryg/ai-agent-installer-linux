// SPDX-License-Identifier: MIT
#include "updates/UpdateManager.h"

#include "core/Version.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace aam {

Result<QString> UpdateManager::selectVersion(InstallKind kind, const QByteArray& json, bool prerelease) {
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    if (kind == InstallKind::Npm) {
        const QJsonObject tags = root.contains("dist-tags") ? root.value("dist-tags").toObject() : root;
        QString best = tags.value("latest").toString();
        if (prerelease)
            for (const QJsonValue& tag : tags) {
                const auto candidate = Version::parse(tag.toString());
                const auto current = Version::parse(best);
                if (candidate && (!current || *candidate > *current))
                    best = tag.toString();
            }
        if (!best.isEmpty())
            return best;
    } else if (kind == InstallKind::Pypi) {
        QString best = root.value("info").toObject().value("version").toString();
        if (prerelease) {
            const QJsonObject releases = root.value("releases").toObject();
            for (auto it = releases.begin(); it != releases.end(); ++it) {
                const auto candidate = Version::parse(it.key());
                const auto current = Version::parse(best);
                if (!it.value().toArray().isEmpty() && candidate && (!current || *candidate > *current))
                    best = it.key();
            }
        }
        if (!best.isEmpty())
            return best;
    }
    return fail(ErrorCode::Parse, QStringLiteral("The registry answer holds no version"));
}

Result<QString> UpdateManager::latestVersion(const Product& product, const TaskContext& task) const {
    QUrl url;
    if (product.install.kind == InstallKind::Npm) {
        QString name = product.install.package;
        url = QUrl("https://registry.npmjs.org/-/package/" + name.replace(u'/', QStringLiteral("%2f")) + "/dist-tags");
    } else if (product.install.kind == InstallKind::Pypi) {
        url = QUrl("https://pypi.org/pypi/" + product.install.package + "/json");
    } else {
        return fail(ErrorCode::Unsupported, QStringLiteral("%1 has no version registry").arg(product.name));
    }
    const auto data = m_http.get(url, task);
    if (!data)
        return std::unexpected(data.error());
    return selectVersion(product.install.kind, *data, m_settings.channel == u"prerelease");
}

Result<UpdateInfo> UpdateManager::check(const Product& product, const TaskContext& task) const {
    const auto status = m_agents.status(product);
    if (!status)
        return std::unexpected(status.error());
    UpdateInfo info{product.id, status->version, {}, false, status->managed};
    if (!status->installed)
        return info;
    const auto latest = latestVersion(product, task);
    if (!latest)
        return std::unexpected(latest.error());
    info.available = *latest;
    const auto current = Version::parse(info.installed);
    const auto available = Version::parse(info.available);
    info.updateAvailable = current && available && *available > *current;
    return info;
}

QString UpdateManager::sectionsSince(const QString& markdown, const QString& since) {
    const auto threshold = Version::parse(since);
    if (!threshold)
        return markdown;
    static const QRegularExpression heading(QStringLiteral("^#{1,3}\\s+.*\\d+\\.\\d+"));
    QStringList kept;
    bool keep = false;
    bool anyVersion = false;
    for (const QString& line : markdown.split(u'\n')) {
        if (heading.match(line).hasMatch()) {
            if (const auto version = Version::parse(line)) {
                anyVersion = true;
                keep = *version > *threshold;
            }
        }
        if (keep)
            kept << line;
    }
    return anyVersion ? kept.join(u'\n').trimmed() : markdown;
}

Result<QString> UpdateManager::releasesSince(const QByteArray& json, const QString& since) {
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (!document.isArray())
        return fail(ErrorCode::Parse, QStringLiteral("Unexpected answer from the releases service"));
    const auto threshold = Version::parse(since);
    QString markdown;
    for (const QJsonValue& value : document.array()) {
        const QJsonObject release = value.toObject();
        const QString tag = release.value("tag_name").toString();
        const auto version = Version::parse(tag);
        if (release.value("draft").toBool() || release.value("prerelease").toBool() || (threshold && version && *version <= *threshold))
            continue;
        const QString title = release.value("name").toString();
        markdown += QStringLiteral("## %1 (%2)\n\n%3\n\n")
                        .arg(title.isEmpty() ? tag : title, release.value("published_at").toString().left(10), release.value("body").toString());
    }
    return markdown.trimmed();
}

Result<QString> UpdateManager::changelog(const Product& product, const QString& since, const TaskContext& task) const {
    if (product.changelogUrl.isEmpty())
        return fail(ErrorCode::NotFound, QStringLiteral("%1 publishes no changelog").arg(product.name));
    const QUrl url(product.changelogUrl);
    const auto data = m_http.get(url, task);
    if (!data)
        return std::unexpected(data.error());
    if (url.host() == u"api.github.com")
        return releasesSince(*data, since);
    return sectionsSince(QString::fromUtf8(*data), since);
}

} // namespace aam
