// SPDX-License-Identifier: MIT
/// @file DocumentStore.h
/// @brief Finds, validates and saves the files that configure the agents.
#pragma once

#include "catalog/Catalog.h"
#include "core/Paths.h"

#include <vector>

namespace aam {

enum class DocumentKind { Instructions, Skill, Command, Agent, Settings, Mcp, Hooks, Memory, Library };
[[nodiscard]] QString toString(DocumentKind kind);

/// A file relevant to an agent. It may not exist yet, in which case saving creates it.
struct Document {
    DocumentKind kind{DocumentKind::Instructions};
    QString productId; ///< Empty for the shared library.
    QString scope;     ///< "user", or the repository path.
    QString title;
    QString path;
    bool exists{false};
};

/// A problem found in a document. Line numbers start at 1; 0 means "whole file".
struct Diagnostic {
    int line{0};
    bool error{true};
    QString message;
};

class DocumentStore {
public:
    DocumentStore(const Catalog& catalog, Paths paths) : m_catalog(catalog), m_paths(std::move(paths)) {}

    /// Documents of the user scope and of each repository.
    [[nodiscard]] std::vector<Document> list(const QStringList& repositories) const;

    /// Path of a new skill, command or subagent. The name must be lower-case kebab-case.
    [[nodiscard]] Result<Document> create(const Product* product, DocumentKind kind, const QString& name, const QString& repository) const;
    /// Initial content of a new document.
    [[nodiscard]] static QString skeleton(DocumentKind kind, const QString& name);

    /// Checks @p text against the format implied by the kind and the file extension.
    [[nodiscard]] static std::vector<Diagnostic> validate(DocumentKind kind, const QString& path, const QString& text);

    /// Validates and saves; the previous content is kept in the version history.
    [[nodiscard]] Status save(const Document& document, const QString& text, bool allowErrors = false);
    [[nodiscard]] Status remove(const Document& document);

    /// Saved versions of @p path, most recent first (absolute paths).
    [[nodiscard]] QStringList history(const QString& path) const;

    /// Copies a skill directory to another agent, or to the shared library when @p target is null.
    [[nodiscard]] Result<QString> copySkill(const Document& skill, const Product* target, const QString& repository) const;

private:
    [[nodiscard]] QString historyDir(const QString& path) const;
    [[nodiscard]] Status archive(const QString& path) const;

    const Catalog& m_catalog;
    Paths m_paths;
    static constexpr int kMaxVersions = 30;
};

/// One line of a difference: ' ' unchanged, '-' removed, '+' added.
struct DiffLine {
    QChar tag;
    QString text;
};

/// Line-based difference (longest common subsequence).
[[nodiscard]] std::vector<DiffLine> diffLines(const QString& before, const QString& after);

} // namespace aam
