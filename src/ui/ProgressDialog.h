// SPDX-License-Identifier: MIT
/// @file ProgressDialog.h
/// @brief Pop-up with a progress bar for long operations.
#pragma once

#include "ui/TaskRunner.h"

#include <QDialog>
#include <QElapsedTimer>
#include <QMutex>
#include <QStringList>
#include <QTimer>

class QLabel;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;

namespace aam {

/// Written by the worker thread and polled by the dialog, so that a chatty operation never
/// floods the event loop.
struct ProgressState {
    QMutex mutex;
    QStringList lines;
    int done{0};
    int total{0};
};

class ProgressDialog final : public QDialog {
public:
    ProgressDialog(QWidget* parent, const QString& title, const QString& description);
    [[nodiscard]] TaskContext task() const { return m_task; }
    [[nodiscard]] int percent() const;
    void reject() override; ///< Requests the cancellation; the dialog closes when the work stops.

    /// Shows the pop-up while @p work runs, then calls @p done.
    template <typename Work, typename Done>
    static void run(TaskRunner& runner, QWidget* parent, const QString& title, const QString& description, Work work, Done done) {
        auto* dialog = new ProgressDialog(parent, title, description);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->open();
        runner.run(dialog, std::move(work), [dialog, done = std::move(done)](auto value) mutable {
            dialog->finish();
            done(std::move(value));
        }, dialog->task());
    }

private:
    void poll();
    void finish();

    std::shared_ptr<ProgressState> m_state;
    TaskContext m_task;
    QLabel* m_step;
    QLabel* m_time;
    QProgressBar* m_bar;
    QPlainTextEdit* m_log;
    QPushButton* m_cancel;
    QTimer m_timer;
    QElapsedTimer m_clock;
};

} // namespace aam
