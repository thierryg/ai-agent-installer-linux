// SPDX-License-Identifier: MIT
/// @file PagesSystem.cpp
/// @brief Health check, backup, policy, settings, help and about pages.
#include "ui/Shell.h"

#include "platform/Browser.h"
#include "core/FileUtil.h"
#include "platform/Autostart.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTextBrowser>
#include <QTextTable>
#include <QUrl>

namespace aam {
namespace {

class SanityPage final : public Page {
public:
    explicit SanityPage(Shell& shell) : Page(shell, T("Health check"), T("Verify the system, each installed agent and each repository.")) {
        addAction(T("Run the checks"), "play", "primary", [this] { run(); });
        addAction(T("Export the report"), "download", nullptr, [this] { saveAs(m_shell, "ai-health-check.csv", "CSV (*.csv)", m_table->toCsv().toUtf8()); });
        m_problems = new QCheckBox(T("Only show problems"));
        body()->addWidget(m_problems);
        m_summary = new WrapRow;
        body()->addLayout(m_summary);
        auto* card = new Card;
        m_table = new DataTable({T("Status"), T("Subject"), T("Check"), T("Result"), T("Advice")}, 3, T("Click \"Run the checks\"."));
        m_table->setMinimumHeight(460);
        card->body()->addWidget(m_table);
        body()->addWidget(card, 1);
        connect(m_problems, &QCheckBox::toggled, this, [this] { fill(); });
    }

protected:
    void open(const QString& argument) override { if (argument == u"run") run(); }

private:
    void run() {
        perform(T("Checking"), T("Nothing is modified."), [](AppContext& context, const TaskContext& task) {
            std::vector<CheckResult> results = context.sanity.checkSystem(context.secrets);
            const auto append = [&results](std::vector<CheckResult> more) { std::ranges::move(more, std::back_inserter(results)); };
            const auto products = context.catalog.detectable();
            const int total = static_cast<int>(products.size() + static_cast<std::size_t>(context.settings.repositories.size()));
            int done = 0;
            for (const Product* product : products) {
                if (task.isCancelled()) return results;
                task.report(product->name);
                task.advance(++done, total);
                if (const auto status = context.agents.status(*product); !status || status->installed) append(context.sanity.checkAgent(*product));
            }
            for (const QString& repository : context.settings.repositories) {
                if (task.isCancelled()) return results;
                task.report(repository);
                task.advance(++done, total);
                append(context.sanity.checkRepository(repository, context.catalog));
            }
            return results;
        }, [this](std::vector<CheckResult> results) {
            m_results = std::move(results);
            fill();
        });
    }

    void fill() {
        clearLayout(m_summary);
        for (const Severity severity : {Severity::Failure, Severity::Warning, Severity::Info, Severity::Ok})
            if (const auto count = std::ranges::count(m_results, severity, &CheckResult::severity); count > 0)
                m_summary->addWidget(makeBadge(QStringLiteral("%1: %2").arg(severityName(severity)).arg(count), toString(severity)));
        m_table->beginRows();
        for (const CheckResult& result : m_results)
            if (!m_problems->isChecked() || result.severity == Severity::Warning || result.severity == Severity::Failure)
                m_table->addRow({}, {{severityName(result.severity), {}, toString(result.severity)}, {result.subject}, {T(result.check)}, {T(result.message)}, {T(result.hint)}});
        m_table->endRows();
    }

