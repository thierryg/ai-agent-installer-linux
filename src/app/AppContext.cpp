// SPDX-License-Identifier: MIT
#include "app/AppContext.h"

namespace aam {

AppContext::AppContext(Paths p, Settings s, Policy pol, Catalog c)
    : paths(std::move(p)), settings(std::move(s)), policy(std::move(pol)), catalog(std::move(c)), system(SystemInfo::detect()),
      http(settings), installs(paths.installsFile()), audit(paths.auditFile()), auth(secrets, http, policy, paths.config + "/licenses.json"),
      agents({runner, http, installs, auth, policy, audit, settings}, paths, system), updates(http, agents, settings),
      sanity(runner, agents, auth, policy, paths), documents(catalog, paths), hooks(catalog, runner, paths), mcp(policy, paths),
      scanner(catalog, runner), configurator(catalog, hooks), ide(runner, paths), discovery({catalog, agents, hooks, mcp, ide, runner}, paths),
      watcher({catalog, documents, hooks, mcp, ide}, paths),
      backup(catalog, hooks, policy, paths), resume(catalog, settings, paths.home), terminal(runner), workFiles(catalog, paths),
      announcer({catalog, runner, http, hooks, settings, system}, paths) {}

Result<std::shared_ptr<AppContext>> AppContext::create(const Paths& paths) {
    auto settings = Settings::load(paths.settingsFile());
    if (!settings)
        return std::unexpected(settings.error());
    auto policy = Policy::load(QLatin1String(Policy::kSystemFile), paths.policyFile());
    if (!policy)
        return std::unexpected(policy.error());
    auto catalog = Catalog::load(findAppData("catalog"));
    if (!catalog)
        return std::unexpected(catalog.error());
    std::shared_ptr<AppContext> context(new AppContext(paths, std::move(*settings), std::move(*policy), std::move(*catalog)));
    if (const Status status = context->ide.load(findAppData("catalog/ide/ide.json")); !status)
        return std::unexpected(status.error());
    return context;
}

QJsonObject AppContext::installedAgents() const {
    QJsonObject result;
    for (const Product* product : catalog.installable())
        if (const auto status = agents.status(*product); status && status->installed)
            result.insert(product->id, QJsonObject{{"version", status->version}, {"managed", status->managed}});
    return result;
}

} // namespace aam
