// SPDX-License-Identifier: MIT
/// @file Http.h
/// @brief Minimal HTTPS client behind an interface.
#pragma once

#include "core/Error.h"
#include "core/Settings.h"
#include "core/Task.h"

#include <QByteArray>
#include <QHash>
#include <QUrl>
#include <functional>

namespace aam {

/// Synchronous HTTP access. Call it from a worker thread.
class IHttpClient {
public:
    virtual ~IHttpClient() = default;

    using Headers = QHash<QByteArray, QByteArray>;

    /// Fetches a small resource in memory.
    /// @param headers Extra request headers. When present, redirections to another origin are
    ///                refused, so that a credential never reaches a third party.
    [[nodiscard]] virtual Result<QByteArray> get(const QUrl& url, const TaskContext& task = {},
                                                 const Headers& headers = {}) = 0;

    /// Streams @p url to @p path; the file only appears once complete.
    /// @param sha256 Expected lower-case digest; empty to skip the verification.
    [[nodiscard]] virtual Status download(const QUrl& url, const QString& path, const QString& sha256,
                                          const TaskContext& task = {}) = 0;
};

/// Qt Network implementation. Refuses anything but HTTPS and never follows a downgrade.
class HttpClient final : public IHttpClient {
public:
    /// @param settings Supplies the proxy, its exceptions and the extra certificate authorities.
    explicit HttpClient(Settings settings) : m_settings(std::move(settings)) {}

    [[nodiscard]] Result<QByteArray> get(const QUrl& url, const TaskContext& task = {},
                                         const Headers& headers = {}) override;
    [[nodiscard]] Status download(const QUrl& url, const QString& path, const QString& sha256,
                                  const TaskContext& task = {}) override;

private:
    using Sink = std::function<bool(const QByteArray&)>;
    [[nodiscard]] Status fetch(const QUrl& url, const Sink& sink, const TaskContext& task,
                               const Headers& headers = {});

    Settings m_settings;
};

/// True when @p host is excluded from the proxy by @p noProxy ("localhost,.corp.example").
[[nodiscard]] bool bypassesProxy(const QString& host, const QString& noProxy);

} // namespace aam
