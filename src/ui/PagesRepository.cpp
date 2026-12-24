// SPDX-License-Identifier: MIT
/// @file PagesRepository.cpp
/// @brief Repositories, hooks and MCP servers.
#include "ui/Shell.h"

#include "core/FileUtil.h"
#include "sessions/SessionIndex.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <QTextBrowser>

namespace aam {
namespace {

/// "My computer" followed by the managed repositories.
void fillScopes(QComboBox* box, const Settings& settings) {
    const QString selected = box->currentData().toString();
    box->clear();
    box->addItem(T("My computer"), QString());
    for (const QString& repository : settings.repositories) box->addItem(QDir(repository).dirName(), repository);
    box->setCurrentIndex(std::max(0, box->findData(selected)));
}

QHBoxLayout* dialogButtons(QDialog& dialog, const QString& action, std::function<void()> accept) {
    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(makeButton(T("Cancel"), {}, nullptr, [&dialog] { dialog.reject(); }));
    auto* button = makeButton(action, {}, "primary", std::move(accept));
    button->setDefault(true);
    buttons->addWidget(button);
    return buttons;
}

class RepositoriesPage final : public Page {
public:
    explicit RepositoriesPage(Shell& shell) : Page(shell, T("Repositories"), T("Analyze a Git repository and prepare it for your agents, item by item.")) {
        auto* row = new WrapRow;
        m_repository = new QComboBox;
        m_repository->setMinimumWidth(280);
        m_repository->setAccessibleName(T("Repository"));
        row->addWidget(m_repository);
        row->addWidget(makeButton(T("Add…"), "plus", nullptr, [this] {
            const QString path = QFileDialog::getExistingDirectory(m_shell.window(), T("Choose a Git repository"), QDir::homePath());
            if (!path.isEmpty()) add({path});
        }));
        row->addWidget(makeButton(T("Suggestions"), "search", nullptr, [this] { suggest(); }));
        row->addWidget(makeButton(T("Remove from the list"), "x", nullptr, [this] {
            Settings settings = m_shell.context()->settings;
            if (settings.repositories.removeAll(m_repository->currentData().toString()) > 0) m_shell.applySettings(settings);
        }));
        body()->addLayout(row);
        m_content = new QVBoxLayout;
        m_content->setSpacing(16);
        body()->addLayout(m_content);
        body()->addStretch();
        connect(m_repository, &QComboBox::activated, this, [this] { scan(); });
    }

protected:
    void reload() override {
        const QString selected = m_repository->currentData().toString();
        m_repository->clear();
        for (const QString& path : m_shell.context()->settings.repositories) m_repository->addItem(path, path);
        m_repository->setCurrentIndex(std::max(0, m_repository->findData(selected)));
        scan();
    }
    void open(const QString& argument) override {
        if (const int index = m_repository->findData(argument); index >= 0) {
            m_repository->setCurrentIndex(index);
            scan();
        }
    }

private:
    void add(const QStringList& paths) {
        load([paths](AppContext& context, const TaskContext& task) {
            std::vector<Result<QString>> roots;
            for (const QString& path : paths) {
                const auto report = context.scanner.scan(path, task);
                roots.push_back(report ? Result<QString>(report->path) : std::unexpected(report.error()));
            }
            return roots;
        }, [this](const std::vector<Result<QString>>& roots) {
            Settings settings = m_shell.context()->settings;
            for (const auto& root : roots) {
                if (!root) showError(m_shell.window(), root.error());
                else if (!settings.repositories.contains(*root)) settings.repositories << *root;
            }
            if (settings.repositories != m_shell.context()->settings.repositories) m_shell.applySettings(settings);
        });
    }

