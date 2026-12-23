// SPDX-License-Identifier: MIT
#include "ui/ProgressDialog.h"

#include "core/Redactor.h"
#include "ui/Widgets.h"

#include <QPlainTextEdit>
#include <QProgressBar>

namespace aam {

ProgressDialog::ProgressDialog(QWidget* parent, const QString& title, const QString& description)
    : QDialog(parent), m_state(std::make_shared<ProgressState>()),
      m_task([state = m_state](const QString& line) {
                 const QMutexLocker lock(&state->mutex);
                 state->lines << line;
             },
             [state = m_state](int done, int total) {
                 const QMutexLocker lock(&state->mutex);
                 state->done = done;
                 state->total = total;
             }) {
    setWindowTitle(title);
    setWindowModality(Qt::WindowModal);
    setMinimumWidth(460);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(26, 24, 26, 20);
    layout->setSpacing(12);
    layout->addWidget(makeLabel(title, "sectionTitle"));
    if (!description.isEmpty())
        layout->addWidget(makeLabel(description, "muted"));
    m_bar = new QProgressBar;
    m_bar->setTextVisible(false);
    m_bar->setRange(0, 0);
    m_bar->setAccessibleName(title);
    layout->addWidget(m_bar);
    auto* status = new QHBoxLayout;
    m_step = makeLabel(T("Starting…"), "muted");
    m_step->setWordWrap(false);
    m_step->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_time = makeLabel({}, "muted");
    m_time->setWordWrap(false);
    status->addWidget(m_step, 1);
    status->addWidget(m_time);
    layout->addLayout(status);
    m_log = new QPlainTextEdit;
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(2000);
    m_log->setMinimumHeight(180);
    m_log->hide();
    layout->addWidget(m_log);
    auto* buttons = new QHBoxLayout;
    auto* details = makeButton(T("Show details"), {}, "quiet", {});
    connect(details, &QPushButton::clicked, this, [this, details] {
        m_log->setVisible(m_log->isHidden());
        details->setText(m_log->isHidden() ? T("Show details") : T("Hide details"));
        adjustSize();
    });
    m_cancel = makeButton(T("Cancel"), {}, nullptr, [this] { reject(); });
    buttons->addWidget(details);
    buttons->addStretch();
    buttons->addWidget(m_cancel);
    layout->addLayout(buttons);
    m_clock.start();
    connect(&m_timer, &QTimer::timeout, this, [this] { poll(); });
    m_timer.start(80);
}

int ProgressDialog::percent() const { return m_bar->maximum() == 0 ? 0 : m_bar->value(); }

void ProgressDialog::poll() {
    QStringList lines;
    int done = 0, total = 0;
    {
        const QMutexLocker lock(&m_state->mutex);
        lines.swap(m_state->lines);
        done = m_state->done;
        total = m_state->total;
    }
    if (total > 0) {
        m_bar->setRange(0, 100);
        m_bar->setValue(std::max(m_bar->value(), 100 * done / total)); // Never moves backwards.
    }
    const QString seconds = formatDuration(m_clock.elapsed());
    m_time->setText(total > 0 ? QStringLiteral("%1 %  ·  %2").arg(m_bar->value()).arg(seconds) : seconds);
    if (!lines.isEmpty() && !m_task.isCancelled())
        m_step->setText(redactSecrets(lines.last().trimmed().left(200)));
    if (!lines.isEmpty())
        m_log->appendPlainText(redactSecrets(lines.join(u'\n')));
}

void ProgressDialog::reject() {
    m_task.cancel();
    m_cancel->setEnabled(false);
    m_step->setText(T("Cancelling…"));
}

void ProgressDialog::finish() {
    m_timer.stop();
    accept();
}

} // namespace aam