    std::vector<CheckResult> m_results;
    QCheckBox* m_problems;
    WrapRow* m_summary;
    DataTable* m_table;
};

class BackupPage final : public Page {
public:
    explicit BackupPage(Shell& shell) : Page(shell, T("Backup and transfer"), T("Move your instructions, skills, settings and sessions to another computer.")) {
        auto* grid = new GridFlow(400);
        auto* out = new Card(T("Export"));
        const auto option = [&](const QString& title, const QString& text, bool checked) {
            auto* box = new QCheckBox(title);
            box->setChecked(checked);
            out->body()->addWidget(box);
            auto* note = makeLabel(text, "muted");
            note->setContentsMargins(26, 0, 0, 0);
            out->body()->addWidget(note);
            return box;
        };
        m_instructions = option(T("Instructions and skills"), T("CLAUDE.md, AGENTS.md, skills, commands, subagents and the shared library."), true);
        m_settings = option(T("Settings and MCP servers"), T("Credentials are removed."), true);
        m_memories = option(T("Memories"), T("What the agents remember about you and your projects."), true);
        m_hooks = option(T("Hooks"), T("Imported disabled on the other computer."), true);
        m_sessions = option(T("Sessions"), T("Complete conversations. Large, and they may contain confidential source code."), false);
        if (!m_shell.context()->policy.checkSessionExport()) {
            m_sessions->setEnabled(false);
            m_sessions->setToolTip(T("Forbidden by the policy of your organization."));
        }
        auto* form = new QFormLayout;
        m_format = new QComboBox;
        m_format->addItem(QStringLiteral("ZIP (.zip)"), "zip");
        m_format->addItem(QStringLiteral("TAR + gzip (.tar.gz)"), "tar.gz");
        form->addRow(T("Format"), m_format);
        connect(m_format, &QComboBox::currentIndexChanged, this, [this] {
            const bool zip = m_format->currentData() == "zip";
            for (QLineEdit* edit : {m_password, m_repeat}) {
                edit->setEnabled(zip);
                edit->clear();
            }
            m_password->setPlaceholderText(zip ? T("Optional, encrypts the archive (AES-256)") : T("Only the ZIP format can be encrypted"));
        });
        m_password = new QLineEdit;
        m_password->setEchoMode(QLineEdit::Password);
        m_password->setPlaceholderText(T("Optional, encrypts the archive (AES-256)"));
        m_repeat = new QLineEdit;
        m_repeat->setEchoMode(QLineEdit::Password);
        form->addRow(T("Password"), m_password);
        form->addRow(T("Repeat"), m_repeat);
        out->body()->addLayout(form);
        auto* exportRow = new QHBoxLayout;
        exportRow->addWidget(makeButton(T("Export…"), "download", "primary", [this] { exportArchive(); }));
        exportRow->addStretch();
        out->body()->addLayout(exportRow);
        out->body()->addStretch();
        grid->addWidget(out);

        auto* in = new Card(T("Import"));
        in->body()->addWidget(makeLabel(T("The archive is verified, then you see every file before anything is written. Paths are adapted to this computer."), "muted"));
        auto* importForm = new QFormLayout;
        m_importPassword = new QLineEdit;
        m_importPassword->setEchoMode(QLineEdit::Password);
        m_importPassword->setPlaceholderText(T("Only if the archive is encrypted"));
        importForm->addRow(T("Password"), m_importPassword);
        in->body()->addLayout(importForm);
        in->body()->addWidget(makeLabel(T("Moved directories (optional), one per line: old path = new path"), "muted"));
        m_map = new QPlainTextEdit;
        m_map->setMaximumHeight(80);
        m_map->setPlaceholderText(QStringLiteral("/home/old/work = /srv/projects"));
        in->body()->addWidget(m_map);
        auto* importRow = new QHBoxLayout;
        importRow->addWidget(makeButton(T("Choose an archive…"), "upload", nullptr, [this] { importArchive(); }));
        importRow->addStretch();
        in->body()->addLayout(importRow);
        in->body()->addWidget(makeLabel(T("API keys are never exported: enter them again on the new computer, in \"Licenses\"."), "muted"));
        in->body()->addStretch();
        grid->addWidget(in);
        body()->addLayout(grid);
        body()->addStretch();
    }

private:
    void exportArchive() {
        if (m_password->text() != m_repeat->text()) return m_shell.toast(T("The passwords are different"), "failure");
        const QString extension = m_format->currentData().toString();
        QString path = QFileDialog::getSaveFileName(m_shell.window(), T("Export…"), QDir::homePath() + u'/' + BackupManager::fileName(extension, QSysInfo::machineHostName(), QDateTime::currentDateTime()), "*." + extension);
        if (path.isEmpty()) return;
        if (!path.endsWith(u'.' + extension, Qt::CaseInsensitive)) path += u'.' + extension;
        BackupOptions options{m_instructions->isChecked(), m_settings->isChecked(), m_memories->isChecked(), m_hooks->isChecked(), m_sessions->isChecked(), {}, m_password->text()};
        perform(T("Exporting"), path, [options, path](AppContext& context, const TaskContext& task) {
            const auto manifest = context.backup.exportTo(path, options, context.installedAgents(), task);
            context.audit.record("backup.export", path, manifest ? Status{} : Status(std::unexpected(manifest.error())), options.sessions ? QStringLiteral("sessions included") : QString());
            return manifest;
        }, [this](const Result<BackupManifest>& manifest) {
            m_password->clear();
            m_repeat->clear();
            if (!manifest) return showError(m_shell.window(), manifest.error());
            m_shell.toast(T("%1 files exported").arg(manifest->fileCount));
        });
    }