    void suggest() {
        load([](AppContext& context, const TaskContext&) {
            const auto index = SessionIndex::open(context.paths.sessionIndexFile());
            return index ? context.discovery.suggestRepositories(**index) : QStringList();
        }, [this](QStringList paths) {
            for (const QString& known : m_shell.context()->settings.repositories) paths.removeAll(known);
            if (paths.isEmpty()) return m_shell.toast(T("No other repository was found in your sessions."), "info");
            QDialog dialog(m_shell.window());
            dialog.setWindowTitle(T("Suggestions"));
            dialog.resize(560, 420);
            auto* layout = new QVBoxLayout(&dialog);
            layout->setContentsMargins(22, 20, 22, 18);
            layout->addWidget(makeLabel(T("Your agents already worked in these repositories."), "muted"));
            auto* table = new DataTable({T("Repository")}, 0, {});
            table->beginRows();
            for (const QString& path : paths) table->addRow(path, {{path}});
            table->endRows();
            for (int i = 0; i < table->rowCount(); ++i) table->setCheckable(i, false);
            layout->addWidget(table, 1);
            layout->addLayout(dialogButtons(dialog, T("Add"), [&dialog] { dialog.accept(); }));
            if (dialog.exec() != QDialog::Accepted) return;
            QStringList chosen;
            for (const QVariant& id : table->checkedIds()) chosen << id.toString();
            if (!chosen.isEmpty()) add(chosen);
        });
    }

    void scan() {
        const QString path = m_repository->currentData().toString();
        clearLayout(m_content);
        if (path.isEmpty()) {
            auto* card = new Card(T("No repository yet"));
            card->body()->addWidget(makeLabel(T("Add a Git repository to see how ready it is for AI agents, or pick one among those your agents already used."), "muted"));
            m_content->addWidget(card);
            return;
        }
        m_content->addWidget(makeLabel(T("Analyzing…"), "muted"));
        load([path](AppContext& context, const TaskContext& task) { return context.scanner.scan(path, task); },
             [this, path](Result<RepoReport> result) {
                 if (path != m_repository->currentData().toString()) return;
                 clearLayout(m_content);
                 if (!result) {
                     m_content->addWidget(makeLabel(result.error().describe()));
                     return;
                 }
                 m_report = std::move(*result);
                 showReport();
             });
    }

