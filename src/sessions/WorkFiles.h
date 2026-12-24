// SPDX-License-Identifier: MIT
/// @file WorkFiles.h
/// @brief Temporary files that the agents leave behind their sessions: inspection and deletion.
#pragma once

#include "catalog/Catalog.h"
#include "core/Paths.h"
#include "core/Task.h"

#include <vector>

namespace aam {

/// Disk usage of a file or of a directory tree.
struct WorkSize {
    qint64 bytes{0};     ///< Space really occupied on the disk.
    qint64 files{0};
    qint64 modified{0};  ///< Newest file (ms); the date of the directory when it holds none.
    qint64 newestFile{0}; ///< Newest regular file (ms), without the links; 0 when there is none.
};

/// Working folders of one session.
struct WorkSession {
    QString productId;
    QString sessionId;   ///< Empty when no session claims the folder.
    QStringList folders; ///< Absolute paths, deleted as a whole.
    WorkSize size;
    bool inUse{false};   ///< A running session or another program needs these files.
};

/// Direct child of a directory.
struct WorkEntry {
    QString name, path;
    bool directory{false};
    WorkSize size;
};

struct RemovalReport {
    qint64 bytes{0};
    qint64 files{0};
    QStringList failures; ///< Paths that could not be deleted, with the reason.
};

/// Only knows the private temporary directory of Claude Code: `claude-<uid>/s/<number>` and
/// `claude-<uid>/<project>/<session>`. The directory of the project itself is never listed here.
class WorkFiles {
public:
    WorkFiles(const Catalog& catalog, const Paths& paths) : m_catalog(catalog), m_paths(paths) {}

    /// Every session with working folders, the largest first.
    [[nodiscard]] Result<std::vector<WorkSession>> scan(const TaskContext& task) const;
    /// Content of @p directory, which must be inside a working folder; the largest first.
    [[nodiscard]] Result<std::vector<WorkEntry>> list(const QString& directory, const TaskContext& task) const;
    /// Deletes @p paths: working folders, or files and directories inside them. Nothing is deleted
    /// when one of them is outside, or belongs to a session in use at this moment.
    /// Symbolic links are deleted, never followed.
    [[nodiscard]] Result<RemovalReport> remove(const QStringList& paths, const TaskContext& task) const;

private:
    /// Folders with their session and the running ones, without the sizes.
    [[nodiscard]] Result<std::vector<WorkSession>> locate(const TaskContext& task) const;
    [[nodiscard]] QString root() const;

    const Catalog& m_catalog;
    const Paths& m_paths;
};

} // namespace aam
