// SPDX-License-Identifier: MIT
/// @file IdeManager.h
/// @brief Detects code editors and manages the AI extensions of the VS Code family.
#pragma once

#include "core/Paths.h"
#include "platform/Process.h"

#include <QJsonValue>
#include <vector>

namespace aam {

struct IdeEditor {
    QString id, name, vendor, agent, description, homepage, logo;
    QString command;    ///< Command-line launcher, empty for a web service.
    QString family;     ///< "vscode", "zed", "jetbrains", "other" or "web".
    QString settings;   ///< User settings file, relative to the home directory.
    QString extensions; ///< Extension directory, relative to the home directory.
    bool openVsx{false}; ///< Uses the Open VSX registry instead of the Microsoft marketplace.
    QString path;       ///< Filled by detect(): empty when not installed.
};

struct IdeExtension {
    QString id, name, vendor, description, note, logo;
    QString productId; ///< Agent CLI it belongs to, or empty.
    bool openVsx{true};
    bool marketplace{true};

    [[nodiscard]] bool availableFor(const IdeEditor& editor) const { return editor.openVsx ? openVsx : marketplace; }
};

/// One setting contributed by an installed extension.
struct IdeSetting {
    QString key;
    QString type; ///< JSON schema type: "boolean", "string", "number", "array", ...
    QString description;
    QJsonValue defaultValue;
    QStringList choices;
    QJsonValue value; ///< Undefined when the user did not override the default.
};

class IdeManager {
public:
    IdeManager(IProcessRunner& runner, Paths paths) : m_runner(runner), m_paths(std::move(paths)) {}

    /// Loads the editor and extension catalog.
    [[nodiscard]] Status load(const QString& catalogFile);
    [[nodiscard]] const std::vector<IdeExtension>& extensions() const { return m_extensions; }
    [[nodiscard]] const std::vector<IdeEditor>& editors() const { return m_editors; }
    /// Every known editor, with the launcher path of the installed ones.
    [[nodiscard]] std::vector<IdeEditor> detect() const;

    /// Installed extensions: identifier (lower case) to version.
    [[nodiscard]] Result<QHash<QString, QString>> installed(const IdeEditor& editor) const;
    [[nodiscard]] Status install(const IdeEditor& editor, const IdeExtension& extension, const TaskContext& task);
    [[nodiscard]] Status uninstall(const IdeEditor& editor, const IdeExtension& extension, const TaskContext& task);

    /// Settings declared by the installed @p extension itself, merged with the user values.
    [[nodiscard]] Result<std::vector<IdeSetting>> settings(const IdeEditor& editor, const IdeExtension& extension) const;
    /// Writes one setting, keeping comments; an undefined @p value restores the default.
    [[nodiscard]] Status setSetting(const IdeEditor& editor, const QString& key, const QJsonValue& value);

    /// Adds @p ids to the recommendations of a repository (`.vscode/extensions.json`).
    [[nodiscard]] Status recommend(const QString& repository, const QStringList& ids);

private:
    IProcessRunner& m_runner;
    Paths m_paths;
    std::vector<IdeEditor> m_editors;
    std::vector<IdeExtension> m_extensions;
};

} // namespace aam
