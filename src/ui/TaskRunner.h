// SPDX-License-Identifier: MIT
/// @file TaskRunner.h
/// @brief Runs blocking operations outside the interface thread.
#pragma once

#include "core/Task.h"

#include <QObject>
#include <QPointer>
#include <QThreadPool>
#include <algorithm>
#include <memory>
#include <vector>

namespace aam {

/// The result is delivered in the interface thread, unless its owner was destroyed meanwhile.
class TaskRunner final : public QObject {
    Q_OBJECT
public:
    explicit TaskRunner(QObject* parent = nullptr) : QObject(parent) {}
    /// Cancels the running operations and waits for them.
    ~TaskRunner() override {
        for (const TaskContext& task : m_active)
            task.cancel();
        m_pool.waitForDone();
    }

    /// @param work Called in a worker thread with @p task; it must not touch any widget.
    /// @param done Called in the interface thread with the returned value.
    template <typename Work, typename Done>
    void run(QObject* owner, Work work, Done done, const TaskContext& task = {}) {
        const int id = ++m_lastId;
        m_ids.push_back(id);
        m_active.push_back(task);
        emit busyChanged(true);
        m_pool.start([this, id, task, owner = QPointer<QObject>(owner), work = std::move(work), done = std::move(done)]() mutable {
            using Value = decltype(work(task));
            auto value = std::make_shared<Value>(work(task));
            QMetaObject::invokeMethod(this, [this, id, owner, value, done = std::move(done)]() mutable {
                finish(id);
                if (owner)
                    done(std::move(*value));
            }, Qt::QueuedConnection);
        });
    }
    [[nodiscard]] bool isBusy() const { return !m_active.empty(); }

signals:
    void busyChanged(bool busy);

private:
    void finish(int id) {
        const auto index = std::ranges::find(m_ids, id) - m_ids.begin();
        m_ids.erase(m_ids.begin() + index);
        m_active.erase(m_active.begin() + index);
        emit busyChanged(isBusy());
    }

    QThreadPool m_pool;
    std::vector<int> m_ids;
    std::vector<TaskContext> m_active;
    int m_lastId{0};
};

} // namespace aam
