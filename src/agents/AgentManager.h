// SPDX-License-Identifier: MIT
/// @file AgentManager.h
/// @brief Lifecycle of the agents: status, installation, update, rollback, removal, launch.
#pragma once

#include "agents/InstallStore.h"
#include "agents/Runtime.h"
#include "agents/Transaction.h"
#include "auth/AuthManager.h"
#include "enterprise/AuditLog.h"
#include "enterprise/Policy.h"

namespace aam {

/// What is known about a product on this computer.
struct AgentStatus {
    bool installed{false};
    bool managed{false};     ///< Installed by this application (otherwise found in PATH).
    QString version;
    QString binaryPath;
    QString installedAt;     ///< ISO 8601. For an external install, the binary modification time.
    std::optional<InstallRecord> record;
};

struct InstallRequest {
    InstallMode mode{InstallMode::Isolated};
    bool sandboxed{false};
    QString version; ///< Empty for the latest stable version.
};

/// Facade over the installation strategies. All methods block: call them from a worker thread.
class AgentManager {
public:
    /// Collaborators, injected so that tests can replace them.
    struct Services {
        IProcessRunner& runner;
        IHttpClient& http;
        InstallStore& store;
        AuthManager& auth;
        const Policy& policy;
        AuditLog& audit;
        const Settings& settings;
    };

    AgentManager(Services services, Paths paths, SystemInfo system);

    [[nodiscard]] Result<AgentStatus> status(const Product& product) const;
    /// Installs, or replaces the installed version when there is one (the old one is kept for
    /// rollback()). On failure the previous state is intact.
    [[nodiscard]] Status install(const Product& product, const InstallRequest& request, const TaskContext& task);
    [[nodiscard]] Status uninstall(const Product& product, const TaskContext& task);
    /// Swaps the active and the previous version.
    [[nodiscard]] Status rollback(const Product& product);

    /// Command starting @p product with credentials, proxy, runtime and sandbox applied.
    [[nodiscard]] Result<Command> launchCommand(const Product& product, const QStringList& arguments,
                                                const QString& workingDirectory);

    /// Runs `<binary> --version` and extracts the version.
    [[nodiscard]] QString probeVersion(const QString& binary, const QString& runtimeDir) const;

    /// Wraps @p command in Bubblewrap: read-only system, writable working directory and agent
    /// files, no access to the other files of the home directory.
    [[nodiscard]] static Command sandbox(const Command& command, const Product& product, const Paths& paths,
                                         const QString& bwrap);

private:
    [[nodiscard]] Result<InstallRecord> installPrivate(const Product& product, const InstallRequest& request,
                                                       const std::optional<InstallRecord>& previous, const TaskContext& task);
    [[nodiscard]] Result<InstallRecord> installGlobal(const Product& product, const InstallRequest& request, const TaskContext& task);
    [[nodiscard]] Status runHelper(const QStringList& arguments, const TaskContext& task);
    [[nodiscard]] Status writeLauncher(const Product& product, InstallRecord& record, Transaction& transaction);

    Services m_services;
    Paths m_paths;
    SystemInfo m_system;
    RuntimeProvider m_runtime;
};

/// Environment carrying the proxy and the certificate authorities to child processes.
[[nodiscard]] QHash<QString, QString> networkEnvironment(const Settings& settings);

} // namespace aam
