// SPDX-License-Identifier: MIT
/// @file RepoScanner.h
/// @brief Describes a Git repository and measures how ready it is for AI agents.
#pragma once

#include "catalog/Catalog.h"
#include "platform/Process.h"

#include <vector>

namespace aam {

/// One verifiable criterion of the readiness score.
struct ReadinessItem {
    QString id;
    QString title;
    int points{0};
    bool met{false};
    QString featureId; ///< Setup feature that satisfies it, or empty.
};

struct RepoReport {
    QString path;
    QString branch;
    QString remote;                                ///< Without credentials.
    std::vector<std::pair<QString, double>> languages; ///< Name and share in percent, sorted.
    QStringList buildSystems;
    QStringList testTools;
    QStringList ci;
    QStringList containers;
    QStringList agents;                            ///< Products already configured in the repository.
    bool hasReadme{false};
    bool hasLicense{false};
    int fileCount{0};
    QString buildCommand;                          ///< Best guess, empty when unknown.
    QString testCommand;
    std::vector<ReadinessItem> readiness;

    [[nodiscard]] int score() const; ///< 0 to 100.
};

class RepoScanner {
public:
    RepoScanner(const Catalog& catalog, IProcessRunner& runner) : m_catalog(catalog), m_runner(runner) {}
    [[nodiscard]] Result<RepoReport> scan(const QString& path, const TaskContext& task) const;

private:
    const Catalog& m_catalog;
    IProcessRunner& m_runner;
};

} // namespace aam