    void importArchive() {
        const QString path = QFileDialog::getOpenFileName(m_shell.window(), T("Choose an archive…"), QDir::homePath(), "ZIP, TAR (*.zip *.tar.gz *.tgz)");
        if (path.isEmpty()) return;
        QHash<QString, QString> map;
        for (const QString& line : m_map->toPlainText().split(u'\n', Qt::SkipEmptyParts))
            if (const qsizetype equal = line.indexOf(u'='); equal > 0) map.insert(line.left(equal).trimmed(), line.mid(equal + 1).trimmed());
        perform(T("Verifying the archive"), path, [path, map, password = m_importPassword->text()](AppContext& context, const TaskContext& task) { return context.backup.preview(path, password, map, task); },
                [this, path](Result<ImportPreview> preview) {
                    if (!preview) return showError(m_shell.window(), preview.error());
                    showPreview(path, std::make_shared<ImportPreview>(std::move(*preview)));
                });
    }

    void showPreview(const QString& path, const std::shared_ptr<ImportPreview>& preview) {
        QDialog dialog(m_shell.window());
        dialog.setWindowTitle(T("Import"));
        dialog.resize(760, 580);
        auto* layout = new QVBoxLayout(&dialog);
        layout->setContentsMargins(22, 20, 22, 18);
        layout->addWidget(makeLabel(T("Archive created on %1").arg(formatTime(preview->manifest.createdAt)), "muted"));
        auto* table = new DataTable({T("Status"), T("Destination")}, 1, T("The archive holds no file."));
        table->beginRows();
        for (const ImportItem& item : preview->items)
            table->addRow({}, {item.state == ImportItem::State::New ? Cell{T("New"), {}, "ok"} : item.state == ImportItem::State::Identical ? Cell{T("Identical")} : Cell{T("Different"), {}, "warning"}, {item.target}});
        table->endRows();
        layout->addWidget(table, 1);
        for (const QString& warning : preview->warnings) layout->addWidget(makeLabel(warning, "muted"));
        auto* overwrite = new QCheckBox(T("Replace the different files (a copy of the current ones is kept next to them)"));
        layout->addWidget(overwrite);
        auto* buttons = new QHBoxLayout;
        buttons->addStretch();
        buttons->addWidget(makeButton(T("Cancel"), {}, nullptr, [&] { dialog.reject(); }));
        buttons->addWidget(makeButton(T("Import"), "upload", "primary", [&] { dialog.accept(); }));
        layout->addLayout(buttons);
        if (dialog.exec() != QDialog::Accepted) return;
        perform(T("Importing"), path, [preview, path, policy = overwrite->isChecked() ? ConflictPolicy::Overwrite : ConflictPolicy::Keep](AppContext& context, const TaskContext& task) {
            const auto result = context.backup.import(*preview, policy, task);
            context.audit.record("backup.import", path, result ? Status{} : Status(std::unexpected(result.error())));
            return result;
        }, [this](const Result<ImportReport>& result) {
            m_importPassword->clear();
            if (!result) return showError(m_shell.window(), result.error());
            m_shell.toast(T("%1 files imported, %2 kept, %3 hooks to review").arg(result->written).arg(result->kept).arg(result->hooks));
            m_shell.acknowledge();
            m_shell.invalidate();
        });
    }