    void showReport() {
        const auto context = m_shell.context();
        const RepoReport& report = *m_report;
        auto* grid = new GridFlow(340);
        auto* facts = new Card(T("Analysis"));
        const auto fact = [&](const QString& name, const QString& value) {
            auto* line = makeLabel(QStringLiteral("%1: %2").arg(name, value.isEmpty() ? QStringLiteral("–") : value));
            facts->body()->addWidget(line);
        };
        QStringList languages, agents;
        for (const auto& [name, share] : report.languages) if (languages.size() < 5) languages << QStringLiteral("%1 %2 %").arg(name).arg(share, 0, 'f', 0);
        for (const QString& id : report.agents) agents << productName(context->catalog, id);
        fact(T("Branch"), report.branch);
        fact(T("Remote"), report.remote);
        fact(T("Languages"), languages.join(", "));
        fact(T("Build"), report.buildSystems.join(", ") + (report.buildCommand.isEmpty() ? QString() : QStringLiteral(" – ") + report.buildCommand));
        fact(T("Tests"), report.testTools.join(", ") + (report.testCommand.isEmpty() ? QString() : QStringLiteral(" – ") + report.testCommand));
        fact(T("Continuous integration"), report.ci.join(", "));
        fact(T("Containers"), report.containers.join(", "));
        fact(T("Configured agents"), agents.join(", "));
        facts->body()->addStretch();
        grid->addWidget(facts);
        auto* ready = new Card(T("Readiness for agents: %1 / 100").arg(report.score()));
        for (const ReadinessItem& item : report.readiness) {
            auto* line = new QHBoxLayout;
            auto* mark = new QLabel;
            mark->setPixmap(icon(item.met ? "circle-check" : "circle-x", Theme::current().state(item.met ? "ok" : "neutral")).pixmap(18, 18));
            mark->setAccessibleName(item.met ? T("Yes") : T("No"));
            line->addWidget(mark, 0, Qt::AlignTop);
            line->addWidget(makeLabel(T(item.title)), 1);
            auto* points = makeLabel(T("%1 pts").arg(item.points), "muted");
            points->setWordWrap(false);
            line->addWidget(points);
            ready->body()->addLayout(line);
        }
        ready->body()->addStretch();
        grid->addWidget(ready);
        m_content->addLayout(grid);

        auto* setup = new Card(T("Setup"));
        setup->body()->addWidget(makeLabel(T("Choose what you want. Nothing is written before you have seen the exact changes."), "muted"));
        auto* agentRow = new WrapRow;
        agentRow->addWidget(new QLabel(T("Agents:")));
        m_agents.clear();
        for (const Product* product : context->catalog.agents()) {
            auto* box = new QCheckBox(product->name);
            const bool present = report.agents.contains(product->id) || context->agents.status(*product).value_or(AgentStatus{}).installed;
            box->setChecked(present);
            m_agents.emplace_back(product->id, box);
            agentRow->addWidget(box);
        }
        setup->body()->addLayout(agentRow);
        m_features.clear();
        QString group;
        GridFlow* features = nullptr;
        for (const SetupFeature& feature : RepoConfigurator::features()) {
            if (feature.group != group) {
                group = feature.group;
                auto* title = makeLabel(T(group), "muted");
                setup->body()->addWidget(title);
                features = new GridFlow(320, GridFlow::Fill::Fixed);
                features->setSpacing(10);
                setup->body()->addLayout(features);
            }
            auto* cell = new QWidget;
            auto* column = new QVBoxLayout(cell);
            column->setContentsMargins(0, 0, 0, 0);
            column->setSpacing(1);
            auto* box = new QCheckBox(T(feature.title));
            const auto met = std::ranges::find(report.readiness, feature.id, &ReadinessItem::featureId);
            box->setChecked(feature.recommended && (met == report.readiness.end() || !met->met));
            column->addWidget(box);
            auto* note = makeLabel(T(feature.description), "muted");
            note->setContentsMargins(26, 0, 0, 0);
            column->addWidget(note);
            m_features.emplace_back(feature.id, box);
            features->addWidget(cell);
        }
        auto* buttons = new WrapRow;
        buttons->addWidget(makeButton(T("Preview the changes"), "search", "primary", [this] { preview(); }));
        buttons->addWidget(makeButton(T("Manage the hooks"), "webhook", nullptr, [this] { m_shell.navigate("hooks", m_report->path); }));
        setup->body()->addLayout(buttons);
        m_content->addWidget(setup);
    }

    void preview() {
        QStringList features, agents;
        for (const auto& [id, box] : m_features) if (box->isChecked()) features << id;
        for (const auto& [id, box] : m_agents) if (box->isChecked()) agents << id;
        const auto plan = m_shell.context()->configurator.plan(*m_report, features, agents);
        if (!plan) return showError(m_shell.window(), plan.error());
        QDialog dialog(m_shell.window());
        dialog.setWindowTitle(T("Preview the changes"));
        dialog.resize(820, 640);
        auto* layout = new QVBoxLayout(&dialog);
        layout->setContentsMargins(22, 20, 22, 18);
        layout->addWidget(makeLabel(T("%1 files and %2 hooks will be written in %3.").arg(plan->files.size()).arg(plan->hooks.size()).arg(m_report->path)));
        QString html;
        const Theme& theme = Theme::current();
        for (const FileChange& change : plan->files) {
            html += QStringLiteral("<h3>%1 <span style=\"color:%3\">%2</span></h3><pre>").arg(change.path.toHtmlEscaped(), change.before.isEmpty() ? T("new file") : T("modified"), theme.muted.name());
            for (const DiffLine& line : diffLines(change.before, change.after)) {
                if (change.before.isEmpty() && line.tag == u'-') continue;
                html += QStringLiteral("<span style=\"color:%1\">%2 %3</span>\n").arg((line.tag == u'+' ? theme.success : line.tag == u'-' ? theme.danger : theme.muted).name(), QString(line.tag), line.text.toHtmlEscaped());
            }
            html += QStringLiteral("</pre>");
        }
        for (const Hook& hook : plan->hooks)
            html += QStringLiteral("<h3>%1 – %2 <span style=\"color:%5\">%3</span></h3><pre>%4</pre>").arg(T("Hook"), productName(m_shell.context()->catalog, hook.productId).toHtmlEscaped(), hook.event.toHtmlEscaped(), hook.command.toHtmlEscaped(), theme.muted.name());
        if (!plan->notes.isEmpty()) html += QStringLiteral("<h3>%1</h3><ul><li>%2</li></ul>").arg(T("Skipped"), plan->notes.join(u'\n').toHtmlEscaped().replace(u'\n', QStringLiteral("</li><li>")));
        auto* view = new QTextBrowser;
        view->setHtml(html);
        layout->addWidget(view, 1);
        const bool empty = plan->files.empty() && plan->hooks.empty();
        layout->addLayout(dialogButtons(dialog, empty ? T("Close") : T("Apply"), [&dialog] { dialog.accept(); }));
        if (dialog.exec() != QDialog::Accepted || empty) return;
        performStatus(T("Configuring the repository"), m_report->path, [plan = *plan, path = m_report->path](AppContext& context, const TaskContext&) {
            const Status status = context.configurator.apply(path, plan);
            context.audit.record("repository.setup", path, status);
            return status;
        }, T("Repository configured. Review the changes with git diff, then commit them."), [this] {
            m_shell.acknowledge();
            m_shell.invalidate();
            scan();
        });
    }

