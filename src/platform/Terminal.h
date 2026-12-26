// SPDX-License-Identifier: MIT
/// @file Terminal.h
/// @brief Opens the user's terminal emulator on a command.
#pragma once

#include "platform/Process.h"

namespace aam {

/// Chooses a terminal emulator and builds its command line.
class TerminalLauncher {
public:
    explicit TerminalLauncher(const IProcessRunner& runner) : m_runner(runner) {}

    /// Builds the command that runs @p command in a new terminal, keeping a shell open afterwards.
    /// @param preferred Terminal chosen in the settings; empty for automatic selection.
    [[nodiscard]] Result<Command> wrap(const Command& command, const QString& preferred, const QString& desktop) const;

    /// Starts @p command detached from this process.
    [[nodiscard]] static Status launchDetached(const Command& command);

    /// Supported emulators present on this system.
    [[nodiscard]] std::vector<Application> available() const;

private:
    const IProcessRunner& m_runner;
};

} // namespace aam