    QCheckBox *m_instructions, *m_settings, *m_memories, *m_hooks, *m_sessions;
    QLineEdit *m_password, *m_repeat, *m_importPassword;
    QPlainTextEdit* m_map;
    QComboBox* m_format;
};

class EnterprisePage final : public Page {
public:
    explicit EnterprisePage(Shell& shell) : Page(shell, T("Policy and audit"), T("Rules imposed by the organization, and journal of the operations made here.")) {
        const auto context = m_shell.context();
        auto* rules = new Card(T("Rules in force"));
        const Policy& policy = context->policy;
        const auto rule = [&](const QString& name, const QString& value) { rules->body()->addWidget(makeLabel(QStringLiteral("%1: %2").arg(name, value))); };
        const auto list = [](const QStringList& values, const QString& none) { return values.isEmpty() ? none : values.join(", "); };
        rule(T("Allowed vendors"), list(policy.allowedProviders, T("all")));
        rule(T("Blocked products"), list(policy.blockedProducts, T("none")));
        rule(T("Allowed installation modes"), list(policy.allowedInstallModes, T("all")));
        rule(T("Allowed license modes"), list(policy.allowedAuthMethods, T("all")));
        rule(T("Allowed MCP servers"), list(policy.allowedMcpServers, T("all")));
        rule(T("Blocked MCP servers"), list(policy.blockedMcpServers, T("none")));
        QStringList versions;
        for (auto it = policy.minimumVersions.cbegin(); it != policy.minimumVersions.cend(); ++it) versions << it.key() + u' ' + it.value();
        rule(T("Minimum versions"), list(versions, T("none")));
        rule(T("Sandbox required"), policy.requireSandbox ? T("Yes") : T("No"));
        rule(T("Session export allowed"), policy.allowSessionExport ? T("Yes") : T("No"));
        rules->body()->addWidget(makeLabel(T("The organization file is %1 (%2). It applies to every user and cannot be relaxed here; your own file can only add restrictions.").arg(QLatin1String(Policy::kSystemFile), QFileInfo::exists(QLatin1String(Policy::kSystemFile)) ? T("present") : T("absent")), "muted"));
        auto* row = new WrapRow;
        row->addWidget(makeButton(T("Edit my restrictions"), "pencil", nullptr, [this] { edit(); }));
        row->addWidget(makeButton(T("Export the rules"), "download", nullptr, [this] { saveAs(m_shell, "policy.json", "JSON (*.json)", QJsonDocument(m_shell.context()->policy.toJson()).toJson()); }));
        rules->body()->addLayout(row);
        body()->addWidget(rules);
        auto* network = new Card(T("Network"));
        network->body()->addWidget(makeLabel(T("Proxy: %1").arg(context->settings.httpProxy.isEmpty() ? T("none") : context->settings.httpProxy)));
        network->body()->addWidget(makeLabel(T("Certificate authorities: %1").arg(context->settings.caBundle.isEmpty() ? T("system") : context->settings.caBundle)));
        auto* change = new QHBoxLayout;
        change->addWidget(makeButton(T("Change in the settings"), "settings", nullptr, [this] { m_shell.navigate("settings"); }));
        change->addStretch();
        network->body()->addLayout(change);
        body()->addWidget(network);
        auto* journal = new Card(T("Audit journal"));
        m_chain = new WrapRow;
        journal->body()->addLayout(m_chain);
        m_table = new DataTable({T("Time"), T("Action"), T("Target"), T("Result"), T("Details")}, 4, T("No operation was recorded yet."));
        m_table->setMinimumHeight(360);
        journal->body()->addWidget(m_table);
        auto* buttons = new QHBoxLayout;
        buttons->addWidget(makeButton(T("Export the journal"), "download", nullptr, [this] {
            const QString path = QFileDialog::getSaveFileName(m_shell.window(), T("Export the journal"), QDir::homePath() + "/ai-audit.csv", "CSV (*.csv)");
            if (!path.isEmpty()) report(m_shell, m_shell.context()->audit.exportCsv(path), T("File saved"));
        }));
        buttons->addStretch();
        journal->body()->addLayout(buttons);
        body()->addWidget(journal, 1);
    }

protected:
    void reload() override {
        load([](AppContext& context, const TaskContext&) { return std::pair(context.audit.entries(), context.audit.verify()); },
             [this](const std::pair<Result<std::vector<AuditEntry>>, Result<int>>& result) {
                 const auto& [entries, intact] = result;
                 clearLayout(m_chain);
                 if (!entries || !intact) m_chain->addWidget(makeBadge(T("Unreadable journal"), "failure"));
                 else if (*intact < 0) m_chain->addWidget(makeBadge(T("Integrity verified"), "ok"));
                 else m_chain->addWidget(makeBadge(T("Modified after entry %1").arg(*intact), "failure"));
                 m_table->beginRows();
                 if (entries)
                     for (auto it = entries->rbegin(); it != entries->rend(); ++it)
                         m_table->addRow({}, {{formatTime(it->timestamp), QDateTime::fromString(it->timestamp, Qt::ISODate).toMSecsSinceEpoch()}, {it->action}, {it->target}, {it->outcome, {}, it->outcome == u"success" ? "ok" : "warning"}, {it->detail}});
                 m_table->endRows();
             });
    }

private:
    void edit() {
        const auto context = m_shell.context();
        const QString path = context->paths.policyFile();
        QDialog dialog(m_shell.window());
        dialog.setWindowTitle(T("Edit my restrictions"));
        dialog.resize(620, 520);
        auto* layout = new QVBoxLayout(&dialog);
        layout->setContentsMargins(22, 20, 22, 18);
        layout->addWidget(makeLabel(T("JSON file. The help page \"Enterprise\" describes every rule. An empty object removes your restrictions."), "muted"));
        auto* text = new QPlainTextEdit(QString::fromUtf8(readFile(path).value_or(QJsonDocument(Policy{}.toJson()).toJson())));
        text->setStyleSheet(QStringLiteral("font-family: monospace;"));
        layout->addWidget(text, 1);
        auto* buttons = new QHBoxLayout;
        buttons->addStretch();
        buttons->addWidget(makeButton(T("Cancel"), {}, nullptr, [&] { dialog.reject(); }));
        buttons->addWidget(makeButton(T("Save"), "save", "primary", [&] {
            QJsonParseError error;
            const QJsonDocument document = QJsonDocument::fromJson(text->toPlainText().toUtf8(), &error);
            if (!document.isObject()) return showError(&dialog, {ErrorCode::Parse, QStringLiteral("Not a valid JSON value"), error.errorString(), {}});
            const auto parsed = Policy::fromJson(document.object());
            const Status status = parsed ? writeFile(path, document.toJson(), true) : Status(std::unexpected(parsed.error()));
            if (!status) return showError(&dialog, status.error());
            context->audit.record("policy.edit", path, status);
            dialog.accept();
        }));
        layout->addLayout(buttons);
        if (dialog.exec() == QDialog::Accepted) m_shell.reloadContext();
    }