    QComboBox* m_repository;
    QVBoxLayout* m_content;
    std::optional<RepoReport> m_report;
    std::vector<std::pair<QString, QCheckBox*>> m_features, m_agents;
};

class HooksPage final : public Page {
public:
    explicit HooksPage(Shell& shell) : Page(shell, T("Hooks"), T("Commands that run automatically at precise moments: in an agent, or in Git.")) {
        auto* row = new WrapRow;
        m_scope = new QComboBox;
        m_scope->setMinimumWidth(220);
        m_scope->setAccessibleName(T("Scope"));
        row->addWidget(m_scope);
        row->addWidget(makeButton(T("Add…"), "plus", "primary", [this] { edit(nullptr); }));
        row->addWidget(makeButton(T("Edit"), "pencil", nullptr, [this] { if (const Hook* hook = current()) edit(hook); }));
        row->addWidget(makeButton(T("Test"), "play", nullptr, [this] { test(); }));
        row->addWidget(makeButton(T("Delete"), "trash-2", "danger", [this] {
            if (const Hook* hook = current(); hook && confirm(m_shell.window(), T("Delete"), T("Delete this hook?") + QStringLiteral("\n\n") + hook->command, T("Delete"), true))
                apply("hook.remove", *hook, m_shell.context()->hooks.remove(scope(), *hook), T("Hook deleted"));
        }));
        body()->addLayout(row);
        m_deploy = new QFrame;
        m_deploy->setObjectName(QStringLiteral("notice"));
        auto* deploy = new QHBoxLayout(m_deploy);
        deploy->setContentsMargins(16, 10, 10, 10);
        deploy->addWidget(makeLabel(T("The Git hooks of this repository are not active on this computer.")), 1);
        deploy->addWidget(makeButton(T("Activate"), "check", "primary", [this] {
            const auto context = m_shell.context();
            const Status status = context->hooks.deployGitHooks(scope());
            context->audit.record("hook.deploy", scope(), status);
            if (report(m_shell, status, T("Git hooks activated"))) {
                m_shell.acknowledge();
                reload();
            }
        }));
        body()->addWidget(m_deploy);
        auto* card = new Card;
        m_table = new DataTable({T("Active"), T("Agent"), T("Event"), T("Filter"), T("Timeout"), T("Description"), T("Command")}, 6, T("No hook here. Add one, or use the setup of the Repositories page."));
        m_table->setMinimumHeight(340);
        card->body()->addWidget(m_table);
        card->body()->addWidget(makeLabel(T("Uncheck a hook to disable it without losing it."), "muted"));
        body()->addWidget(card, 1);
        auto* transfer = new Card(T("Use the hooks on another computer"));
        transfer->body()->addWidget(makeLabel(T("Repository hooks are stored in the .aam directory: commit it, then activate the hooks on the other computer. You can also use a file. Imported hooks stay disabled until you have reviewed them."), "muted"));
        auto* buttons = new WrapRow;
        buttons->addWidget(makeButton(T("Export to a file"), "download", nullptr, [this] {
            const auto document = m_shell.context()->hooks.exportHooks(scope());
            if (!document) return showError(m_shell.window(), document.error());
            saveAs(m_shell, "hooks.json", "JSON (*.json)", QJsonDocument(*document).toJson());
        }));
        buttons->addWidget(makeButton(T("Import from a file"), "upload", nullptr, [this] {
            const QString path = QFileDialog::getOpenFileName(m_shell.window(), T("Import from a file"), QDir::homePath(), "JSON (*.json)");
            if (path.isEmpty()) return;
            const auto document = readJsonObject(path);
            const auto count = document ? m_shell.context()->hooks.importHooks(scope(), *document) : Result<int>(std::unexpected(document.error()));
            if (!count) return showError(m_shell.window(), count.error());
            m_shell.toast(T("%1 hooks imported, disabled").arg(*count));
            m_shell.acknowledge();
            reload();
        }));
        transfer->body()->addLayout(buttons);
        body()->addWidget(transfer);
        connect(m_scope, &QComboBox::activated, this, [this] { reload(); });
        connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
            if (m_filling || item->column() != 0) return;
            const auto index = item->data(Qt::UserRole + 1).toUInt();
            if (index >= m_hooks.size()) return;
            const Hook hook = m_hooks[index];
            const bool enabled = item->checkState() == Qt::Checked;
            // The table is rebuilt: leave the signal handler first.
            QTimer::singleShot(0, this, [this, hook, enabled] {
                apply(enabled ? "hook.enable" : "hook.disable", hook, m_shell.context()->hooks.setEnabled(scope(), hook, enabled), enabled ? T("Hook enabled") : T("Hook disabled"));
            });
        });
    }

protected:
    void reload() override {
        const auto context = m_shell.context();
        if (m_scope->count() != context->settings.repositories.size() + 1) fillScopes(m_scope, context->settings);
        load([scope = scope()](AppContext& c, const TaskContext&) { return std::pair(c.hooks.list(scope), scope.isEmpty() || c.hooks.gitHooksActive(scope)); },
             [this](std::pair<Result<std::vector<Hook>>, bool> result) {
                 auto& [hooks, active] = result;
                 if (!hooks) return showError(m_shell.window(), hooks.error());
                 m_hooks = std::move(*hooks);
                 m_deploy->setVisible(!active && std::ranges::any_of(m_hooks, [](const Hook& h) { return h.productId == QLatin1String(Hook::kGit); }));
                 const auto ctx = m_shell.context();
                 m_filling = true;
                 m_table->beginRows();
                 for (std::size_t i = 0; i < m_hooks.size(); ++i) {
                     const Hook& hook = m_hooks[i];
                     const bool git = hook.productId == QLatin1String(Hook::kGit);
                     m_table->addRow(static_cast<uint>(i), {{hook.enabled ? T("Yes") : T("No")}, {git ? QStringLiteral("Git") : productName(ctx->catalog, hook.productId), {}, {}, QIcon(productLogo(ctx->catalog, hook.productId, 20))}, {hook.event}, {hook.matcher.isEmpty() ? T("All") : hook.matcher},
                                      {QStringLiteral("%1 s").arg(hook.timeoutSeconds), hook.timeoutSeconds}, {T(hook.description)}, {hook.command.simplified(), {}, {}, {}, hook.command}});
                     m_table->setCheckable(static_cast<int>(i), hook.enabled);
                 }
                 m_table->endRows();
                 m_filling = false;
             });
    }
    void open(const QString& argument) override {
        fillScopes(m_scope, m_shell.context()->settings);
        if (const int index = m_scope->findData(argument); index >= 0) m_scope->setCurrentIndex(index);
        reload();
    }

private:
    [[nodiscard]] QString scope() const { return m_scope->currentData().toString(); }
    [[nodiscard]] const Hook* current() {
        const QVariant id = m_table->currentId();
        if (id.isValid() && id.toUInt() < m_hooks.size()) return &m_hooks[id.toUInt()];
        m_shell.toast(T("Select a row first"), "info");
        return nullptr;
    }
    void apply(const QString& action, const Hook& hook, const Status& status, const QString& success) {
        m_shell.context()->audit.record(action, hook.productId + u'/' + hook.event, status, hook.command);
        if (report(m_shell, status, success)) m_shell.acknowledge();
        reload();
    }

