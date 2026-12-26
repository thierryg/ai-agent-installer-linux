// SPDX-License-Identifier: MIT
/// @file Process.h
/// @brief Child process execution behind an interface, so that tests never spawn real tools.
#pragma once

#include "core/Error.h"
#include "core/Task.h"

#include <QHash>
#include <QProcessEnvironment>
#include <QStringList>
#include <vector>

namespace aam {

/// Installed program offered as a choice in the settings.
struct Application {
    QString program; ///< Name of the executable, stored in the settings.
    QString name;    ///< Name shown to the user.
};

/// A command to run. Arguments are passed as a vector: no shell is ever involved.
struct Command {
    QString program;
    QStringList arguments;
    QHash<QString, QString> environment; ///< Added to (or replacing) the inherited environment.
    QString workingDirectory;
    QByteArray input;                    ///< Written to stdin, which is then closed.
    int timeoutMs{60'000};

    /// Shell-quoted rendering for display. Environment values are not shown.
    [[nodiscard]] QString display() const;
};

struct ProcessOutput {
    int exitCode{0};
    QString standardOutput;
    QString standardError;

    [[nodiscard]] bool ok() const { return exitCode == 0; }
};

/// Executes commands synchronously. Call it from a worker thread.
class IProcessRunner {
public:
    virtual ~IProcessRunner() = default;

    /// Runs @p command. A non-zero exit code is *not* an error here; see runChecked().
    [[nodiscard]] virtual Result<ProcessOutput> run(const Command& command, const TaskContext& task = {}) = 0;

    /// Absolute path of @p program in PATH or in @p extraDirs, or an empty string.
    [[nodiscard]] virtual QString findExecutable(const QString& program, const QStringList& extraDirs = {}) const = 0;

    /// Runs @p command and turns a non-zero exit code into ErrorCode::ProcessFailed.
    [[nodiscard]] Result<ProcessOutput> runChecked(const Command& command, const TaskContext& task = {});
};

/// QProcess implementation: streams output lines to the task, honours timeout and cancellation.
class ProcessRunner final : public IProcessRunner {
public:
    [[nodiscard]] Result<ProcessOutput> run(const Command& command, const TaskContext& task = {}) override;
    [[nodiscard]] QString findExecutable(const QString& program, const QStringList& extraDirs = {}) const override;
};

} // namespace aam
