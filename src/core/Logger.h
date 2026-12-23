// SPDX-License-Identifier: MIT
/// @file Logger.h
/// @brief Rotating file log. Every message is redacted before it is written.
#pragma once

#include <QMutex>
#include <QString>

namespace aam {

/// Process-wide logger (Singleton: one file, one lock).
class Logger {
public:
    enum class Level { Debug, Info, Warning, Error };

    static Logger& instance();

    /// Opens the log at @p path. Without this call, messages only reach stderr (Warning and above).
    void open(const QString& path, Level threshold = Level::Info);
    /// Also routes qDebug()/qWarning() and Qt's own diagnostics to the log.
    void captureQtMessages();
    void log(Level level, const QString& component, const QString& message);

    [[nodiscard]] QString path() const { return m_path; }

private:
    Logger() = default;
    void rotateIfNeeded();

    static constexpr qint64 kMaxBytes = 2 * 1024 * 1024;
    QMutex m_mutex;
    QString m_path;
    Level m_threshold{Level::Info};
};

/// Only written in debug mode (`--debug`, or `AAM_DEBUG=1`).
void logDebug(const QString& component, const QString& message);
void logInfo(const QString& component, const QString& message);
void logWarning(const QString& component, const QString& message);
void logError(const QString& component, const QString& message);

} // namespace aam