    void edit(const Hook* original) {
        const auto context = m_shell.context();
        const std::optional<Hook> before = original ? std::optional(*original) : std::nullopt;
        QDialog dialog(m_shell.window());
        dialog.setWindowTitle(before ? T("Edit") : T("New hook"));
        dialog.setMinimumWidth(560);
        auto* layout = new QVBoxLayout(&dialog);
        layout->setContentsMargins(22, 20, 22, 18);
        auto* form = new QFormLayout;
        auto* product = new QComboBox;
        if (!scope().isEmpty()) product->addItem(QStringLiteral("Git"), QLatin1String(Hook::kGit));
        for (const Product* agent : context->catalog.agents())
            if (!agent->hooks.events.isEmpty() && !(scope().isEmpty() ? agent->hooks.userFile : agent->hooks.projectFile).isEmpty())
                product->addItem(QIcon(productLogo(context->catalog, agent->id, 18)), agent->name, agent->id);
        auto* event = new QComboBox;
        const auto fillEvents = [&] {
            event->clear();
            const Product* agent = context->catalog.product(product->currentData().toString());
            event->addItems(agent ? agent->hooks.events : HookManager::gitEvents());
        };
        connect(product, &QComboBox::currentIndexChanged, &dialog, fillEvents);
        auto* matcher = new QLineEdit;
        matcher->setPlaceholderText(T("Every tool, or a filter such as Bash or Edit|Write"));
        auto* command = new QPlainTextEdit;
        command->setPlaceholderText(T("Shell command. The event is given as JSON on standard input."));
        auto* timeout = new QSpinBox;
        timeout->setRange(1, 3600);
        timeout->setSuffix(QStringLiteral(" s"));
        timeout->setValue(60);
        auto* description = new QLineEdit;
        if (before) {
            product->setCurrentIndex(product->findData(before->productId));
            fillEvents();
            event->setCurrentText(before->event);
            matcher->setText(before->matcher);
            command->setPlainText(before->command);
            timeout->setValue(before->timeoutSeconds);
            description->setText(before->description);
        } else {
            fillEvents();
        }
        form->addRow(T("Agent"), product);
        form->addRow(T("Event"), event);
        form->addRow(T("Filter"), matcher);
        form->addRow(T("Command"), command);
        form->addRow(T("Timeout"), timeout);
        form->addRow(T("Description"), description);
        layout->addLayout(form);
        layout->addWidget(makeLabel(T("A hook runs with your rights. Only add commands you understand."), "muted"));
        layout->addLayout(dialogButtons(dialog, T("Save"), [&] {
            const Hook hook{product->currentData().toString(), event->currentText(), matcher->text().trimmed(), command->toPlainText().trimmed(), timeout->value(), before ? before->enabled : true, description->text().trimmed()};
            const Status status = before ? context->hooks.replace(scope(), *before, hook) : context->hooks.add(scope(), hook);
            context->audit.record(before ? "hook.edit" : "hook.add", hook.productId + u'/' + hook.event, status, hook.command);
            if (!status) return showError(&dialog, status.error());
            dialog.accept();
        }));
        if (dialog.exec() == QDialog::Accepted) {
            m_shell.toast(T("Hook saved"));
            m_shell.acknowledge();
            reload();
        }
    }

