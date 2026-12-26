// SPDX-License-Identifier: MIT
/// @file ResumeService.h
/// @brief Builds the commands that resume a session in a terminal or in a browser.
#pragma once

#include "agents/AgentManager.h"
#include "platform/Terminal.h"
#include "sessions/SessionIndex.h"

#include <QUrl>

namespace aam {

class ResumeService {
public:
    /// @param home Home directory of the user, where the agents keep the rules of the organization.
    ResumeService(const Catalog& catalog, const Settings& settings, QString home) : m_catalog(catalog), m_settings(settings), m_home(std::move(home)) {}

    /// Arguments of the agent that resume @p session. @p fork continues in a copy.
    [[nodiscard]] Result<QStringList> arguments(const SessionSummary& session, bool fork) const;
    /// Same, for a session that stays reachable from the browser. An error explains why it is not possible.
    [[nodiscard]] Result<QStringList> webArguments(const SessionSummary& session) const;
    /// Page that shows @p session once the agent runs with webArguments(). Empty when the vendor has none.
    [[nodiscard]] Result<QUrl> webUrl(const SessionSummary& session) const;
    /// Command a user can paste in a shell.
    [[nodiscard]] Result<QString> shellCommand(const SessionSummary& session, bool fork) const;
    /// Opens a terminal that runs the agent through `aamctl run`, so that no credential
    /// appears on a command line.
    [[nodiscard]] Status openTerminal(const SessionSummary& session, const QStringList& agentArguments, const TerminalLauncher& terminal, const QString& desktop) const;
    /// Same, for a new conversation or for a vendor command such as a login.
    [[nodiscard]] Status openAgent(const QString& productId, const QString& directory, const QStringList& agentArguments, const TerminalLauncher& terminal, const QString& desktop) const;

private:
    [[nodiscard]] Result<const Product*> product(const SessionSummary& session) const;
    const Catalog& m_catalog;
    const Settings& m_settings;
    const QString m_home;
};

} // namespace aam
