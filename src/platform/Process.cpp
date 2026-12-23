// SPDX-License-Identifier: MIT
#include "platform/Process.h"

#include "core/Logger.h"

#include "core/FileUtil.h"

#include <QElapsedTimer>
#include <QProcess>
#include <QStandardPaths>

namespace aam {
namespace {

/// Emits every complete line of @p buffer to @p task and keeps the remainder.
void drainLines(QByteArray& buffer, const TaskContext& task) {
    for (qsizetype end = buffer.indexOf('\n'); end >= 0; end = buffer.indexOf('\n')) {
        const QString line = QString::fromUtf8(buffer.left(end)).trimmed();
        if (!line.isEmpty())
            task.report(line);
        buffer.remove(0, end + 1);
    }
}

void stop(QProcess& process) {
    process.terminate();
    if (!process.waitForFinished(2000)) {
        process.kill();
        process.waitForFinished(2000);
    }
}

} // namespace

QString Command::display() const {
    QStringList parts{shellQuote(program)};
    for (const QString& argument : arguments)
        parts << shellQuote(argument);
    return parts.join(u' ');
}

Result<ProcessOutput> IProcessRunner::runChecked(const Command& command, const TaskContext& task) {
    auto output = run(command, task);
    if (output && !output->ok()) {
        const QString text = output->standardError.trimmed().isEmpty() ? output->standardOutput : output->standardError;
        return fail(ErrorCode::ProcessFailed,
                    QStringLiteral("%1 failed with exit code %2").arg(command.program.section(u'/', -1)).arg(output->exitCode),
                    text.trimmed().right(2000));
    }
    return output;
}

Result<ProcessOutput> ProcessRunner::run(const Command& command, const TaskContext& task) {
    logDebug("process", command.display());
    QProcess process;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    for (auto it = command.environment.cbegin(); it != command.environment.cend(); ++it)
        environment.insert(it.key(), it.value());
    process.setProcessEnvironment(environment);
    if (!command.workingDirectory.isEmpty())
        process.setWorkingDirectory(command.workingDirectory);

    process.start(command.program, command.arguments);
    if (!process.waitForStarted(10'000))
        return fail(ErrorCode::DependencyMissing, QStringLiteral("Cannot start %1").arg(command.program), process.errorString());
    if (!command.input.isEmpty())
        process.write(command.input);
    process.closeWriteChannel();

    QByteArray out;
    QByteArray err;
    QByteArray outLines;
    QByteArray errLines;
    const auto collect = [&] {
        const QByteArray newOut = process.readAllStandardOutput();
        const QByteArray newErr = process.readAllStandardError();
        out += newOut;
        err += newErr;
        drainLines(outLines += newOut, task);
        drainLines(errLines += newErr, task);
    };
    QElapsedTimer clock;
    clock.start();
    while (!process.waitForFinished(100)) {
        if (process.state() == QProcess::NotRunning)
            break;
        collect();
        if (task.isCancelled()) {
            stop(process);
            return fail(ErrorCode::Cancelled, QStringLiteral("Operation cancelled"), command.program);
        }
        if (clock.elapsed() > command.timeoutMs) {
            stop(process);
            return fail(ErrorCode::Timeout, QStringLiteral("%1 did not finish in time").arg(command.program));
        }
    }
    collect();
    drainLines(outLines += '\n', task);
    drainLines(errLines += '\n', task);
    if (process.exitStatus() == QProcess::CrashExit)
        return fail(ErrorCode::ProcessFailed, QStringLiteral("%1 crashed").arg(command.program), QString::fromUtf8(err).right(2000));
    return ProcessOutput{process.exitCode(), QString::fromUtf8(out), QString::fromUtf8(err)};
}

QString ProcessRunner::findExecutable(const QString& program, const QStringList& extraDirs) const {
    if (!extraDirs.isEmpty())
        if (const QString path = QStandardPaths::findExecutable(program, extraDirs); !path.isEmpty())
            return path;
    return QStandardPaths::findExecutable(program);
}

} // namespace aam