    void test() {
        const Hook* hook = current();
        if (!hook || !confirm(m_shell.window(), T("Test"), T("Run this command now, with a sample event?") + QStringLiteral("\n\n") + hook->command, T("Run"))) return;
        perform(T("Testing the hook"), {}, [hook = *hook, scope = scope()](AppContext& context, const TaskContext& task) { return context.hooks.test(scope, hook, task); },
                [this](const Result<ProcessOutput>& output) {
                    if (!output) return showError(m_shell.window(), output.error());
                    QDialog dialog(m_shell.window());
                    dialog.setWindowTitle(T("Test result"));
                    dialog.resize(560, 360);
                    auto* layout = new QVBoxLayout(&dialog);
                    layout->setContentsMargins(22, 20, 22, 18);
                    layout->addWidget(makeBadge(T("Exit code: %1").arg(output->exitCode), output->exitCode == 0 ? "ok" : "warning"));
                    auto* text = new QPlainTextEdit(output->standardOutput + output->standardError);
                    text->setReadOnly(true);
                    layout->addWidget(text, 1);
                    layout->addWidget(makeButton(T("Close"), {}, nullptr, [&dialog] { dialog.accept(); }), 0, Qt::AlignRight);
                    dialog.exec();
                });
    }

    QComboBox* m_scope;
    QFrame* m_deploy;
    DataTable* m_table;
    std::vector<Hook> m_hooks;
    bool m_filling{false};
};

