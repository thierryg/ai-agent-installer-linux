// SPDX-License-Identifier: MIT
/// @file HookManager.h
/// @brief One model for Git hooks and for the hooks of every supported agent.
#pragma once

#include "catalog/Catalog.h"
#include "core/Paths.h"
#include "platform/Process.h"

#include <vector>

namespace aam {

/// Canonical hook definition.
struct Hook {
    static constexpr auto kGit = "git";

    QString productId;  ///< Agent product, or kGit.
    QString event;
    QString matcher;    ///< Tool filter; empty for all. Not used by Git and flat dialects.
    QString command;    ///< Shell command.
    int timeoutSeconds{60};
    bool enabled{true};
    QString description;

    /// Identity: two hooks with the same key are the same hook.
    [[nodiscard]] QString key() const;
    [[nodiscard]] QJsonObject toJson() const;
    [[nodiscard]] static Hook fromJson(const QJsonObject& object);
};

/// Lists, edits, disables and deploys hooks.
///
/// Enabled agent hooks live in the file read by the agent. Disabled hooks, and every Git hook,
/// live in a manifest: `.aam/hooks.json` in a repository (meant to be committed, so that another
/// computer can deploy them), or `hooks.json` in the user configuration directory.
class HookManager {
public:
    HookManager(const Catalog& catalog, IProcessRunner& runner, Paths paths)
        : m_catalog(catalog), m_runner(runner), m_paths(std::move(paths)) {}

    static const QStringList& gitEvents();

    /// @param repository Working tree, or empty for the user scope.
    [[nodiscard]] Result<std::vector<Hook>> list(const QString& repository) const;
    [[nodiscard]] Status add(const QString& repository, const Hook& hook);
    [[nodiscard]] Status remove(const QString& repository, const Hook& hook);
    [[nodiscard]] Status setEnabled(const QString& repository, const Hook& hook, bool enabled);
    [[nodiscard]] Status replace(const QString& repository, const Hook& before, const Hook& after);

    /// Regenerates the Git dispatchers and activates them in this clone.
    [[nodiscard]] Status deployGitHooks(const QString& repository);
    /// True when this clone runs the dispatchers.
    [[nodiscard]] bool gitHooksActive(const QString& repository) const;

    /// Runs @p hook once with a sample event on stdin.
    [[nodiscard]] Result<ProcessOutput> test(const QString& repository, const Hook& hook, const TaskContext& task) const;

    /// Portable document holding every hook of the scope.
    [[nodiscard]] Result<QJsonObject> exportHooks(const QString& repository) const;
    /// Adds the hooks of @p document that are not present yet. They are imported *disabled*:
    /// a hook is code, and it must be reviewed before it runs on a new computer.
    [[nodiscard]] Result<int> importHooks(const QString& repository, const QJsonObject& document);

private:
    [[nodiscard]] QString manifestPath(const QString& repository) const;
    [[nodiscard]] Result<QString> agentFile(const Product& product, const QString& repository) const;
    [[nodiscard]] Result<std::vector<Hook>> readManifest(const QString& repository) const;
    [[nodiscard]] Status writeManifest(const QString& repository, const std::vector<Hook>& hooks) const;
    [[nodiscard]] Result<std::vector<Hook>> readAgent(const Product& product, const QString& repository) const;
    [[nodiscard]] Status addToAgent(const Product& product, const QString& repository, const Hook& hook) const;
    [[nodiscard]] Status removeFromAgent(const Product& product, const QString& repository, const Hook& hook) const;
    [[nodiscard]] Status validate(const Hook& hook) const;

    const Catalog& m_catalog;
    IProcessRunner& m_runner;
    Paths m_paths;
};

} // namespace aam
