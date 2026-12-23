// SPDX-License-Identifier: MIT
#include "core/Logger.h"

#include "core/FileUtil.h"
#include "core/Redactor.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <cstdio>

namespace aam {
namespace {

const char* levelName(Logger::Level level) {
    switch (level) {
    case Logger::Level::Debug: return "DEBUG";
    case Logger::Level::Info: return "INFO";
    case Logger::Level::Warning: return "WARN";
    case Logger::Level::Error: return "ERROR";
    }
    return "?";
}

void qtHandler(QtMsgType type, const QMessageLogContext&, const QString& message) {
    const auto level = type == QtDebugMsg  ? Logger::Level::Debug
                       : type == QtInfoMsg ? Logger::Level::Info
                       : type == QtWarningMsg ? Logger::Level::Warning
                                              : Logger::Level::Error;
    Logger::instance().log(level, QStringLiteral("qt"), message);
}

} // namespace

Logger& Logger::instance() {
    static Logger logger;
    return logger;
}

void Logger::open(const QString& path, Level threshold) {
    const QMutexLocker lock(&m_mutex);
    m_path = path;
    m_threshold = threshold;
}

void Logger::captureQtMessages() {
    qInstallMessageHandler(qtHandler);
}

void Logger::rotateIfNeeded() {
    if (QFileInfo(m_path).size() < kMaxBytes)
        return;
    QFile::remove(m_path + ".1");
    QFile::rename(m_path, m_path + ".1");
}

void Logger::log(Level level, const QString& component, const QString& message) {
    const QMutexLocker lock(&m_mutex);
    if (level < m_threshold)
        return;
    const QByteArray line = QStringLiteral("%1 %2 %3: %4")
                                .arg(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs),
                                     QLatin1String(levelName(level)), component,
                                     redactSecrets(message).replace(u'\n', QStringLiteral(" | ")))
                                .toUtf8();
    bool written = false;
    if (!m_path.isEmpty()) {
        rotateIfNeeded();
        written = appendLine(m_path, line).has_value();
    }
    if (!written && level >= Level::Warning)
        std::fprintf(stderr, "%s\n", line.constData());
}

void logDebug(const QString& component, const QString& message) { Logger::instance().log(Logger::Level::Debug, component, message); }
void logInfo(const QString& component, const QString& message) {
    Logger::instance().log(Logger::Level::Info, component, message);
}
void logWarning(const QString& component, const QString& message) {
    Logger::instance().log(Logger::Level::Warning, component, message);
}
void logError(const QString& component, const QString& message) {
    Logger::instance().log(Logger::Level::Error, component, message);
}

} // namespace aam