struct McpRow {
    QString productId;
    McpServer server;
};

class McpPage final : public Page {
public:
    explicit McpPage(Shell& shell) : Page(shell, T("MCP servers"), T("Tools and data sources offered to your agents through the Model Context Protocol.")) {
        auto* row = new WrapRow;
        m_scope = new QComboBox;
        m_scope->setMinimumWidth(220);
        row->addWidget(m_scope);
        row->addWidget(makeButton(T("Add…"), "plus", "primary", [this] { edit(nullptr); }));
        row->addWidget(makeButton(T("Edit"), "pencil", nullptr, [this] { if (const McpRow* r = current()) edit(r); }));
        row->addWidget(makeButton(T("Delete"), "trash-2", "danger", [this] {
            const McpRow* r = current();
            if (!r || !confirm(m_shell.window(), T("Delete"), T("Delete the server %1?").arg(r->server.name), T("Delete"), true)) return;
            const auto context = m_shell.context();
            const Status status = context->mcp.remove(*context->catalog.product(r->productId), m_scope->currentData().toString(), r->server.name);
            context->audit.record("mcp.remove", r->server.name, status);
            if (report(m_shell, status, T("Server deleted"))) {
                m_shell.acknowledge();
                reload();
            }
        }));
        body()->addLayout(row);
        auto* card = new Card;
        m_table = new DataTable({T("Name"), T("Agent"), T("Type"), T("Command or address")}, 3, T("No MCP server here."));
        m_table->setMinimumHeight(360);
        card->body()->addWidget(m_table);
        m_warnings = makeLabel({}, "muted");
        card->body()->addWidget(m_warnings);
        body()->addWidget(card, 1);
        QStringList manual;
        for (const Product* product : m_shell.context()->catalog.agents()) if (!McpManager::supports(*product)) manual << product->name;
        if (!manual.isEmpty()) body()->addWidget(makeLabel(T("These agents use another file format; edit their configuration in \"Skills and files\": %1.").arg(manual.join(", ")), "muted"));
        connect(m_scope, &QComboBox::activated, this, [this] { reload(); });
    }

protected:
    void reload() override {
        const auto context = m_shell.context();
        if (m_scope->count() != context->settings.repositories.size() + 1) fillScopes(m_scope, context->settings);
        m_rows.clear();
        QStringList warnings;
        m_table->beginRows();
        for (const Product* product : context->catalog.agents()) {
            if (!McpManager::supports(*product)) continue;
            const auto servers = context->mcp.list(*product, m_scope->currentData().toString());
            if (!servers) {
                if (servers.error().code != ErrorCode::Unsupported) warnings << product->name + ": " + servers.error().message;
                continue;
            }
            for (const McpServer& server : *servers) {
                m_table->addRow(static_cast<uint>(m_rows.size()), {{server.name}, {product->name, {}, {}, QIcon(productLogo(context->catalog, product->id, 20))}, {server.isRemote() ? T("Remote") : T("Local")}, {server.summary()}});
                m_rows.push_back({product->id, server});
            }
        }
        m_table->endRows();
        m_warnings->setText(warnings.join(u'\n'));
        m_warnings->setVisible(!warnings.isEmpty());
    }

private:
    [[nodiscard]] const McpRow* current() {
        const QVariant id = m_table->currentId();
        if (id.isValid() && id.toUInt() < m_rows.size()) return &m_rows[id.toUInt()];
        m_shell.toast(T("Select a row first"), "info");
        return nullptr;
    }

