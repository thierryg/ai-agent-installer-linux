// SPDX-License-Identifier: MIT
/// @file Task.h
/// @brief Cooperative cancellation and progress reporting for long operations.
#pragma once

#include <QString>
#include <atomic>
#include <functional>
#include <memory>

namespace aam {

/// Passed by value into every long operation; copies share the same cancellation flag.
class TaskContext {
public:
    using Reporter = std::function<void(const QString&)>;

    TaskContext() = default;
    using Progress = std::function<void(int done, int total)>;

    explicit TaskContext(Reporter reporter, Progress progress = {})
        : m_reporter(std::move(reporter)), m_progress(std::move(progress)) {}

    /// Publishes the overall advancement. May be called from any thread.
    void advance(int done, int total) const {
        if (m_progress)
            m_progress(done, total);
    }

    /// Same task and cancellation flag, with the progress mapped to [@p from, @p to] percent.
    [[nodiscard]] TaskContext scaled(int from, int to) const {
        TaskContext part = *this;
        part.m_progress = [parent = m_progress, from, to](int done, int total) {
            if (parent && total > 0)
                parent(from + (to - from) * done / total, 100);
        };
        return part;
    }
    void cancel() const { m_cancelled->store(true); }
    [[nodiscard]] bool isCancelled() const { return m_cancelled->load(); }

    /// Publishes one progress line. May be called from any thread.
    void report(const QString& line) const {
        if (m_reporter)
            m_reporter(line);
    }

private:
    Reporter m_reporter;
    Progress m_progress;
    std::shared_ptr<std::atomic_bool> m_cancelled{std::make_shared<std::atomic_bool>(false)};
};

} // namespace aam
