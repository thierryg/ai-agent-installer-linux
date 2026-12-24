// SPDX-License-Identifier: MIT
/// @file AppContext.h
/// @brief Composition root: builds every service once and wires the dependencies.
#pragma once

#include "agents/AgentManager.h"
#include "agents/SanityCheck.h"
#include "announce/Announcer.h"
#include "backup/BackupManager.h"
#include "discovery/ChangeWatcher.h"
#include "discovery/Discovery.h"
#include "editor/DocumentStore.h"
#include "ide/IdeManager.h"
#include "repo/McpManager.h"
#include "repo/RepoConfigurator.h"
#include "sessions/ResumeService.h"
#include "sessions/WorkFiles.h"
#include "updates/UpdateManager.h"

#include <QCoreApplication>
#include <memory>

namespace aam {

/// Owns the services shared by the tray application and by the command line.
///
/// A context is immutable once created, except for the files its services manage. Changing the
/// settings or the policy means building a new context.
class AppContext {
public:
    /// @param paths File layout, normally Paths::forCurrentUser().
    [[nodiscard]] static Result<std::shared_ptr<AppContext>> create(const Paths& paths);

    const Paths paths;
    const Settings settings;
    const Policy policy;
    const Catalog catalog;
    const SystemInfo system;

    // Order matters: each service only refers to members declared above it.
    ProcessRunner runner;
    HttpClient http;
    LibsecretStore secrets;
    InstallStore installs;
    AuditLog audit;
    AuthManager auth;
    AgentManager agents;
    UpdateManager updates;
    SanityChecker sanity;
    DocumentStore documents;
    HookManager hooks;
    McpManager mcp;
    RepoScanner scanner;
    RepoConfigurator configurator;
    IdeManager ide;
    Discovery discovery;
    ChangeWatcher watcher;
    BackupManager backup;
    ResumeService resume;
    TerminalLauncher terminal;
    WorkFiles workFiles;
    Announcer announcer;

    /// Installed agents and versions, for the export manifest.
    [[nodiscard]] QJsonObject installedAgents() const;

private:
    AppContext(Paths p, Settings s, Policy pol, Catalog c);
};

} // namespace aam
