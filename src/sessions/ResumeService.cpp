// SPDX-License-Identifier: MIT
#include "sessions/ResumeService.h"

#include "core/FileUtil.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QRegularExpression>

namespace aam {
namespace {

QStringList substitute(QStringList arguments, const QString& id) {
    for (QString& argument : arguments)
        argument.replace(QStringLiteral("{id}"), id);
    return arguments;
}

/// Claude Code keeps the rules of the organization in a file. When they forbid remote control, it
/// ignores the option without a visible message: the session would never appear in the browser.
bool remoteControlForbidden(const QString& home) {
    const auto rules = readJsonObjectOrEmpty(home + QStringLiteral("/.claude/policy-limits.json"));
    return rules && !rules->value("restrictions").toObject().value("allow_remote_control").toObject().value("allowed").toBool(true);
}

} // namespace

Result<const Product*> ResumeService::product(const SessionSummary& session) const {
    // The identifier comes from a file: it must not be readable as an option.
    static const QRegularExpression safe(QStringLiteral("\\A[A-Za-z0-9][A-Za-z0-9_-]*\\z"));
    if (!safe.match(session.id).hasMatch())
        return fail(ErrorCode::InvalidArgument, QStringLiteral("Unexpected session identifier"), session.id);
    const Product* product = m_catalog.product(session.productId);
    if (product == nullptr || product->sessions.resumeArgs.isEmpty())
        return fail(ErrorCode::Unsupported, QStringLiteral("This agent cannot resume a session"), session.productId);
    if (!session.parentId.isEmpty())
        return fail(ErrorCode::Unsupported, QStringLiteral("A subagent cannot be resumed alone"), {}, QStringLiteral("Resume its parent session"));
    return product;
}

Result<QStringList> ResumeService::arguments(const SessionSummary& session, bool fork) const {
    const auto agent = product(session);
    if (!agent)
        return std::unexpected(agent.error());
    if (fork && (*agent)->sessions.forkArgs.isEmpty())
        return fail(ErrorCode::Unsupported, QStringLiteral("%1 cannot duplicate a session from the command line").arg((*agent)->name));
    return substitute(fork ? (*agent)->sessions.forkArgs : (*agent)->sessions.resumeArgs, session.id);
}

Result<QStringList> ResumeService::webArguments(const SessionSummary& session) const {
    const auto agent = product(session);
    if (!agent)
        return std::unexpected(agent.error());
    if ((*agent)->sessions.webArgs.isEmpty())
        return fail(ErrorCode::Unsupported, QStringLiteral("%1 offers no documented way to continue a local session in a browser").arg((*agent)->name), {},
                    QStringLiteral("Resume the session in a terminal"));
    if ((*agent)->sessions.format == u"claude" && remoteControlForbidden(m_home))
        return fail(ErrorCode::PolicyViolation, QStringLiteral("Your organization has disabled Remote Control in Claude Code: a session of this computer cannot be opened in the browser"), {},
                    QStringLiteral("Ask an administrator of your Claude organization to enable Remote Control, or resume the session in a terminal"));
    return substitute((*agent)->sessions.webArgs, session.id);
}

Result<QUrl> ResumeService::webUrl(const SessionSummary& session) const {
    const auto agent = product(session); // Also validates the identifier.
    if (!agent)
        return std::unexpected(agent.error());
    return QUrl(substitute({(*agent)->sessions.webUrl}, session.id).first());
}

Result<QString> ResumeService::shellCommand(const SessionSummary& session, bool fork) const {
    const auto args = arguments(session, fork);
    if (!args)
        return std::unexpected(args.error());
    const Command command{m_catalog.product(session.productId)->install.binary, *args};
    return session.directory.isEmpty() ? command.display() : QStringLiteral("cd %1 && %2").arg(shellQuote(session.directory), command.display());
}

Status ResumeService::openTerminal(const SessionSummary& session, const QStringList& agentArguments, const TerminalLauncher& terminal, const QString& desktop) const {
    if (!session.directory.isEmpty() && !QFileInfo(session.directory).isDir())
        return fail(ErrorCode::NotFound, QStringLiteral("The directory of the session no longer exists"), session.directory);
    return openAgent(session.productId, session.directory, agentArguments, terminal, desktop);
}

Status ResumeService::openAgent(const QString& productId, const QString& directory, const QStringList& agentArguments, const TerminalLauncher& terminal, const QString& desktop) const {
    QString ctl = QCoreApplication::applicationDirPath() + "/aamctl";
    if (!QFileInfo(ctl).isExecutable())
        ctl = QStringLiteral("aamctl");
    Command command{ctl, QStringList{"run", productId, "--"} + agentArguments};
    command.workingDirectory = directory;
    const auto wrapped = terminal.wrap(command, m_settings.terminal, desktop);
    return wrapped ? TerminalLauncher::launchDetached(*wrapped) : Status(std::unexpected(wrapped.error()));
}

} // namespace aam
