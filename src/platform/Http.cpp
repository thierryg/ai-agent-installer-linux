// SPDX-License-Identifier: MIT
#include "platform/Http.h"

#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QSaveFile>
#include <QSslConfiguration>
#include <QTimer>

namespace aam {
namespace {
constexpr int kInactivityMs = 30'000;
constexpr qint64 kMaxInMemory = 32 * 1024 * 1024;
} // namespace

bool bypassesProxy(const QString& host, const QString& noProxy) {
    for (const QString& raw : noProxy.split(u',', Qt::SkipEmptyParts)) {
        QString rule = raw.trimmed();
        if (rule == u"*")
            return true;
        if (rule.startsWith(u'.'))
            rule.remove(0, 1);
        if (!rule.isEmpty() && (host.compare(rule, Qt::CaseInsensitive) == 0 || host.endsWith(u'.' + rule, Qt::CaseInsensitive)))
            return true;
    }
    return false;
}

Status HttpClient::fetch(const QUrl& url, const Sink& sink, const TaskContext& task, const Headers& headers) {
    if (url.scheme() != u"https")
        return fail(ErrorCode::InvalidArgument, QStringLiteral("Only HTTPS downloads are allowed"), url.toDisplayString());

    QNetworkAccessManager manager;
    if (!m_settings.httpProxy.isEmpty() && !bypassesProxy(url.host(), m_settings.noProxy)) {
        const QUrl proxy = QUrl::fromUserInput(m_settings.httpProxy);
        manager.setProxy(QNetworkProxy(QNetworkProxy::HttpProxy, proxy.host(), static_cast<quint16>(proxy.port(8080)),
                                       proxy.userName(), proxy.password()));
    }
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, headers.isEmpty() ? QNetworkRequest::NoLessSafeRedirectPolicy
                                           : QNetworkRequest::SameOriginRedirectPolicy);
    for (auto it = headers.cbegin(); it != headers.cend(); ++it)
        request.setRawHeader(it.key(), it.value());
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("ai-agent-manager"));
    request.setTransferTimeout(kInactivityMs);
    if (!m_settings.caBundle.isEmpty()) {
        const auto extra = QSslCertificate::fromPath(m_settings.caBundle);
        if (extra.isEmpty())
            return fail(ErrorCode::Io, QStringLiteral("The CA bundle holds no certificate"), m_settings.caBundle);
        QSslConfiguration ssl = QSslConfiguration::defaultConfiguration();
        ssl.addCaCertificates(extra);
        request.setSslConfiguration(ssl);
    }

    QEventLoop loop;
    QNetworkReply* reply = manager.get(request);
    bool sinkFailed = false;
    const auto pump = [&] {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray chunk = reply->readAll();
        if (status == 200 && !chunk.isEmpty() && !sinkFailed && !sink(chunk)) {
            sinkFailed = true;
            reply->abort();
        }
    };
    QTimer cancelPoll;
    QObject::connect(&cancelPoll, &QTimer::timeout, reply, [&] { if (task.isCancelled()) reply->abort(); });
    cancelPoll.start(200);
    QObject::connect(reply, &QNetworkReply::readyRead, reply, pump);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    if (!reply->isFinished())
        loop.exec();
    pump();

    if (task.isCancelled())
        return fail(ErrorCode::Cancelled, QStringLiteral("Operation cancelled"));
    if (sinkFailed)
        return fail(ErrorCode::Io, QStringLiteral("Cannot store the downloaded data"), url.toDisplayString());
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 404)
        return fail(ErrorCode::NotFound, QStringLiteral("The server has no such resource"), url.toDisplayString());
    if (status == 401 || status == 403)
        return fail(ErrorCode::Authentication, QStringLiteral("The server rejected the credentials"),
                    QStringLiteral("HTTP %1").arg(status));
    if (reply->error() != QNetworkReply::NoError || status != 200)
        return fail(ErrorCode::Network, QStringLiteral("Cannot reach %1").arg(url.host()),
                    QStringLiteral("HTTP %1: %2").arg(status).arg(reply->errorString()),
                    QStringLiteral("Check the connection and the proxy settings"));
    return {};
}

Result<QByteArray> HttpClient::get(const QUrl& url, const TaskContext& task, const Headers& headers) {
    QByteArray data;
    const Status status = fetch(url, [&](const QByteArray& chunk) {
        data += chunk;
        return data.size() <= kMaxInMemory;
    }, task, headers);
    if (!status)
        return std::unexpected(status.error());
    return data;
}

Status HttpClient::download(const QUrl& url, const QString& path, const QString& sha256, const TaskContext& task) {
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return fail(ErrorCode::Io, QStringLiteral("Cannot create directory"), QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return fail(ErrorCode::Io, QStringLiteral("Cannot write file"), path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    task.report(QStringLiteral("Downloading %1").arg(url.toDisplayString()));
    const Status status = fetch(url, [&](const QByteArray& chunk) {
        hash.addData(chunk);
        return file.write(chunk) == chunk.size();
    }, task);
    if (!status)
        return status; // QSaveFile discards the partial file.
    if (!sha256.isEmpty() && QString::fromLatin1(hash.result().toHex()) != sha256.toLower())
        return fail(ErrorCode::Integrity, QStringLiteral("Checksum mismatch, download rejected"), url.toDisplayString());
    if (!file.commit())
        return fail(ErrorCode::Io, QStringLiteral("Cannot write file"), path);
    return {};
}

} // namespace aam
