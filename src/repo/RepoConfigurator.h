// SPDX-License-Identifier: MIT
/// @file RepoConfigurator.h
/// @brief "A la carte" preparation of a repository: preview first, then apply.
#pragma once

#include "repo/HookManager.h"
#include "repo/RepoScanner.h"

namespace aam {

/// An optional item of the setup page.
struct SetupFeature {
    QString id;
    QString group;
    QString title;
    QString description;
    bool recommended{false};
};

/// A file about to be created or modified.
struct FileChange {
    QString path; ///< Relative to the repository.
    QString before;
    QString after;
};

/// Everything the selected features would do.
struct SetupPlan {
    std::vector<FileChange> files;
    std::vector<Hook> hooks;
    QStringList notes; ///< Items skipped because they already exist or do not apply.
};

class RepoConfigurator {
public:
    RepoConfigurator(const Catalog& catalog, HookManager& hooks) : m_catalog(catalog), m_hooks(hooks) {}

    static const std::vector<SetupFeature>& features();

    /// Computes the changes. Existing files are completed, never overwritten.
    /// @param agents Products to configure.
    [[nodiscard]] Result<SetupPlan> plan(const RepoReport& report, const QStringList& features, const QStringList& agents) const;

    /// Applies @p plan. If one write fails, the files already written are restored.
    [[nodiscard]] Status apply(const QString& repository, const SetupPlan& plan);

    /// Instructions generated from the scan.
    [[nodiscard]] static QString instructions(const RepoReport& report);

private:
    const Catalog& m_catalog;
    HookManager& m_hooks;
};

} // namespace aam
