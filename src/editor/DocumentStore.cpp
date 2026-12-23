// SPDX-License-Identifier: MIT
#include "editor/DocumentStore.h"

#include "core/FileUtil.h"
#include "core/Jsonc.h"
#include "core/Redactor.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>

namespace aam {

QString toString(DocumentKind kind) {
    switch (kind) {
    case DocumentKind::Instructions: return QStringLiteral("instructions");
    case DocumentKind::Skill: return QStringLiteral("skill");
    case DocumentKind::Command: return QStringLiteral("command");
    case DocumentKind::Agent: return QStringLiteral("subagent");
    case DocumentKind::Settings: return QStringLiteral("settings");
    case DocumentKind::Mcp: return QStringLiteral("mcp");
    case DocumentKind::Hooks: return QStringLiteral("hooks");
    case DocumentKind::Memory: return QStringLiteral("memory");
    case DocumentKind::Library: return QStringLiteral("library");
    }
    return {};
}

std::vector<Document> DocumentStore::list(const QStringList& repositories) const {
    std::vector<Document> documents;
    QSet<QString> seen;
    const auto add = [&](DocumentKind kind, const QString& product, const QString& scope, const QString& path, const QString& title) {
        const QString key = path + u'|' + product;
        if (seen.contains(key))
            return;
        seen.insert(key);
        documents.push_back({kind, product, scope, title, path, QFileInfo::exists(path)});
    };
    const auto scan = [&](const Product& product, const QString& root, const QString& scope, bool user) {
        const FileSpec& f = product.files;
        const auto single = [&](DocumentKind kind, const QString& relative) {
            if (!relative.isEmpty())
                add(kind, product.id, scope, root + u'/' + relative, relative);
        };
        single(DocumentKind::Instructions, user ? f.userInstructions : f.projectInstructions);
        single(DocumentKind::Settings, user ? f.userSettings : f.projectSettings);
        single(DocumentKind::Mcp, user ? f.userMcp : f.projectMcp);
        single(DocumentKind::Hooks, user ? product.hooks.userFile : product.hooks.projectFile);
        if (const QString skills = user ? f.userSkills : f.projectSkills; !skills.isEmpty())
            for (const QString& name : QDir(root + u'/' + skills).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
                if (const QString path = root + u'/' + skills + u'/' + name + "/SKILL.md"; QFileInfo::exists(path))
                    add(DocumentKind::Skill, product.id, scope, path, name);
        for (const auto& [kind, relative] : {std::pair{DocumentKind::Command, user ? f.userCommands : f.projectCommands},
                                             std::pair{DocumentKind::Agent, user ? f.userAgents : f.projectAgents}}) {
            if (relative.isEmpty())
                continue;
            const QDir directory(root + u'/' + relative);
            QDirIterator it(directory.path(), {"*.md", "*.toml"}, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString path = it.next();
                add(kind, product.id, scope, path, directory.relativeFilePath(path));
            }
        }
    };
    for (const Product* product : m_catalog.agents()) {
        scan(*product, m_paths.home, QStringLiteral("user"), true);
        for (const QString& repository : repositories)
            scan(*product, repository, repository, false);
        if (product->id == u"claude-code") {
            // Per-project memories written by the agent itself.
            QDirIterator it(m_paths.home + "/.claude/projects", {"*.md"}, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext())
                if (const QString path = it.next(); path.contains(QStringLiteral("/memory/")))
                    add(DocumentKind::Memory, product->id, QStringLiteral("user"), path, path.section(u'/', -3));
        }
    }
    QDirIterator it(m_paths.libraryDir(), {"*.md"}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        add(DocumentKind::Library, {}, QStringLiteral("user"), path, QDir(m_paths.libraryDir()).relativeFilePath(path));
    }
    return documents;
}

Result<Document> DocumentStore::create(const Product* product, DocumentKind kind, const QString& name, const QString& repository) const {
    static const QRegularExpression pattern(QStringLiteral("\\A[a-z0-9]+(?:-[a-z0-9]+)*\\z"));
    if (!pattern.match(name).hasMatch() || name.size() > 64)
        return fail(ErrorCode::InvalidArgument, QStringLiteral("Use lower-case letters, digits and hyphens (64 characters at most)"), name);
    const bool user = repository.isEmpty();
    const QString root = user ? m_paths.home : repository;
    QString path;
    if (product == nullptr) {
        path = m_paths.libraryDir() + "/skills/" + name + "/SKILL.md";
        kind = DocumentKind::Library;
    } else {
        const FileSpec& f = product->files;
        const QString directory = kind == DocumentKind::Skill     ? (user ? f.userSkills : f.projectSkills)
                                  : kind == DocumentKind::Command ? (user ? f.userCommands : f.projectCommands)
                                  : kind == DocumentKind::Agent   ? (user ? f.userAgents : f.projectAgents)
                                                                  : QString();
        if (directory.isEmpty())
            return fail(ErrorCode::Unsupported, QStringLiteral("%1 does not support this type of file in this location").arg(product->name));
        path = root + u'/' + directory + u'/' + name + (kind == DocumentKind::Skill ? "/SKILL.md" : ".md");
    }
    if (QFileInfo::exists(path))
        return fail(ErrorCode::AlreadyExists, QStringLiteral("This name is already used"), path);
    return Document{kind, product ? product->id : QString(), user ? QStringLiteral("user") : repository, name, path, false};
}

QString DocumentStore::skeleton(DocumentKind kind, const QString& name) {
    if (kind == DocumentKind::Skill || kind == DocumentKind::Library)
        return QStringLiteral("---\nname: %1\ndescription: Describe what this skill does and when to use it.\n---\n\n# %1\n\n## Instructions\n\n1. First step.\n\n## Examples\n\n").arg(name);
    if (kind == DocumentKind::Agent)
        return QStringLiteral("---\nname: %1\ndescription: Describe when this subagent must be used.\n---\n\nYou are a specialist in ...\n").arg(name);
    if (kind == DocumentKind::Command)
        return QStringLiteral("---\ndescription: Describe this command.\n---\n\nPerform the following task: $ARGUMENTS\n");
    return QStringLiteral("# Project instructions\n\n## Build and test\n\n## Conventions\n");
}

std::vector<Diagnostic> DocumentStore::validate(DocumentKind kind, const QString& path, const QString& text) {
    std::vector<Diagnostic> result;
    if (containsSecret(text))
        result.push_back({0, false, QStringLiteral("The file seems to contain a credential")});
    if (path.endsWith(QStringLiteral(".json"))) {
        if (const auto parsed = jsonc::parse(text.toUtf8()); !parsed)
            result.push_back({parsed.error().message.section(u' ', -1).toInt(), true, parsed.error().message + ": " + parsed.error().detail});
        return result;
    }
    if (!path.endsWith(QStringLiteral(".md")))
        return result;

    const QStringList lines = text.split(u'\n');
    const bool named = path.endsWith(QStringLiteral("/SKILL.md")) || kind == DocumentKind::Agent;
    QHash<QString, QString> fields;
    if (lines.first().trimmed() == u"---") {
        qsizetype end = 1;
        while (end < lines.size() && lines[end].trimmed() != u"---")
            ++end;
        if (end == lines.size()) {
            result.push_back({1, true, QStringLiteral("The front matter is not closed by '---'")});
            return result;
        }
        static const QRegularExpression entry(QStringLiteral("^([A-Za-z][\\w-]*):(?:\\s+(.*))?$"));
        for (qsizetype i = 1; i < end; ++i) {
            const QString& line = lines[i];
            if (line.trimmed().isEmpty() || line.startsWith(u' ') || line.startsWith(u'#') || line.startsWith(u'-'))
                continue; // Continuation, comment or list item.
            if (line.startsWith(u'\t')) {
                result.push_back({static_cast<int>(i + 1), true, QStringLiteral("YAML does not allow tabs for indentation")});
            } else if (const auto match = entry.match(line); match.hasMatch()) {
                fields.insert(match.captured(1), match.captured(2).trimmed());
            } else {
                result.push_back({static_cast<int>(i + 1), true, QStringLiteral("Expected 'key: value'")});
            }
        }
    } else if (named) {
        result.push_back({1, true, QStringLiteral("The front matter is missing (a block delimited by '---')")});
        return result;
    }
    if (named) {
        for (const QString& key : {QStringLiteral("name"), QStringLiteral("description")})
            if (!fields.contains(key))
                result.push_back({1, true, QStringLiteral("The front matter has no '%1'").arg(key)});
        const QString directory = QFileInfo(path).absoluteDir().dirName();
        if (path.endsWith(QStringLiteral("/SKILL.md")) && fields.contains("name") && fields.value("name") != directory)
            result.push_back({1, false, QStringLiteral("The name differs from the directory '%1'").arg(directory)});
        if (fields.value("description").size() > 1024)
            result.push_back({1, false, QStringLiteral("The description exceeds 1024 characters")});
    }
    const auto fences = std::ranges::count_if(lines, [](const QString& line) { return line.trimmed().startsWith(QStringLiteral("```")); });
    if (fences % 2 != 0)
        result.push_back({0, false, QStringLiteral("A code block is not closed")});
    return result;
}

QString DocumentStore::historyDir(const QString& path) const {
    const QByteArray digest = QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex().left(24);
    return m_paths.data + "/history/" + QString::fromLatin1(digest);
}

QStringList DocumentStore::history(const QString& path) const {
    const QDir directory(historyDir(path));
    QStringList result;
    for (const QString& name : directory.entryList(QDir::Files, QDir::Name | QDir::Reversed))
        result << directory.filePath(name);
    return result;
}

Status DocumentStore::archive(const QString& path) const {
    const auto current = readFile(path);
    if (!current)
        return current.error().code == ErrorCode::NotFound ? Status{} : Status(std::unexpected(current.error()));
    const QString stamp = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd'T'HHmmsszzz"));
    if (const Status status = writeFile(historyDir(path) + u'/' + stamp, *current, true); !status)
        return status;
    const QStringList versions = history(path);
    for (qsizetype i = kMaxVersions; i < versions.size(); ++i)
        QFile::remove(versions[i]);
    return {};
}

Status DocumentStore::save(const Document& document, const QString& text, bool allowErrors) {
    if (!allowErrors)
        for (const Diagnostic& diagnostic : validate(document.kind, document.path, text))
            if (diagnostic.error)
                return fail(ErrorCode::Parse, diagnostic.message, QStringLiteral("line %1").arg(diagnostic.line));
    if (const Status status = archive(document.path); !status)
        return status;
    const QFileInfo info(document.path);
    const bool ownerOnly = info.exists() && !(info.permissions() & QFile::ReadGroup);
    return writeFile(document.path, text.toUtf8(), ownerOnly);
}

Status DocumentStore::remove(const Document& document) {
    if (const Status status = archive(document.path); !status)
        return status;
    if (!QFile::remove(document.path))
        return fail(ErrorCode::Io, QStringLiteral("Cannot delete"), document.path);
    if (document.path.endsWith(QStringLiteral("/SKILL.md")))
        QDir().rmdir(QFileInfo(document.path).absolutePath()); // Only succeeds when empty.
    return {};
}

Result<QString> DocumentStore::copySkill(const Document& skill, const Product* target, const QString& repository) const {
    const QDir source = QFileInfo(skill.path).absoluteDir();
    const auto destination = create(target, DocumentKind::Skill, source.dirName(), repository);
    if (!destination)
        return std::unexpected(destination.error());
    const QString root = QFileInfo(destination->path).absolutePath();
    QDirIterator it(source.path(), QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString file = it.next();
        const QString copy = root + u'/' + source.relativeFilePath(file);
        if (!QDir().mkpath(QFileInfo(copy).absolutePath()) || !QFile::copy(file, copy))
            return fail(ErrorCode::Io, QStringLiteral("Cannot copy"), file);
    }
    return destination->path;
}

std::vector<DiffLine> diffLines(const QString& before, const QString& after) {
    const QStringList a = before.split(u'\n');
    const QStringList b = after.split(u'\n');
    qsizetype head = 0;
    while (head < a.size() && head < b.size() && a[head] == b[head])
        ++head;
    qsizetype tail = 0;
    while (tail < a.size() - head && tail < b.size() - head && a[a.size() - 1 - tail] == b[b.size() - 1 - tail])
        ++tail;
    const qsizetype n = a.size() - head - tail;
    const qsizetype m = b.size() - head - tail;
    std::vector<DiffLine> result;
    for (qsizetype i = 0; i < head; ++i)
        result.push_back({u' ', a[i]});
    if (n * m > 25'000'000) {
        // Quadratic memory: fall back to a plain replacement for very large rewrites.
        for (qsizetype i = 0; i < n; ++i)
            result.push_back({u'-', a[head + i]});
        for (qsizetype j = 0; j < m; ++j)
            result.push_back({u'+', b[head + j]});
    } else {
        std::vector<int> lcs(static_cast<std::size_t>((n + 1) * (m + 1)), 0);
        const auto at = [&](qsizetype i, qsizetype j) -> int& { return lcs[static_cast<std::size_t>(i * (m + 1) + j)]; };
        for (qsizetype i = n - 1; i >= 0; --i)
            for (qsizetype j = m - 1; j >= 0; --j)
                at(i, j) = a[head + i] == b[head + j] ? at(i + 1, j + 1) + 1 : std::max(at(i + 1, j), at(i, j + 1));
        qsizetype i = 0;
        qsizetype j = 0;
        while (i < n || j < m) {
            if (i < n && j < m && a[head + i] == b[head + j]) {
                result.push_back({u' ', a[head + i]});
                ++i;
                ++j;
            } else if (i < n && (j == m || at(i + 1, j) >= at(i, j + 1))) {
                result.push_back({u'-', a[head + i++]});
            } else {
                result.push_back({u'+', b[head + j++]});
            }
        }
    }
    for (qsizetype i = a.size() - tail; i < a.size(); ++i)
        result.push_back({u' ', a[i]});
    return result;
}

} // namespace aam
