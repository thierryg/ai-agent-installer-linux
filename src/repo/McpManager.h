// SPDX-License-Identifier: MIT
/// @file McpManager.h
/// @brief Model Context Protocol servers declared in the JSON configuration of the agents.
#pragma once

#include "catalog/Catalog.h"
#include "core/Paths.h"
#include "enterprise/Policy.h"

#include <vector>

namespace aam {

struct McpServer {
    QString name;
    QJsonObject definition; ///< `command`/`args`/`env`, or `type`/`url`.

    [[nodiscard]] bool isRemote() const { return definition.contains("url"); }
    [[nodiscard]] QString summary() const;
};

class McpManager {
public:
    McpManager(const Policy& policy, Paths paths) : m_policy(policy), m_paths(std::move(paths)) {}

    /// True when the MCP file of @p product is JSON and can be edited here.
    [[nodiscard]] static bool supports(const Product& product) { return !product.files.mcpKey.isEmpty(); }

    [[nodiscard]] Result<std::vector<McpServer>> list(const Product& product, const QString& repository) const;
    [[nodiscard]] Status put(const Product& product, const QString& repository, const McpServer& server);
    [[nodiscard]] Status remove(const Product& product, const QString& repository, const QString& name);

private:
    [[nodiscard]] Result<QString> file(const Product& product, const QString& repository) const;

    const Policy& m_policy;
    Paths m_paths;
};

} // namespace aam