    WrapRow* m_chain;
    DataTable* m_table;
};

class SettingsPage final : public Page {
public:
    explicit SettingsPage(Shell& shell) : Page(shell, T("Settings"), T("Preferences of AI Agent Manager.")) {
        const auto context = m_shell.context();
        const Settings& settings = context->settings;
        m_configHome = QFileInfo(context->paths.config).absolutePath();
        const auto combo = [](const std::vector<std::pair<QString, QString>>& choices, const QString& value) {
            auto* box = new QComboBox;
            for (const auto& [text, id] : choices) box->addItem(text, id);
            box->setCurrentIndex(std::max(0, box->findData(value)));
            return box;
        };
        auto* grid = new GridFlow(420);
        const auto section = [&](const QString& title) {
            auto* card = new Card(title);
            auto* form = new QFormLayout;
            form->setRowWrapPolicy(QFormLayout::WrapLongRows);
            form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
            card->body()->addLayout(form);
            card->body()->addStretch();
            grid->addWidget(card);
            return form;
        };
        std::vector<std::pair<QString, QString>> languages = {{T("Language of the desktop"), QString()}};
        for (const Language& language : I18n::languages()) languages.emplace_back(language.nativeName, language.code);
        m_language = combo(languages, settings.language);
        m_theme = combo({{T("Same as the desktop"), "system"}, {T("Light"), "light"}, {T("Dark"), "dark"}}, settings.theme);
        m_profile = combo({{T("Individual"), "individual"}, {T("Enterprise"), "enterprise"}}, settings.profile);
        QFormLayout* form = section(T("Appearance"));
        form->addRow(T("Language"), m_language);
        form->addRow(T("Theme"), m_theme);
        form->addRow(T("Profile"), m_profile);

        form = section(T("Start-up"));
        m_autostart = new QCheckBox(T("Start with the desktop session"));
        m_autostart->setChecked(autostart::isEnabled(m_configHome));
        m_minimized = new QCheckBox(T("Start in the notification area"));
        m_minimized->setChecked(settings.startMinimized);
        form->addRow(m_autostart);
        form->addRow(m_minimized);

        form = section(T("Updates of the agents"));
        m_updates = new QCheckBox(T("Look for updates automatically"));
        m_updates->setChecked(settings.updateChecksEnabled);
        m_notifications = new QCheckBox(T("Show notifications"));
        m_notifications->setChecked(settings.notificationsEnabled);
        m_interval = new QSpinBox;
        m_interval->setRange(1, 168);
        m_interval->setSuffix(QStringLiteral(" h"));
        m_interval->setValue(settings.updateIntervalHours);
        m_channel = combo({{T("Stable versions"), "stable"}, {T("Preview versions"), "prerelease"}}, settings.channel);
        form->addRow(m_updates);
        form->addRow(m_notifications);
        form->addRow(T("Every"), m_interval);
        form->addRow(T("Channel"), m_channel);

        form = section(T("Agents"));
        m_mode = combo({{T("Isolated (recommended)"), "isolated"}, {T("For me"), "user"}, {T("For every user"), "global"}}, settings.defaultInstallMode);
        form->addRow(T("Installation mode"), m_mode);

        form = section(T("Default applications"));
        const auto applications = [&](const QString& automatic, const std::vector<Application>& installed, const QString& value) {
            std::vector<std::pair<QString, QString>> choices = {{automatic, QString()}};
            for (const Application& application : installed) choices.emplace_back(application.name, application.program);
            return combo(choices, value);
        };
        m_browser = applications(T("Same as the desktop"), BrowserLauncher(context->runner).available(), settings.browser);
        m_browser->setObjectName(QStringLiteral("browser"));
        m_terminal = applications(T("Automatic"), context->terminal.available(), settings.terminal);
        m_terminal->setObjectName(QStringLiteral("terminal"));
        form->addRow(T("Web browser"), m_browser);
        form->addRow(T("Terminal"), m_terminal);

        form = section(T("Network"));
        m_proxy = new QLineEdit(settings.httpProxy);
        m_proxy->setPlaceholderText(QStringLiteral("http://proxy.example.com:3128"));
        m_noProxy = new QLineEdit(settings.noProxy);
        m_noProxy->setPlaceholderText(QStringLiteral("localhost, .example.com"));
        m_ca = new QLineEdit(settings.caBundle);
        m_ca->setPlaceholderText(QStringLiteral("/etc/ssl/certs/company.pem"));
        form->addRow(T("HTTP proxy"), m_proxy);
        form->addRow(T("Without proxy for"), m_noProxy);
        form->addRow(T("Certificate authorities (PEM)"), m_ca);
        form->addRow(makeLabel(T("Applied to this application and to the agents it starts."), "muted"));
        body()->addLayout(grid);
        auto* row = new QHBoxLayout;
        row->addStretch();
        row->addWidget(makeButton(T("Save"), "save", "primary", [this] { save(); }));
        body()->addLayout(row);
        body()->addStretch();
    }

private:
    void save() {
        Settings settings = m_shell.context()->settings;
        settings.language = m_language->currentData().toString();
        settings.theme = m_theme->currentData().toString();
        settings.profile = m_profile->currentData().toString();
        settings.startMinimized = m_minimized->isChecked();
        settings.updateChecksEnabled = m_updates->isChecked();
        settings.notificationsEnabled = m_notifications->isChecked();
        settings.updateIntervalHours = m_interval->value();
        settings.channel = m_channel->currentData().toString();
        settings.defaultInstallMode = m_mode->currentData().toString();
        settings.browser = m_browser->currentData().toString();
        settings.terminal = m_terminal->currentData().toString();
        settings.httpProxy = m_proxy->text().trimmed();
        settings.noProxy = m_noProxy->text().trimmed();
        settings.caBundle = m_ca->text().trimmed();
        if (QUrl(settings.httpProxy).userInfo().size() > 0) return m_shell.toast(T("Do not write a password in the proxy address"), "failure");
        if (!settings.caBundle.isEmpty() && !QFileInfo(settings.caBundle).isReadable()) return m_shell.toast(T("The certificate file cannot be read"), "failure");
        if (m_autostart->isChecked() != autostart::isEnabled(m_configHome) && !report(m_shell, autostart::setEnabled(m_configHome, QCoreApplication::applicationFilePath(), m_autostart->isChecked()), {})) return;
        // This page is destroyed by the call.
        Shell& shell = m_shell;
        if (shell.applySettings(settings)) shell.toast(T("Settings saved"));
    }

