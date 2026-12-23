// SPDX-License-Identifier: MIT
/// @file SessionReader.h
/// @brief One reader per storage format. The formats are internal to each vendor and may change:
///        a reader skips what it does not understand and never modifies a file.
#pragma once

#include "core/Error.h"
#include "core/Task.h"
#include "sessions/Session.h"

#include <QFileInfo>
#include <memory>

namespace aam {

class ISessionReader {
public:
    virtual ~ISessionReader() = default;
    /// Files that hold sessions below @p root.
    [[nodiscard]] virtual QStringList files(const QString& root) const = 0;
    /// Sessions of one file. An unusable file yields an empty list.
    [[nodiscard]] virtual Result<std::vector<Session>> read(const QString& file, const TaskContext& task) const = 0;
};

/// Factory: reader for a catalog `sessions.format`, or null when the format is unknown.
[[nodiscard]] std::unique_ptr<ISessionReader> makeSessionReader(const QString& format);

} // namespace aam
