// SPDX-License-Identifier: MIT
#include "enterprise/Policy.h"

#include "core/FileUtil.h"
#include "core/Version.h"

namespace aam {
namespace {

/// Marks an intersection that became empty, which must not read as "no restriction".
const QString kNothing = QStringLiteral("<none>");

QStringList intersect(const QStringList& a, const QStringList& b) {
    if (a.isEmpty())
        return b;
    if (b.isEmpty())
        return a;
    QStringList result;
    for (const QString& item : a)
        if (b.contains(item))
            result << item;
    return result.isEmpty() ? QStringList{kNothing} : result;
}

QStringList unite(QStringList a, const QStringList& b) {
    a += b;
    a.removeDuplicates();
    return a;
}

Status denied(const QString& what) {
    return fail(ErrorCode::PolicyViolation, QStringLiteral("Blocked by policy: %1").arg(what), {},
                QStringLiteral("Ask the administrator, or review the policy page"));
}

bool permits(const QStringList& allowList, const QString& item) {
    return allowList.isEmpty() || allowList.contains(item);
}

} // namespace

Result<Policy> Policy::fromJson(const QJsonObject& o) {
    static const QStringList known = {"schema", "allowedProviders", "blockedProducts", "allowedInstallModes",
                                      "allowedAuthMethods", "allowedMcpServers", "blockedMcpServers",
                                      "minimumVersions", "requireSandbox", "allowSessionExport"};
    // A misspelt rule would be silently inactive: reject it.
    for (const QString& key : o.keys())
        if (!known.contains(key))
            return fail(ErrorCode::Parse, QStringLiteral("Unknown policy rule '%1'").arg(key));
    Policy p;
    for (const auto& [key, target] : {std::pair{"allowedProviders", &p.allowedProviders},
                                      std::pair{"blockedProducts", &p.blockedProducts},
                                      std::pair{"allowedInstallModes", &p.allowedInstallModes},
                                      std::pair{"allowedAuthMethods", &p.allowedAuthMethods},
                                      std::pair{"allowedMcpServers", &p.allowedMcpServers},
                                      std::pair{"blockedMcpServers", &p.blockedMcpServers}}) {
        const QJsonValue value = o.value(QLatin1String(key));
        if (!value.isUndefined() && !value.isArray())
            return fail(ErrorCode::Parse, QStringLiteral("Policy rule '%1' must be a list").arg(QLatin1String(key)));
        *target = toStringList(value);
    }
    const QJsonObject versions = o.value("minimumVersions").toObject();
    for (auto it = versions.begin(); it != versions.end(); ++it) {
        if (!Version::parse(it.value().toString()))
            return fail(ErrorCode::Parse, QStringLiteral("Invalid minimum version for '%1'").arg(it.key()));
        p.minimumVersions.insert(it.key(), it.value().toString());
    }
    for (const char* key : {"requireSandbox", "allowSessionExport"})
        if (const QJsonValue value = o.value(QLatin1String(key)); !value.isUndefined() && !value.isBool())
            return fail(ErrorCode::Parse, QStringLiteral("Policy rule '%1' must be true or false").arg(QLatin1String(key)));
    p.requireSandbox = o.value("requireSandbox").toBool(false);
    p.allowSessionExport = o.value("allowSessionExport").toBool(true);
    return p;
}

QJsonObject Policy::toJson() const {
    QJsonObject versions;
    for (auto it = minimumVersions.cbegin(); it != minimumVersions.cend(); ++it)
        versions.insert(it.key(), it.value());
    return {{"schema", 1},
            {"allowedProviders", QJsonArray::fromStringList(allowedProviders)},
            {"blockedProducts", QJsonArray::fromStringList(blockedProducts)},
            {"allowedInstallModes", QJsonArray::fromStringList(allowedInstallModes)},
            {"allowedAuthMethods", QJsonArray::fromStringList(allowedAuthMethods)},
            {"allowedMcpServers", QJsonArray::fromStringList(allowedMcpServers)},
            {"blockedMcpServers", QJsonArray::fromStringList(blockedMcpServers)},
            {"minimumVersions", versions},
            {"requireSandbox", requireSandbox},
            {"allowSessionExport", allowSessionExport}};
}

Policy Policy::merge(const Policy& a, const Policy& b) {
    Policy p;
    p.allowedProviders = intersect(a.allowedProviders, b.allowedProviders);
    p.blockedProducts = unite(a.blockedProducts, b.blockedProducts);
    p.allowedInstallModes = intersect(a.allowedInstallModes, b.allowedInstallModes);
    p.allowedAuthMethods = intersect(a.allowedAuthMethods, b.allowedAuthMethods);
    p.allowedMcpServers = intersect(a.allowedMcpServers, b.allowedMcpServers);
    p.blockedMcpServers = unite(a.blockedMcpServers, b.blockedMcpServers);
    p.minimumVersions = a.minimumVersions;
    for (auto it = b.minimumVersions.cbegin(); it != b.minimumVersions.cend(); ++it) {
        const auto existing = Version::parse(p.minimumVersions.value(it.key()));
        const auto candidate = Version::parse(it.value());
        if (candidate && (!existing || *candidate > *existing))
            p.minimumVersions.insert(it.key(), it.value());
    }
    p.requireSandbox = a.requireSandbox || b.requireSandbox;
    p.allowSessionExport = a.allowSessionExport && b.allowSessionExport;
    return p;
}

Result<Policy> Policy::load(const QString& systemFile, const QString& userFile) {
    Policy merged;
    for (const QString& file : {systemFile, userFile}) {
        const auto object = readJsonObjectOrEmpty(file);
        if (!object)
            return std::unexpected(object.error());
        const auto policy = fromJson(*object);
        if (!policy)
            return fail(policy.error().code, policy.error().message, file);
        merged = merge(merged, *policy);
    }
    return merged;
}

Status Policy::checkProduct(const Product& product) const {
    if (!permits(allowedProviders, product.providerId))
        return denied(QStringLiteral("provider %1").arg(product.providerId));
    if (blockedProducts.contains(product.id))
        return denied(QStringLiteral("product %1").arg(product.name));
    return {};
}

Status Policy::checkInstall(const Product& product, const QString& mode, bool sandboxed) const {
    if (const Status status = checkProduct(product); !status)
        return status;
    if (!permits(allowedInstallModes, mode))
        return denied(QStringLiteral("install mode %1").arg(mode));
    if (requireSandbox && !sandboxed)
        return denied(QStringLiteral("the sandbox is mandatory"));
    return {};
}

Status Policy::checkVersion(const Product& product, const QString& version) const {
    const auto minimum = Version::parse(minimumVersions.value(product.id));
    if (!minimum)
        return {};
    const auto actual = Version::parse(version);
    if (!actual || *actual < *minimum)
        return denied(QStringLiteral("%1 must be at least version %2").arg(product.name, minimum->toString()));
    return {};
}

Status Policy::checkAuthMethod(const QString& method) const {
    return permits(allowedAuthMethods, method) ? Status{} : denied(QStringLiteral("authentication method %1").arg(method));
}

Status Policy::checkMcpServer(const QString& name) const {
    if (!permits(allowedMcpServers, name) || blockedMcpServers.contains(name))
        return denied(QStringLiteral("MCP server %1").arg(name));
    return {};
}

Status Policy::checkSessionExport() const {
    return allowSessionExport ? Status{} : denied(QStringLiteral("session export"));
}

} // namespace aam
