// SPDX-License-Identifier: MIT
/// @file Catalog.h
/// @brief Providers and products, described by JSON files rather than by code.
#pragma once

#include "core/Error.h"

#include <QJsonObject>
#include <QStringList>
#include <vector>

namespace aam {

enum class ProductType { Cli, Desktop, Sdk, Api, Web, Model, Framework };
enum class InstallKind { None, Npm, Pypi };

[[nodiscard]] QString toString(ProductType type);

/// How a product is installed. `kind == None` means "not installable on Linux by this tool".
struct InstallSpec {
    InstallKind kind{InstallKind::None};
    QString package;       ///< Registry name, such as "@openai/codex".
    QString binary;        ///< Command provided; empty for a pure library.
    QString minNode;       ///< Minimum Node.js version (npm products).
    QString python;        ///< Python version to provision when the system one does not fit.
    QString minPython;
    QString maxPython;     ///< Exclusive upper bound, or empty.
    QString note;          ///< Why it cannot be installed, or a remark shown before installing.
};

/// Authentication capabilities. Only what the vendor documents is listed.
struct AuthSpec {
    QStringList methods;   ///< Among "api_key", "subscription", "team", "enterprise", "cloud".
    QStringList apiKeyEnv; ///< Environment variables; the first one is used.
    QStringList loginArgs; ///< Arguments of the binary that start the vendor login.
    QString keyUrl;        ///< Page where a key is created.
    QString testUrl;       ///< Read-only endpoint used to verify a key, or empty.
    QString testHeader;    ///< Header carrying the key; `{key}` is replaced in testValue.
    QString testValue;
};

/// Where a CLI keeps its files. Paths are relative to the user home or to the repository root.
struct FileSpec {
    QString home;                ///< Configuration directory relative to `$HOME`.
    QString homeEnv;             ///< Variable that relocates it, or empty.
    QString userInstructions;
    QString projectInstructions;
    QString userSkills;
    QString projectSkills;
    QString userCommands;
    QString projectCommands;
    QString userAgents;
    QString projectAgents;
    QString userSettings;
    QString projectSettings;
    QString userMcp;
    QString projectMcp;
    QString mcpKey;              ///< Key of the server map: "mcpServers", "mcp_servers", ...
};

/// Hook support of a CLI.
struct HookSpec {
    QString dialect;     ///< "claude" style nested map, "copilot" flat map, or empty when unsupported.
    QString userFile;
    QString projectFile;
    QStringList events;
    int timeoutUnitMs{1000}; ///< Unit of the `timeout` field, in milliseconds.
};

/// Session storage and resumption.
struct SessionSpec {
    QString format;         ///< Reader identifier: "claude", "codex", "gemini", ... or empty.
    QString directory;      ///< Relative to the user home.
    QStringList resumeArgs; ///< `{id}` is replaced by the session identifier.
    QStringList forkArgs;
    QStringList webArgs;    ///< Arguments that expose a local session to the browser.
    QString webUrl;         ///< Page to open, or empty. `{id}` is replaced by the session identifier.
};

/// Files that a backup adds to the ones of FileSpec, by group: "instructions", "settings",
/// "memories", "hooks" or "sessions". An entry is a file, a directory ("dir/") or "dir/*.ext".
using BackupSpec = QHash<QString, QStringList>;

struct Product {
    QString id;
    QString providerId;
    QString name;
    ProductType type{ProductType::Web};
    QString description;
    QString homepage;
    QString documentation;
    QString changelogUrl; ///< Raw Markdown, or a GitHub releases API URL.
    InstallSpec install;
    AuthSpec auth;
    FileSpec files;
    HookSpec hooks;
    SessionSpec sessions;
    BackupSpec backup;

    [[nodiscard]] bool isInstallable() const { return install.kind != InstallKind::None; }
    [[nodiscard]] bool isAgent() const { return !files.home.isEmpty(); }
};

struct Provider {
    QString id;
    QString name;
    QString website;
    QString logo; ///< File name in assets/logos.
    QString specialties;
    std::vector<Product> products;
};

/// Immutable product catalog.
class Catalog {
public:
    /// Loads every `*.json` file of @p directory. One invalid file fails the whole load:
    /// a partially loaded catalog would silently hide products.
    [[nodiscard]] static Result<Catalog> load(const QString& directory);

    /// Parses and validates one provider document.
    [[nodiscard]] static Result<Provider> parseProvider(const QJsonObject& object);

    [[nodiscard]] const std::vector<Provider>& providers() const { return m_providers; }
    [[nodiscard]] const Provider* provider(const QString& id) const;
    [[nodiscard]] const Product* product(const QString& id) const;
    /// Products with a configuration directory, i.e. the agents that can be fully managed.
    [[nodiscard]] std::vector<const Product*> agents() const;
    [[nodiscard]] std::vector<const Product*> installable() const;
    /// Products that can be found on a computer: installable here, or providing a known command.
    [[nodiscard]] std::vector<const Product*> detectable() const;

private:
    std::vector<Provider> m_providers;
};

} // namespace aam
