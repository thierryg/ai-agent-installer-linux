// SPDX-License-Identifier: MIT
/// @file UpdateManager.h
/// @brief Looks for new versions in the official registries and fetches the changelogs.
#pragma once

#include "agents/AgentManager.h"

#include <vector>

namespace aam {

struct UpdateInfo {
    QString productId;
    QString installed;
    QString available;
    bool updateAvailable{false};
    bool managed{false}; ///< Only managed products can be updated by this application.
};

class UpdateManager {
public:
    UpdateManager(IHttpClient& http, const AgentManager& agents, const Settings& settings)
        : m_http(http), m_agents(agents), m_settings(settings) {}

    /// Latest version published for @p product in the configured channel.
    [[nodiscard]] Result<QString> latestVersion(const Product& product, const TaskContext& task) const;
    [[nodiscard]] Result<UpdateInfo> check(const Product& product, const TaskContext& task) const;

    /// Release notes newer than @p since, as Markdown. The whole document when no section matches.
    [[nodiscard]] Result<QString> changelog(const Product& product, const QString& since, const TaskContext& task) const;

    /// Keeps the leading sections of a Markdown changelog whose version is above @p since.
    [[nodiscard]] static QString sectionsSince(const QString& markdown, const QString& since);
    /// Same as sectionsSince(), for a GitHub releases API document.
    [[nodiscard]] static Result<QString> releasesSince(const QByteArray& json, const QString& since);
    /// Selects a version in an npm packument or a PyPI document.
    [[nodiscard]] static Result<QString> selectVersion(InstallKind kind, const QByteArray& json, bool prerelease);

private:
    IHttpClient& m_http;
    const AgentManager& m_agents;
    const Settings& m_settings;
};

} // namespace aam
