// SPDX-License-Identifier: MIT
/// @file SanityCheck.h
/// @brief Health checks for the host, the agents and the managed repositories.
#pragma once

#include "agents/AgentManager.h"

#include <functional>
#include <vector>

namespace aam {

enum class Severity { Ok, Info, Warning, Failure };
[[nodiscard]] QString toString(Severity severity);

struct CheckResult {
    QString subject; ///< Product, repository or "System".
    QString check;
    Severity severity{Severity::Ok};
    QString message;
    QString hint;
};

/// Runs independent checks; one failing check never prevents the next ones.
class SanityChecker {
public:
    SanityChecker(IProcessRunner& runner, AgentManager& agents, AuthManager& auth, const Policy& policy, Paths paths)
        : m_runner(runner), m_agents(agents), m_auth(auth), m_policy(policy), m_paths(std::move(paths)) {}

    [[nodiscard]] std::vector<CheckResult> checkSystem(ISecretStore& secrets) const;
    [[nodiscard]] std::vector<CheckResult> checkAgent(const Product& product) const;
    [[nodiscard]] std::vector<CheckResult> checkRepository(const QString& path, const Catalog& catalog) const;

private:
    void checkJsonFile(std::vector<CheckResult>& results, const QString& subject, const QString& path) const;

    IProcessRunner& m_runner;
    AgentManager& m_agents;
    AuthManager& m_auth;
    const Policy& m_policy;
    Paths m_paths;
};

} // namespace aam