    QString m_configHome;
    QComboBox *m_language, *m_theme, *m_profile, *m_channel, *m_mode, *m_browser, *m_terminal;
    QCheckBox *m_autostart, *m_minimized, *m_updates, *m_notifications;
    QSpinBox* m_interval;
    QLineEdit *m_proxy, *m_noProxy, *m_ca;
};

/// Help topics: one Markdown file each; the first line is the title.
class HelpPage final : public Page {
public:
    explicit HelpPage(Shell& shell) : Page(shell, T("Help"), T("Press F1 on any page to open its topic.")) {
        auto* splitter = new QSplitter;
        splitter->setChildrenCollapsible(false);
        auto* left = new QWidget;
        auto* column = new QVBoxLayout(left);
        column->setContentsMargins(0, 0, 0, 0);
        m_search = new QLineEdit;
        m_search->setPlaceholderText(T("Search in the help…"));
        m_search->setClearButtonEnabled(true);
        column->addWidget(m_search);
        m_topics = new QListWidget;
        m_topics->setMinimumSize(190, 480);
        column->addWidget(m_topics, 1);
        splitter->addWidget(left);
        m_text = new QTextBrowser;
        m_text->setOpenExternalLinks(true);
        splitter->addWidget(m_text);
        splitter->setStretchFactor(1, 3);
        splitter->setSizes({230, 700});
        body()->addWidget(splitter, 1);
        const QString own = findAppData("help/" + I18n::instance().language());
        const QString english = findAppData("help/en");
        for (const QString& name : QDir(english).entryList({"*.md"}, QDir::Files, QDir::Name)) {
            const QString translated = own + u'/' + name;
            const auto content = readFile(!own.isEmpty() && QFileInfo::exists(translated) ? translated : english + u'/' + name);
            if (!content) continue;
            const QString text = QString::fromUtf8(*content);
            auto* item = new QListWidgetItem(text.section(u'\n', 0, 0).remove(u'#').trimmed(), m_topics);
            item->setData(Qt::UserRole, text);
            item->setData(Qt::UserRole + 1, name.section(u'-', 1).chopped(3)); // "03-agents.md" -> "agents"
        }
        connect(m_topics, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* item) { if (item) display(item->data(Qt::UserRole).toString()); });
        connect(m_search, &QLineEdit::textChanged, this, [this](const QString& text) {
            QListWidgetItem* first = nullptr;
            for (int i = 0; i < m_topics->count(); ++i) {
                QListWidgetItem* item = m_topics->item(i);
                item->setHidden(!text.isEmpty() && !item->data(Qt::UserRole).toString().contains(text, Qt::CaseInsensitive));
                if (!first && !item->isHidden()) first = item;
            }
            if (first) m_topics->setCurrentItem(first);
            m_text->moveCursor(QTextCursor::Start);
            if (!text.isEmpty()) m_text->find(text);
        });
        m_topics->setCurrentRow(0);
    }

protected:
    void open(const QString& argument) override {
        for (int i = 0; i < m_topics->count(); ++i)
            if (m_topics->item(i)->data(Qt::UserRole + 1).toString() == argument) m_topics->setCurrentRow(i);
    }

private:
    void display(const QString& markdown) {
        m_text->setMarkdown(markdown);
        for (QTextFrame* frame : m_text->document()->rootFrame()->childFrames()) {
            auto* table = qobject_cast<QTextTable*>(frame);
            if (!table) continue;
            QTextTableFormat format = table->format();
            format.setBorderCollapse(true);
            format.setBorder(1);
            format.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
            format.setBorderBrush(palette().mid());
            format.setCellPadding(6);
            format.setTopMargin(6);
            format.setBottomMargin(10);
            table->setFormat(format);
        }
    }

