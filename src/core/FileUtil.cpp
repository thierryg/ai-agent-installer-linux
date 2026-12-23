// SPDX-License-Identifier: MIT
#include "core/FileUtil.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>

namespace aam {
namespace {

ErrorCode fileErrorCode(const QFileDevice& file) {
    return file.error() == QFileDevice::PermissionsError ? ErrorCode::PermissionDenied : ErrorCode::Io;
}

constexpr auto kOwnerOnly = QFileDevice::ReadOwner | QFileDevice::WriteOwner;

} // namespace

Result<QByteArray> readFile(const QString& path, qint64 maxBytes) {
    QFile file(path);
    if (!file.exists())
        return fail(ErrorCode::NotFound, QStringLiteral("File not found"), path);
    if (!file.open(QIODevice::ReadOnly))
        return fail(fileErrorCode(file), QStringLiteral("Cannot read file"), path + ": " + file.errorString());
    if (file.size() > maxBytes)
        return fail(ErrorCode::Io, QStringLiteral("File is too large"), path);
    QByteArray data = file.readAll();
    if (file.error() != QFileDevice::NoError)
        return fail(ErrorCode::Io, QStringLiteral("Cannot read file"), path + ": " + file.errorString());
    return data;
}

Status writeFile(const QString& path, const QByteArray& data, bool ownerOnly) {
    const QFileInfo info(path);
    const QString target = info.isSymLink() && info.exists() ? info.canonicalFilePath() : path;
    if (!QDir().mkpath(QFileInfo(target).absolutePath()))
        return fail(ErrorCode::Io, QStringLiteral("Cannot create directory"), QFileInfo(target).absolutePath());
    QSaveFile file(target);
    if (!file.open(QIODevice::WriteOnly))
        return fail(fileErrorCode(file), QStringLiteral("Cannot write file"), target + ": " + file.errorString());
    if (ownerOnly)
        file.setPermissions(kOwnerOnly);
    if (file.write(data) != data.size() || !file.commit())
        return fail(ErrorCode::Io, QStringLiteral("Cannot write file"), target + ": " + file.errorString());
    return {};
}

Status appendLine(const QString& path, const QByteArray& line) {
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return fail(ErrorCode::Io, QStringLiteral("Cannot create directory"), QFileInfo(path).absolutePath());
    QFile file(path);
    const bool created = !file.exists();
    if (!file.open(QIODevice::Append))
        return fail(fileErrorCode(file), QStringLiteral("Cannot write file"), path + ": " + file.errorString());
    if (created)
        file.setPermissions(kOwnerOnly);
    if (file.write(line + '\n') != line.size() + 1 || !file.flush())
        return fail(ErrorCode::Io, QStringLiteral("Cannot write file"), path + ": " + file.errorString());
    return {};
}

Result<QJsonObject> readJsonObject(const QString& path) {
    const auto data = readFile(path);
    if (!data)
        return std::unexpected(data.error());
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(*data, &error);
    if (error.error != QJsonParseError::NoError)
        return fail(ErrorCode::Parse, QStringLiteral("Invalid JSON"),
                    QStringLiteral("%1: %2 at offset %3").arg(path, error.errorString()).arg(error.offset));
    if (!document.isObject())
        return fail(ErrorCode::Parse, QStringLiteral("A JSON object was expected"), path);
    return document.object();
}

Result<QJsonObject> readJsonObjectOrEmpty(const QString& path) {
    const QFileInfo info(path);
    if (!info.exists() || info.size() == 0)
        return QJsonObject{};
    return readJsonObject(path);
}

Status writeJsonObject(const QString& path, const QJsonObject& object, bool ownerOnly) {
    return writeFile(path, QJsonDocument(object).toJson(QJsonDocument::Indented), ownerOnly);
}

Result<QString> backupFile(const QString& path) {
    if (!QFileInfo::exists(path))
        return QString();
    const QString stamp = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd'T'HHmmsszzz"));
    const QString copy = path + ".aam-backup-" + stamp;
    if (!QFile::copy(path, copy))
        return fail(ErrorCode::Io, QStringLiteral("Cannot back up file"), path);
    return copy;
}

QStringList toStringList(const QJsonValue& value) {
    QStringList list;
    for (const QJsonValue& item : value.toArray())
        if (item.isString())
            list << item.toString();
    return list;
}

QString shellQuote(const QString& argument) {
    static const QRegularExpression safe(QStringLiteral("\\A[A-Za-z0-9_@%+=:,./-]+\\z"));
    if (safe.match(argument).hasMatch())
        return argument;
    QString quoted = argument;
    quoted.replace(u'\'', QStringLiteral("'\\''"));
    return u'\'' + quoted + u'\'';
}

} // namespace aam