    void edit(const McpRow* original) {
        const auto context = m_shell.context();
        const std::optional<McpRow> before = original ? std::optional(*original) : std::nullopt;
        QDialog dialog(m_shell.window());
        dialog.setWindowTitle(before ? T("Edit") : T("New MCP server"));
        dialog.setMinimumWidth(540);
        auto* layout = new QVBoxLayout(&dialog);
        layout->setContentsMargins(22, 20, 22, 18);
        auto* form = new QFormLayout;
        auto* product = new QComboBox;
        for (const Product* agent : context->catalog.agents()) if (McpManager::supports(*agent)) product->addItem(QIcon(productLogo(context->catalog, agent->id, 18)), agent->name, agent->id);
        auto* name = new QLineEdit;
        auto* definition = new QPlainTextEdit(QStringLiteral("{\n    \"command\": \"npx\",\n    \"args\": [\"-y\", \"package-name\"]\n}"));
        definition->setStyleSheet(QStringLiteral("font-family: monospace;"));
        if (before) {
            product->setCurrentIndex(product->findData(before->productId));
            product->setEnabled(false);
            name->setText(before->server.name);
            name->setEnabled(false);
            definition->setPlainText(QString::fromUtf8(QJsonDocument(before->server.definition).toJson()));
        }
        form->addRow(T("Agent"), product);
        form->addRow(T("Name"), name);
        form->addRow(T("Definition (JSON)"), definition);
        layout->addLayout(form);
        layout->addWidget(makeLabel(T("Local server: \"command\" and \"args\". Remote server: \"url\" with HTTPS. Refer to secrets through environment variables instead of writing them here."), "muted"));
        layout->addLayout(dialogButtons(dialog, T("Save"), [&] {
            QJsonParseError error;
            const QJsonDocument document = QJsonDocument::fromJson(definition->toPlainText().toUtf8(), &error);
            if (!document.isObject()) return showError(&dialog, {ErrorCode::Parse, QStringLiteral("Not a valid JSON value"), error.errorString(), {}});
            const Status status = context->mcp.put(*context->catalog.product(product->currentData().toString()), m_scope->currentData().toString(), {name->text().trimmed(), document.object()});
            context->audit.record("mcp.put", name->text().trimmed(), status);
            if (!status) return showError(&dialog, status.error());
            dialog.accept();
        }));
        if (dialog.exec() == QDialog::Accepted) {
            m_shell.toast(T("Server saved. Restart the agent to use it."));
            m_shell.acknowledge();
            reload();
        }
    }

    QComboBox* m_scope;
    DataTable* m_table;
    QLabel* m_warnings;
    std::vector<McpRow> m_rows;
};

} // namespace

Page* createRepositoriesPage(Shell& shell) { return new RepositoriesPage(shell); }
Page* createHooksPage(Shell& shell) { return new HooksPage(shell); }
Page* createMcpPage(Shell& shell) { return new McpPage(shell); }

} // namespace aam
