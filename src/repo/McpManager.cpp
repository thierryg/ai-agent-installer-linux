// SPDX-License-Identifier: MIT
#include "repo/McpManager.h"

#include "core/FileUtil.h"
#include "core/Jsonc.h"
#include "core/Redactor.h"

#include <QJsonDocument>
#include <QRegularExpression>

namespace aam {

QString McpServer::summary() const {
    if (isRemote())
        return redactSecrets(definition.value("url").toString());
    QStringList parts{definition.value("command").toString()};
    parts += toStringList(definition.value("args"));
    return redactSecrets(parts.join(u' '));
}

Result<QString> McpManager::file(const Product& product, const QString& repository) const {
    const QString relative = repository.isEmpty() ? product.files.userMcp : product.files.projectMcp;
    if (!supports(product) || relative.isEmpty())
        return fail(ErrorCode::Unsupported, QStringLiteral("The MCP servers of %1 cannot be managed here").arg(product.name), {},
                    QStringLiteral("Edit its configuration file in the editor"));
    return (repository.isEmpty() ? m_paths.home : repository) + u'/' + relative;
}

Result<std::vector<McpServer>> McpManager::list(const Product& product, const QString& repository) const {
    const auto path = file(product, repository);
    if (!path)
        return std::unexpected(path.error());
    const auto root = jsonc::readFileOrEmpty(*path);
    if (!root)
        return std::unexpected(root.error());
    std::vector<McpServer> servers;
    const QJsonObject map = root->value(product.files.mcpKey).toObject();
    for (auto it = map.begin(); it != map.end(); ++it)
        servers.push_back({it.key(), it.value().toObject()});
    return servers;
}

Status McpManager::put(const Product& product, const QString& repository, const McpServer& server) {
    static const QRegularExpression pattern(QStringLiteral("\\A[A-Za-z0-9_-]{1,64}\\z"));
    if (!pattern.match(server.name).hasMatch())
        return fail(ErrorCode::InvalidArgument, QStringLiteral("Invalid server name"), server.name, QStringLiteral("Use letters, digits, '-' and '_'"));
    if (const Status status = m_policy.checkMcpServer(server.name); !status)
        return status;
    const QString url = server.definition.value("url").toString();
    if (server.isRemote() ? !url.startsWith(QStringLiteral("https://")) && !url.startsWith(QStringLiteral("http://localhost")) &&
                                !url.startsWith(QStringLiteral("http://127.0.0.1"))
                          : server.definition.value("command").toString().isEmpty())
        return fail(ErrorCode::InvalidArgument, QStringLiteral("A server needs a command, or an HTTPS URL"));
    if (!repository.isEmpty() && containsSecret(QString::fromUtf8(QJsonDocument(server.definition).toJson())))
        return fail(ErrorCode::InvalidArgument, QStringLiteral("A credential must not be stored in a repository"), server.name,
                    QStringLiteral("Reference an environment variable such as ${API_TOKEN}"));
    const auto path = file(product, repository);
    if (!path)
        return std::unexpected(path.error());
    const auto root = jsonc::readFileOrEmpty(*path);
    if (!root)
        return std::unexpected(root.error());
    QJsonObject map = root->value(product.files.mcpKey).toObject();
    map.insert(server.name, server.definition);
    return jsonc::updateFile(*path, product.files.mcpKey, map);
}

Status McpManager::remove(const Product& product, const QString& repository, const QString& name) {
    const auto path = file(product, repository);
    if (!path)
        return std::unexpected(path.error());
    const auto root = jsonc::readFileOrEmpty(*path);
    if (!root)
        return std::unexpected(root.error());
    QJsonObject map = root->value(product.files.mcpKey).toObject();
    if (!map.contains(name))
        return fail(ErrorCode::NotFound, QStringLiteral("Unknown MCP server"), name);
    map.remove(name);
    return jsonc::updateFile(*path, product.files.mcpKey, map);
}

} // namespace aam
