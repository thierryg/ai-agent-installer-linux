// SPDX-License-Identifier: MIT
#include "ui/Shell.h"

#include "core/FileUtil.h"

#include <QDir>
#include <QFileDialog>

namespace aam {

Page::Page(Shell& shell, const QString& title, const QString& subtitle) : m_shell(shell) {
    setObjectName(QStringLiteral("page"));
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    outer->addWidget(scroll);
    auto* content = new QWidget;
    content->setObjectName(QStringLiteral("pageBody"));
    m_body = new QVBoxLayout(content);
    m_body->setContentsMargins(26, 22, 26, 26);
    m_body->setSpacing(16);
    auto* heading = new QVBoxLayout;
    heading->setSpacing(3);
    heading->addWidget(makeLabel(title, "pageTitle"));
    if (!subtitle.isEmpty())
        heading->addWidget(makeLabel(subtitle, "muted"));
    m_body->addLayout(heading);
    m_actions = new WrapRow;
    m_body->addLayout(m_actions);
    scroll->setWidget(content);
}

QPushButton* Page::addAction(const QString& text, const QString& iconName, const char* kind, std::function<void()> action) {
    QPushButton* button = makeButton(text, iconName, kind, std::move(action));
    m_actions->addWidget(button);
    return button;
}

void Page::activate(const QString& argument) {
    if (std::exchange(m_stale, false))
        reload();
    if (!argument.isEmpty())
        open(argument);
}

void Page::performStatus(const QString& title, const QString& description, std::function<Status(AppContext&, const TaskContext&)> work, const QString& success, std::function<void()> then) {
    perform(title, description, std::move(work), [this, success, then = std::move(then)](const Status& status) {
        if (!report(m_shell, status, success))
            return;
        if (then)
            then();
    });
}

bool report(Shell& shell, const Status& result, const QString& success) {
    if (!result) {
        showError(shell.window(), result.error());
        return false;
    }
    if (!success.isEmpty())
        shell.toast(success);
    return true;
}

void saveAs(Shell& shell, const QString& suggestedName, const QString& filter, const QByteArray& content) {
    const QString path = QFileDialog::getSaveFileName(shell.window(), T("Save as"), QDir::homePath() + u'/' + suggestedName, filter);
    if (!path.isEmpty())
        report(shell, writeFile(path, content, true), T("File saved"));
}

QString productName(const Catalog& catalog, const QString& id) {
    const Product* product = catalog.product(id);
    return product ? product->name : id;
}

QPixmap productLogo(const Catalog& catalog, const QString& id, int size) {
    const Product* product = catalog.product(id);
    const Provider* provider = product ? catalog.provider(product->providerId) : nullptr;
    return logo(provider ? provider->logo : QString(), size);
}

QString methodName(const QString& method) {
    if (method == u"api_key") return T("API key");
    if (method == u"subscription") return T("Personal subscription");
    if (method == u"team") return T("Team");
    if (method == u"enterprise") return T("Enterprise");
    if (method == u"cloud") return T("Cloud provider");
    return T("Not configured");
}

QString severityName(Severity severity) {
    switch (severity) {
    case Severity::Ok: return T("OK");
    case Severity::Info: return T("Information");
    case Severity::Warning: return T("Warning");
    case Severity::Failure: return T("Failure");
    }
    return {};
}

const std::vector<PageInfo>& pageRegistry() {
    static const std::vector<PageInfo> pages = {
        {"dashboard", "Overview", "Dashboard", "layout-dashboard", createDashboardPage},
        {"environment", "Overview", "Environment", "radar", createEnvironmentPage},
        {"agents", "Agents", "Agents and products", "bot", createAgentsPage},
        {"licenses", "Agents", "Licenses", "key-round", createLicensesPage},
        {"updates", "Agents", "Updates", "refresh-cw", createUpdatesPage},
        {"ide", "Agents", "Code editors", "code-xml", createIdePage},
        {"models", "Agents", "Models", "boxes", createModelsPage},
        {"sessions", "Work", "Sessions", "messages-square", createSessionsPage},
        {"workfiles", "Work", "Working files", "hard-drive", createWorkFilesPage},
        {"editor", "Work", "Skills and files", "file-pen-line", createEditorPage},
        {"repositories", "Work", "Repositories", "folder-git-2", createRepositoriesPage},
        {"hooks", "Work", "Hooks", "webhook", createHooksPage},
        {"mcp", "Work", "MCP servers", "plug", createMcpPage},
        {"sanity", "Maintenance", "Health check", "heart-pulse", createSanityPage},
        {"backup", "Maintenance", "Backup and transfer", "archive", createBackupPage},
        {"enterprise", "Maintenance", "Policy and audit", "shield-check", createEnterprisePage},
        {"settings", "Maintenance", "Settings", "settings", createSettingsPage},
        {"help", "Maintenance", "Help", "circle-question-mark", createHelpPage},
        {"about", "Maintenance", "About", "info", createAboutPage},
    };
    return pages;
}

} // namespace aam
