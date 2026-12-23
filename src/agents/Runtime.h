// SPDX-License-Identifier: MIT
/// @file Runtime.h
/// @brief Provides the Node.js or Python interpreter an agent needs without touching the system.
#pragma once

#include "catalog/Catalog.h"
#include "core/Paths.h"
#include "platform/Http.h"
#include "platform/Process.h"
#include "platform/SystemInfo.h"

namespace aam {

/// Locates a suitable interpreter, or provisions a private one below the data directory.
class RuntimeProvider {
public:
    RuntimeProvider(IProcessRunner& runner, IHttpClient& http, Paths paths, SystemInfo system)
        : m_runner(runner), m_http(http), m_paths(std::move(paths)), m_system(std::move(system)) {}

    /// Directory holding `node` and `npm`, at least version @p minimum.
    /// @param allowSystem Accept the Node.js found in PATH.
    [[nodiscard]] Result<QString> node(const QString& minimum, bool allowSystem, const TaskContext& task);

    /// Creates a virtual environment at @p directory with a Python matching @p spec.
    /// The system interpreter is used when it fits, otherwise `uv` provides one.
    [[nodiscard]] Status createVenv(const InstallSpec& spec, const QString& directory, const TaskContext& task);

    /// Extracts the digest of @p fileName from a SHASUMS256.txt document.
    [[nodiscard]] static QString checksumFor(const QString& shasums, const QString& fileName);

private:
    [[nodiscard]] std::optional<QString> systemPython(const InstallSpec& spec);
    [[nodiscard]] Result<QString> uv(const TaskContext& task);

    IProcessRunner& m_runner;
    IHttpClient& m_http;
    Paths m_paths;
    SystemInfo m_system;
};

} // namespace aam
