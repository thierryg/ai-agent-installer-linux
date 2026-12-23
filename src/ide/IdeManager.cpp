// SPDX-License-Identifier: MIT
#include "ide/IdeManager.h"

#include "core/FileUtil.h"
#include "core/Jsonc.h"
#include "core/Version.h"

#include <QDir>
#include <QFileInfo>
#include <algorithm>

namespace aam {
namespace {

/// Labels like "%config.description%" refer to package.nls.json.
QString localize(const QString& text, const QJsonObject& labels) {
    if (text.size() < 3 || !text.startsWith(u'%') || !text.endsWith(u'%'))
        return text;
    const QJsonValue label = labels.value(text.mid(1, text.size() - 2));
    return label.isObject() ? label.toObject().value("message").toString() : label.toString(text);
}

} // namespace

Status IdeManager::load(const QString& catalogFile) {
    const auto root = readJsonObject(catalogFile);
    if (!root)
        return std::unexpected(root.error());
    m_editors.clear();
    m_extensions.clear();
    for (const QJsonValue& value : root->value("editors").toArray()) {
        const QJsonObject o = value.toObject();
        const auto text = [&](const char* key) { return o.value(QLatin1String(key)).toString(); };
        m_editors.push_back({text("id"), text("name"), text("vendor"), text("agent"), text("description"), text("homepage"),
                             text("logo"), text("command"), text("family"), text("settings"), text("extensions"),
                             o.value("openVsx").toBool(), {}});
    }
    for (const QJsonValue& value : root->value("extensions").toArray()) {
        const QJsonObject o = value.toObject();
        const auto text = [&](const char* key) { return o.value(QLatin1String(key)).toString(); };
        m_extensions.push_back({text("id"), text("name"), text("vendor"), text("description"), text("note"), text("logo"),
                                text("productId"), o.value("openVsx").toBool(), o.value("marketplace").toBool()});
    }
    if (m_editors.empty() || m_extensions.empty())
        return fail(ErrorCode::Parse, QStringLiteral("The IDE catalog is empty"), catalogFile);
    return {};
}

std::vector<IdeEditor> IdeManager::detect() const {
    std::vector<IdeEditor> editors = m_editors;
    const QStringList extra{m_paths.userBinDir(), "/snap/bin", "/var/lib/flatpak/exports/bin",
                            m_paths.home + "/.local/share/JetBrains/Toolbox/scripts"};
    for (IdeEditor& editor : editors)
        if (!editor.command.isEmpty())
            editor.path = m_runner.findExecutable(editor.command, extra);
    return editors;
}

Result<QHash<QString, QString>> IdeManager::installed(const IdeEditor& editor) const {
    if (editor.path.isEmpty() || editor.family != u"vscode")
        return fail(ErrorCode::Unsupported, QStringLiteral("%1 extensions cannot be managed from here").arg(editor.name));
    const auto output = m_runner.runChecked({editor.path, {"--list-extensions", "--show-versions"}});
    if (!output)
        return std::unexpected(output.error());
    QHash<QString, QString> result;
    for (const QString& line : output->standardOutput.split(u'\n')) {
        const qsizetype at = line.lastIndexOf(u'@');
        if (at > 0 && !line.contains(u' '))
            result.insert(line.left(at).trimmed().toLower(), line.mid(at + 1).trimmed());
    }
    return result;
}

Status IdeManager::install(const IdeEditor& editor, const IdeExtension& extension, const TaskContext& task) {
    if (!extension.availableFor(editor))
        return fail(ErrorCode::Unsupported, QStringLiteral("%1 is not published in the registry used by %2").arg(extension.name, editor.name), extension.note);
    Command command{editor.path, {"--install-extension", extension.id, "--force"}};
    command.timeoutMs = 300'000;
    const auto output = m_runner.runChecked(command, task);
    if (!output)
        return std::unexpected(output.error());
    // Some editors report a missing extension on stdout with a zero exit code.
    const auto now = installed(editor);
    if (now && !now->contains(extension.id.toLower()))
        return fail(ErrorCode::ProcessFailed, QStringLiteral("%1 did not install the extension").arg(editor.name), output->standardOutput.right(1000));
    return {};
}

Status IdeManager::uninstall(const IdeEditor& editor, const IdeExtension& extension, const TaskContext& task) {
    const auto output = m_runner.runChecked({editor.path, {"--uninstall-extension", extension.id}}, task);
    return output ? Status{} : Status(std::unexpected(output.error()));
}

Result<std::vector<IdeSetting>> IdeManager::settings(const IdeEditor& editor, const IdeExtension& extension) const {
    const QDir root(m_paths.home + u'/' + editor.extensions);
    QString best;
    std::optional<Version> bestVersion;
    for (const QString& name : root.entryList({extension.id + "-*"}, QDir::Dirs)) {
        const auto version = Version::parse(name.mid(extension.id.size() + 1));
        if (version && (!bestVersion || *version > *bestVersion)) {
            bestVersion = version;
            best = root.filePath(name);
        }
    }
    if (best.isEmpty())
        return fail(ErrorCode::NotFound, QStringLiteral("%1 is not installed in %2").arg(extension.name, editor.name));
    const auto manifest = readJsonObject(best + "/package.json");
    if (!manifest)
        return std::unexpected(manifest.error());
    const auto labels = readJsonObjectOrEmpty(best + "/package.nls.json").value_or(QJsonObject{});
    const auto user = jsonc::readFileOrEmpty(m_paths.home + u'/' + editor.settings);
    if (!user)
        return std::unexpected(user.error());

    const QJsonValue configuration = manifest->value("contributes").toObject().value("configuration");
    const QJsonArray sections = configuration.isArray() ? configuration.toArray() : QJsonArray{configuration};
    std::vector<IdeSetting> result;
    for (const QJsonValue& section : sections) {
        const QJsonObject properties = section.toObject().value("properties").toObject();
        for (auto it = properties.begin(); it != properties.end(); ++it) {
            const QJsonObject o = it.value().toObject();
            if (o.contains("deprecationMessage") || o.contains("markdownDeprecationMessage"))
                continue;
            const QJsonValue type = o.value("type");
            QString text = o.value("markdownDescription").toString();
            if (text.isEmpty())
                text = o.value("description").toString();
            result.push_back({it.key(), type.isArray() ? type.toArray().at(0).toString() : type.toString(), localize(text, labels),
                              o.value("default"), toStringList(o.value("enum")), user->value(it.key())});
        }
    }
    std::ranges::sort(result, {}, &IdeSetting::key);
    return result;
}

Status IdeManager::setSetting(const IdeEditor& editor, const QString& key, const QJsonValue& value) {
    if (editor.settings.isEmpty())
        return fail(ErrorCode::Unsupported, QStringLiteral("%1 has no settings file").arg(editor.name));
    return jsonc::updateFile(m_paths.home + u'/' + editor.settings, key, value);
}

Status IdeManager::recommend(const QString& repository, const QStringList& ids) {
    const QString path = repository + "/.vscode/extensions.json";
    const auto current = jsonc::readFileOrEmpty(path);
    if (!current)
        return std::unexpected(current.error());
    QStringList all = toStringList(current->value("recommendations"));
    all += ids;
    all.removeDuplicates();
    return jsonc::updateFile(path, QStringLiteral("recommendations"), QJsonArray::fromStringList(all));
}

} // namespace aam
