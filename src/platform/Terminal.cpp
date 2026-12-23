// SPDX-License-Identifier: MIT
#include "platform/Terminal.h"

#include "core/FileUtil.h"

#include <QProcess>
#include <array>

namespace aam {
namespace {

/// How each emulator introduces the command to execute.
struct Emulator {
    const char* program;
    const char* separator;
    const char* desktop; ///< Desktop on which it is the native choice.
};

constexpr std::array kEmulators = {
    Emulator{"gnome-terminal", "--", "GNOME"},   Emulator{"kgx", "--", "GNOME"},
    Emulator{"ptyxis", "--", "GNOME"},           Emulator{"konsole", "-e", "KDE"},
    Emulator{"xfce4-terminal", "-x", "XFCE"},    Emulator{"mate-terminal", "-x", "MATE"},
    Emulator{"qterminal", "-e", "LXQt"},         Emulator{"lxterminal", "-e", "LXDE"},
    Emulator{"kitty", "--", ""},                 Emulator{"alacritty", "-e", ""},
    Emulator{"foot", "--", ""},                  Emulator{"xterm", "-e", ""},
};

} // namespace

QStringList TerminalLauncher::available() const {
    QStringList found;
    for (const Emulator& emulator : kEmulators)
        if (!m_runner.findExecutable(QLatin1String(emulator.program)).isEmpty())
            found << QLatin1String(emulator.program);
    return found;
}

Result<Command> TerminalLauncher::wrap(const Command& command, const QString& preferred, const QString& desktop) const {
    const QStringList found = available();
    const Emulator* chosen = nullptr;
    int bestScore = -1;
    for (const Emulator& emulator : kEmulators) {
        const QString name = QLatin1String(emulator.program);
        if (!found.contains(name))
            continue;
        const int score = name == preferred ? 2 : desktop == QLatin1String(emulator.desktop) ? 1 : 0;
        if (score > bestScore) {
            bestScore = score;
            chosen = &emulator;
        }
    }
    if (chosen == nullptr)
        return fail(ErrorCode::DependencyMissing, QStringLiteral("No supported terminal emulator was found"), {},
                    QStringLiteral("Install one, for example gnome-terminal, konsole or xterm"));

    // The shell keeps the window open when the agent exits. Every element is quoted.
    QString script;
    if (!command.workingDirectory.isEmpty())
        script = QStringLiteral("cd %1 || exit 1; ").arg(shellQuote(command.workingDirectory));
    script += command.display() + QStringLiteral("; exec \"${SHELL:-/bin/sh}\"");

    Command result;
    result.program = m_runner.findExecutable(QLatin1String(chosen->program));
    if (QLatin1String(chosen->program) == QLatin1String("lxterminal"))
        result.arguments = {"-e", QStringLiteral("sh -c ") + shellQuote(script)};
    else
        result.arguments = {QLatin1String(chosen->separator), "sh", "-c", script};
    result.environment = command.environment;
    return result;
}

Status TerminalLauncher::launchDetached(const Command& command) {
    QProcess process;
    process.setProgram(command.program);
    process.setArguments(command.arguments);
    if (!command.workingDirectory.isEmpty())
        process.setWorkingDirectory(command.workingDirectory);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    for (auto it = command.environment.cbegin(); it != command.environment.cend(); ++it)
        environment.insert(it.key(), it.value());
    process.setProcessEnvironment(environment);
    if (!process.startDetached())
        return fail(ErrorCode::ProcessFailed, QStringLiteral("Cannot start %1").arg(command.program), process.errorString());
    return {};
}

} // namespace aam