    QLineEdit* m_search;
    QListWidget* m_topics;
    QTextBrowser* m_text;
};

class AboutPage final : public Page {
public:
    explicit AboutPage(Shell& shell) : Page(shell, T("About"), {}) {
        const QString url = QStringLiteral("https://github.com/thierryg/ai-agent-installer-linux");
        auto* card = new Card;
        auto* head = new QHBoxLayout;
        auto* image = new QLabel;
        image->setPixmap(QIcon(findAppData("assets/icons/aam.svg")).pixmap(72, 72));
        head->addWidget(image, 0, Qt::AlignTop);
        auto* texts = new QVBoxLayout;
        texts->addWidget(makeLabel(QStringLiteral("AI Agent Manager"), "pageTitle"));
        texts->addWidget(makeLabel(T("Version %1").arg(QStringLiteral(AAM_VERSION)), "muted"));
        texts->addWidget(makeLabel(T("Install, configure and follow your AI agents on Linux.")));
        texts->addWidget(makeLink(url, url));
        texts->addWidget(makeLink(T("Report a problem"), url + "/issues"));
        head->addLayout(texts, 1);
        card->body()->addLayout(head);
        body()->addWidget(card);
        auto* details = new Card;
        auto* tabs = new QTabWidget;
        const auto tab = [tabs](const QString& title, const QString& content) {
            auto* text = new QPlainTextEdit(content);
            text->setReadOnly(true);
            text->setStyleSheet(QStringLiteral("font-family: monospace;"));
            text->setMinimumHeight(320);
            tabs->addTab(text, title);
        };
        const auto file = [](const char* name) { return QString::fromUtf8(readFile(findAppData(QLatin1String(name))).value_or(QByteArray())); };
        tab(T("License (MIT)"), file("LICENSE"));
        tab(T("Third parties"), file("NOTICE"));
        tab(T("Version history"), file("CHANGELOG.md"));
        const QString report = QStringLiteral("AI Agent Manager " AAM_VERSION "\n") + m_shell.context()->system.report();
        tab(T("System"), report);
        details->body()->addWidget(tabs, 1);
        auto* row = new WrapRow;
        row->addWidget(makeButton(T("Copy the system report"), "copy", nullptr, [this, report] {
            QApplication::clipboard()->setText(report);
            m_shell.toast(T("Report copied"));
        }));
        row->addWidget(makeButton(T("About Qt"), {}, "quiet", [] { QApplication::aboutQt(); }));
        details->body()->addLayout(row);
        body()->addWidget(details, 1);
        body()->addWidget(makeLabel(T("The names and logos of the vendors are trademarks of their owners. This project is independent from them."), "muted"));
    }
};

} // namespace

Page* createSanityPage(Shell& shell) { return new SanityPage(shell); }
Page* createBackupPage(Shell& shell) { return new BackupPage(shell); }
Page* createEnterprisePage(Shell& shell) { return new EnterprisePage(shell); }
Page* createSettingsPage(Shell& shell) { return new SettingsPage(shell); }
Page* createHelpPage(Shell& shell) { return new HelpPage(shell); }
Page* createAboutPage(Shell& shell) { return new AboutPage(shell); }

} // namespace aam
