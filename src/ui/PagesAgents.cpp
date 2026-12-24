// SPDX-License-Identifier: MIT
/// @file PagesAgents.cpp
/// @brief Agents, licenses, updates, code editors and models.
#include "ui/Shell.h"

#include "models/ModelInventory.h"
#include "sessions/SessionIndex.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QFormLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLineEdit>
#include <QRadioButton>
#include <QTextBrowser>

namespace aam {
namespace {

using StatusMap = QHash<QString, AgentStatus>;

StatusMap readStatuses(AppContext& context, const TaskContext&) {
    StatusMap map;
    for (const Product* product : context.catalog.detectable())
        if (const auto status = context.agents.status(*product); status && status->installed)
            map.insert(product->id, *status);
    return map;
}

QString typeName(ProductType type) {
    switch (type) {
    case ProductType::Cli: return T("Command-line agent");
    case ProductType::Desktop: return T("Desktop application");
    case ProductType::Sdk: return T("SDK");
    case ProductType::Api: return T("API");
    case ProductType::Web: return T("Web service");
    case ProductType::Model: return T("Models");
    case ProductType::Framework: return T("Framework");
    }
    return {};
}

void openInTerminal(Shell& shell, const Product& product, const QStringList& arguments) {
    const auto context = shell.context();
    if (const Status status = context->resume.openAgent(product.id, context->paths.home, arguments, context->terminal, context->system.desktop); !status)
        showError(shell.window(), status.error());
}

/// Installation options with their consequences in plain words.
class InstallDialog final : public QDialog {
public:
    InstallDialog(Shell& shell, const Product& product) : QDialog(shell.window()) {
        const auto context = shell.context();
        setWindowTitle(T("Install %1").arg(product.name));
        setMinimumWidth(500);
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(26, 24, 26, 20);
        layout->setSpacing(12);
        layout->addWidget(makeLabel(T("Install %1").arg(product.name), "sectionTitle"));
        if (!product.install.note.isEmpty())
            layout->addWidget(makeLabel(product.install.note, "muted"));
        m_modes = new QButtonGroup(this);
        const auto mode = [&](InstallMode value, const QString& title, const QString& text) {
            auto* radio = new QRadioButton(title);
            radio->setEnabled(context->policy.allowedInstallModes.isEmpty() || context->policy.allowedInstallModes.contains(toString(value)));
            radio->setChecked(radio->isEnabled() && (toString(value) == context->settings.defaultInstallMode || !m_modes->checkedButton()));
            m_modes->addButton(radio, static_cast<int>(value));
            layout->addWidget(radio);
            auto* note = makeLabel(text, "muted");
            note->setContentsMargins(26, 0, 0, 4);
            layout->addWidget(note);
        };
        mode(InstallMode::Isolated, T("Isolated (recommended)"), T("Own directory and own runtime. Nothing is added to your commands or to the system."));
        mode(InstallMode::User, T("For me"), T("Same isolation, plus a command in ~/.local/bin."));
        mode(InstallMode::Global, T("For every user"), T("Installed in /opt with a command in /usr/local/bin. Requires the administrator password."));
        m_sandbox = new QCheckBox(T("Run in a sandbox (Bubblewrap)"));
        m_sandbox->setChecked(context->policy.requireSandbox);
        m_sandbox->setDisabled(context->policy.requireSandbox);
        layout->addWidget(m_sandbox);
        auto* note = makeLabel(T("The agent only sees the current project and its own files, not the rest of your home directory."), "muted");
        note->setContentsMargins(26, 0, 0, 4);
        layout->addWidget(note);
        auto* form = new QFormLayout;
        m_version = new QLineEdit;
        m_version->setPlaceholderText(T("latest"));
        form->addRow(T("Version"), m_version);
        layout->addLayout(form);
        auto* buttons = new QHBoxLayout;
        buttons->addStretch();
        buttons->addWidget(makeButton(T("Cancel"), {}, nullptr, [this] { reject(); }));
        auto* accept = makeButton(T("Install"), "download", "primary", [this] { QDialog::accept(); });
        accept->setDefault(true);
        buttons->addWidget(accept);
        layout->addLayout(buttons);
    }
    [[nodiscard]] InstallRequest request() const { return {static_cast<InstallMode>(m_modes->checkedId()), m_sandbox->isChecked(), m_version->text().trimmed()}; }

private:
    QButtonGroup* m_modes;
    QCheckBox* m_sandbox;
    QLineEdit* m_version;
};

void runAgentOperation(Shell& shell, QWidget* owner, const QString& title, const QString& success, std::function<Status(AppContext&, const TaskContext&)> work) {
    ProgressDialog::run(shell.tasks(), shell.window(), title, T("You can cancel at any time: the previous state is restored."),
                        [context = shell.context(), work = std::move(work)](const TaskContext& task) { return work(*context, task); },
                        [&shell, success, owner = QPointer<QWidget>(owner)](const Status& status) {
                            const bool ok = report(shell, status, success);
                            if (ok) {
                                shell.invalidate();
                                shell.synchronize(false);
                                if (owner) owner->close();
                            }
                        });
}

class ProductDialog final : public QDialog {
public:
    ProductDialog(Shell& shell, const Product& product) : QDialog(shell.window()), m_shell(shell), m_context(shell.context()), m_product(product) {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(product.name);
        resize(640, 520);
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(26, 24, 26, 20);
        layout->setSpacing(14);
        const Provider* provider = m_context->catalog.provider(product.providerId);
        auto* head = new QHBoxLayout;
        auto* image = new QLabel;
        image->setPixmap(productLogo(m_context->catalog, product.id, 48));
        head->addWidget(image, 0, Qt::AlignTop);
        auto* names = new QVBoxLayout;
        names->addWidget(makeLabel(product.name, "pageTitle"));
        names->addWidget(makeLabel((provider ? provider->name + QStringLiteral(" · ") : QString()) + typeName(product.type), "muted"));
        head->addLayout(names, 1);
        layout->addLayout(head);
        layout->addWidget(makeLabel(product.description));
        auto* links = new WrapRow;
        if (!product.homepage.isEmpty()) links->addWidget(makeLink(T("Website"), product.homepage));
        if (!product.documentation.isEmpty()) links->addWidget(makeLink(T("Documentation"), product.documentation));
        links->setSpacing(16);
        layout->addLayout(links);
        m_state = new Card(T("On this computer"));
        m_state->body()->addWidget(makeLabel(T("Checking…"), "muted"));
        layout->addWidget(m_state);
        if (!product.isInstallable() && !product.install.note.isEmpty())
            layout->addWidget(makeLabel(product.install.note, "muted"));
        if (!product.auth.methods.isEmpty()) {
            auto* card = new Card(T("License"));
            QStringList methods;
            for (const QString& method : product.auth.methods) methods << methodName(method);
            const auto profile = m_context->auth.profile(product);
            card->body()->addWidget(makeLabel(T("Current: %1").arg(methodName(profile ? profile->method : QString()))));
            card->body()->addWidget(makeLabel(T("Supported by the vendor: %1").arg(methods.join(", ")), "muted"));
            auto* row = new QHBoxLayout;
            row->addWidget(makeButton(T("Configure the license"), "key-round", nullptr, [this] { showLicenseDialog(m_shell, m_product); }));
            row->addStretch();
            card->body()->addLayout(row);
            layout->addWidget(card);
        }
        layout->addStretch();
        auto* bottom = new QHBoxLayout;
        bottom->addStretch();
        bottom->addWidget(makeButton(T("Close"), {}, nullptr, [this] { close(); }));
        layout->addLayout(bottom);
        shell.tasks().run(this, [context = m_context, id = product.id](const TaskContext&) { return context->agents.status(*context->catalog.product(id)); },
                          [this](const Result<AgentStatus>& status) { showStatus(status); });
    }

private:
    void showStatus(const Result<AgentStatus>& result) {
        QVBoxLayout* body = m_state->body();
        clearLayout(body);
        body->addWidget(makeLabel(T("On this computer"), "sectionTitle"));
        if (!result) {
            body->addWidget(makeLabel(result.error().describe()));
            return;
        }
        const AgentStatus& status = *result;
        auto* actions = new WrapRow;
        const QString id = m_product.id;
        if (status.installed) {
            auto* badges = new WrapRow;
            badges->addWidget(makeBadge(T("Installed"), "ok"));
            if (!status.version.isEmpty()) badges->addWidget(makeBadge(status.version, "info"));
            badges->addWidget(makeBadge(status.managed ? T("Managed here") : T("Installed outside this application"), status.managed ? "ok" : "neutral"));
            if (status.record && status.record->sandboxed) badges->addWidget(makeBadge(T("Sandbox"), "info"));
            body->addLayout(badges);
            body->addWidget(makeLabel(T("Installed on %1").arg(formatTime(status.installedAt)), "muted"));
            if (!status.binaryPath.isEmpty()) {
                auto* path = makeLabel(status.binaryPath, "muted");
                path->setTextInteractionFlags(Qt::TextSelectableByMouse);
                body->addWidget(path);
                if (m_product.type == ProductType::Cli)
                    actions->addWidget(makeButton(T("Open in a terminal"), "terminal", "primary", [this] { openInTerminal(m_shell, m_product, {}); }));
            }
            if (status.managed) {
                actions->addWidget(makeButton(T("Update or reinstall"), "refresh-cw", nullptr, [this, record = *status.record] {
                    install({record.mode, record.sandboxed, {}});
                }));
                if (!status.record->previousVersion.isEmpty())
                    actions->addWidget(makeButton(T("Return to %1").arg(status.record->previousVersion), "undo-2", nullptr, [this, id] {
                        runAgentOperation(m_shell, this, T("Restoring the previous version"), T("Previous version restored"), [id](AppContext& context, const TaskContext&) { return context.agents.rollback(*context.catalog.product(id)); });
                    }));
                actions->addWidget(makeButton(T("Uninstall"), "trash-2", "danger", [this, id] {
                    if (confirm(this, T("Uninstall %1").arg(m_product.name), T("The application is removed. Your settings, skills and sessions are kept."), T("Uninstall"), true))
                        runAgentOperation(m_shell, this, T("Uninstalling %1").arg(m_product.name), T("Uninstalled"), [id](AppContext& context, const TaskContext& task) { return context.agents.uninstall(*context.catalog.product(id), task); });
                }));
            } else {
                QString source;
                if (const auto& sync = m_shell.lastSync())
                    for (const InventoryItem& item : sync->current.items)
                        if (item.category == u"agent" && item.id == id) source = item.source;
                if (const QString hint = Discovery::updateHint(m_product, source); !hint.isEmpty())
                    body->addWidget(makeLabel(T("To update it, run: %1").arg(hint), "muted"));
            }
        } else {
            body->addWidget(makeLabel(T("Not installed"), "muted"));
        }
        if (m_product.isInstallable() && !status.managed)
            actions->addWidget(makeButton(status.installed ? T("Install a managed copy") : T("Install"), "download", status.installed ? nullptr : "primary", [this] {
                InstallDialog dialog(m_shell, m_product);
                if (dialog.exec() == Accepted) install(dialog.request());
            }));
        body->addLayout(actions);
    }

    void install(const InstallRequest& request) {
        runAgentOperation(m_shell, this, T("Installing %1").arg(m_product.name), T("%1 is ready").arg(m_product.name),
                          [id = m_product.id, request](AppContext& context, const TaskContext& task) { return context.agents.install(*context.catalog.product(id), request, task); });
    }

    Shell& m_shell;
    std::shared_ptr<AppContext> m_context; ///< Keeps m_product alive.
    const Product& m_product;
    Card* m_state;
};

class LicenseDialog final : public QDialog {
public:
    LicenseDialog(Shell& shell, const Product& product) : QDialog(shell.window()), m_shell(shell), m_context(shell.context()), m_product(product) {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(T("License – %1").arg(product.name));
        setMinimumWidth(520);
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(26, 24, 26, 20);
        layout->setSpacing(12);
        layout->addWidget(makeLabel(T("License – %1").arg(product.name), "sectionTitle"));
        const LicenseProfile profile = m_context->auth.profile(product).value_or(LicenseProfile{});
        m_methods = new QButtonGroup(this);
        const std::vector<std::pair<QString, QString>> descriptions = {
            {"api_key", T("Pay per use with a key from the vendor console. The key is kept in the system keyring.")},
            {"subscription", T("Sign in with your personal account and plan.")},
            {"team", T("Sign in with an account that belongs to a team workspace.")},
            {"enterprise", T("Sign in through your organization (SSO).")},
            {"cloud", T("Use the credentials of your cloud provider, managed by its own tools.")}};
        for (const auto& [method, text] : descriptions) {
            if (!product.auth.methods.contains(method)) continue;
            auto* radio = new QRadioButton(methodName(method));
            radio->setProperty("method", method);
            const bool allowed = m_context->policy.checkAuthMethod(method).has_value();
            radio->setEnabled(allowed);
            radio->setChecked(allowed && method == profile.method);
            m_methods->addButton(radio);
            layout->addWidget(radio);
            auto* note = makeLabel(allowed ? text : T("Forbidden by the policy of your organization."), "muted");
            note->setContentsMargins(26, 0, 0, 2);
            layout->addWidget(note);
        }
        auto* form = new QFormLayout;
        m_organisation = new QLineEdit(profile.organisation);
        m_organisation->setPlaceholderText(T("Optional, for information"));
        form->addRow(T("Organization"), m_organisation);
        m_key = new QLineEdit;
        m_key->setEchoMode(QLineEdit::Password);
        m_key->setPlaceholderText(T("Leave empty to keep the stored key"));
        m_keyLabel = new QLabel(T("API key"));
        form->addRow(m_keyLabel, m_key);
        layout->addLayout(form);
        if (!product.auth.keyUrl.isEmpty())
            layout->addWidget(makeLink(T("Create a key on the vendor site"), product.auth.keyUrl));
        auto* tools = new WrapRow;
        if (!product.auth.loginArgs.isEmpty())
            tools->addWidget(makeButton(T("Sign in"), "external-link", nullptr, [this] { openInTerminal(m_shell, m_product, m_product.auth.loginArgs); }));
        if (!product.auth.testUrl.isEmpty())
            tools->addWidget(makeButton(T("Test the key"), "check", nullptr, [this] { test(); }));
        tools->addWidget(makeButton(T("Forget"), "trash-2", "danger", [this] {
            if (confirm(this, T("Forget this license"), T("The stored key and the license mode are deleted from this computer."), T("Forget"), true) && report(m_shell, m_context->auth.disconnect(m_product), T("License forgotten"))) {
                m_shell.invalidate();
                close();
            }
        }));
        layout->addLayout(tools);
        auto* buttons = new QHBoxLayout;
        buttons->addStretch();
        buttons->addWidget(makeButton(T("Cancel"), {}, nullptr, [this] { reject(); }));
        buttons->addWidget(makeButton(T("Save"), "save", "primary", [this] { if (save()) close(); }));
        layout->addLayout(buttons);
        connect(m_methods, &QButtonGroup::buttonClicked, this, [this] { updateFields(); });
        updateFields();
    }

private:
    [[nodiscard]] QString method() const { return m_methods->checkedButton() ? m_methods->checkedButton()->property("method").toString() : QString(); }
    void updateFields() {
        const bool key = method() == u"api_key";
        m_key->setVisible(key);
        m_keyLabel->setVisible(key);
    }
    bool save() {
        if (method().isEmpty()) {
            m_shell.toast(T("Choose a license mode"), "warning");
            return false;
        }
        Status status = m_context->auth.setProfile(m_product, {method(), m_organisation->text().trimmed()});
        if (status && method() == u"api_key" && !m_key->text().isEmpty()) {
            status = m_context->auth.storeApiKey(m_product, m_key->text());
            // Storing a key resets the profile to its mode; keep the organization.
            if (status) status = m_context->auth.setProfile(m_product, {method(), m_organisation->text().trimmed()});
        }
        m_key->clear();
        m_shell.invalidate();
        return report(m_shell, status, T("License saved"));
    }
    void test() {
        if (!m_key->text().isEmpty() && !save()) return;
        ProgressDialog::run(m_shell.tasks(), this, T("Testing the key"), T("One read-only request is sent to the vendor."),
                            [context = m_context, id = m_product.id](const TaskContext& task) { return context->auth.verifyApiKey(*context->catalog.product(id), task); },
                            [shell = &m_shell](const Status& status) { report(*shell, status, T("The key is valid")); });
    }

    Shell& m_shell;
    std::shared_ptr<AppContext> m_context;
    const Product& m_product;
    QButtonGroup* m_methods;
    QLineEdit *m_organisation, *m_key;
    QLabel* m_keyLabel;
};

class AgentsPage final : public Page {
public:
    explicit AgentsPage(Shell& shell) : Page(shell, T("Agents and products"), T("Install and manage the agents, and browse every product of each vendor.")) {
        auto* filters = new WrapRow;
        m_search = new QLineEdit;
        m_search->setPlaceholderText(T("Search a product or a vendor…"));
        m_search->setClearButtonEnabled(true);
        m_search->setMinimumWidth(260);
        m_view = new QComboBox;
        m_view->addItem(T("Installed or installable"), "main");
        m_view->addItem(T("Installed"), "installed");
        m_view->addItem(T("Command-line agents"), "cli");
        m_view->addItem(T("All products"), "all");
        m_provider = new QComboBox;
        m_provider->addItem(T("All vendors"), QString());
        for (const Provider& provider : m_shell.context()->catalog.providers())
            m_provider->addItem(QIcon(logo(provider.logo, 18)), provider.name, provider.id);
        for (QWidget* widget : {static_cast<QWidget*>(m_search), static_cast<QWidget*>(m_view), static_cast<QWidget*>(m_provider)})
            filters->addWidget(widget);
        body()->addLayout(filters);
        m_content = new QVBoxLayout;
        m_content->setSpacing(16);
        body()->addLayout(m_content);
        body()->addStretch();
        connect(m_search, &QLineEdit::textChanged, this, [this] { fill(); });
        connect(m_view, &QComboBox::activated, this, [this] { fill(); });
        connect(m_provider, &QComboBox::activated, this, [this] { fill(); });
    }

protected:
    void reload() override {
        load(readStatuses, [this](StatusMap map) {
            m_status = std::move(map);
            fill();
        });
        if (m_content->count() == 0) fill();
    }
    void open(const QString& argument) override {
        if (const Product* product = m_shell.context()->catalog.product(argument))
            showProductDialog(m_shell, *product);
    }

private:
    void fill() {
        clearLayout(m_content);
        m_context = m_shell.context();
        const QString view = m_view->currentData().toString();
        const QString text = m_search->text().trimmed();
        for (const Provider& provider : m_context->catalog.providers()) {
            if (const QString wanted = m_provider->currentData().toString(); !wanted.isEmpty() && wanted != provider.id) continue;
            GridFlow* grid = nullptr;
            for (const Product& product : provider.products) {
                const bool installed = m_status.contains(product.id);
                const bool shown = view == u"all" || installed || (view == u"main" && product.isInstallable()) || (view == u"cli" && product.type == ProductType::Cli);
                const bool found = text.isEmpty() || product.name.contains(text, Qt::CaseInsensitive) || provider.name.contains(text, Qt::CaseInsensitive) || product.description.contains(text, Qt::CaseInsensitive);
                if (!shown || !found) continue;
                if (!grid) grid = addProvider(provider);
                grid->addWidget(makeCard(provider, product));
            }
        }
        if (m_content->count() == 0)
            m_content->addWidget(makeLabel(T("No product matches these filters."), "muted"));
    }

    GridFlow* addProvider(const Provider& provider) {
        auto* row = new QHBoxLayout;
        auto* image = new QLabel;
        image->setPixmap(logo(provider.logo, 28));
        row->addWidget(image);
        row->addSpacing(6);
        auto* texts = new QVBoxLayout;
        texts->setSpacing(0);
        texts->addWidget(makeLabel(provider.name, "sectionTitle"));
        texts->addWidget(makeLabel(provider.specialties, "muted"));
        row->addLayout(texts, 1);
        row->addWidget(makeLink(T("Website"), provider.website), 0, Qt::AlignTop);
        m_content->addLayout(row);
        auto* grid = new GridFlow(270, GridFlow::Fill::Fixed);
        m_content->addLayout(grid);
        return grid;
    }

    Card* makeCard(const Provider& provider, const Product& product) {
        auto* card = new Card;
        auto* head = new QHBoxLayout;
        auto* image = new QLabel;
        image->setPixmap(logo(provider.logo, 22));
        head->addWidget(image, 0, Qt::AlignTop);
        auto* name = makeLabel(product.name);
        name->setStyleSheet(QStringLiteral("font-weight:600"));
        head->addWidget(name, 1);
        card->body()->addLayout(head);
        card->body()->addWidget(makeLabel(product.description, "muted"));
        card->body()->addStretch();
        auto* badges = new WrapRow;
        badges->setSpacing(6);
        badges->addWidget(makeBadge(typeName(product.type), "neutral"));
        if (const auto it = m_status.constFind(product.id); it != m_status.constEnd())
            badges->addWidget(makeBadge(it->version.isEmpty() ? T("Installed") : T("Installed %1").arg(it->version), "ok"));
        else if (product.isInstallable())
            badges->addWidget(makeBadge(T("Installable"), "info"));
        card->body()->addLayout(badges);
        card->setAccessibleName(product.name);
        card->setAction([this, context = m_context, &product] { showProductDialog(m_shell, product); });
        return card;
    }

    std::shared_ptr<AppContext> m_context;
    StatusMap m_status;
    QLineEdit* m_search;
    QComboBox *m_view, *m_provider;
    QVBoxLayout* m_content;
};

struct LicenseRow {
    QString id;
    LicenseProfile profile;
    Result<bool> key{false};
    bool signedIn{false};
    bool installed{false};
};

class LicensesPage final : public Page {
public:
    explicit LicensesPage(Shell& shell) : Page(shell, T("Licenses"), T("Choose how each agent is paid for: API key, subscription, team, enterprise or cloud provider.")) {
        auto* card = new Card;
        m_table = new DataTable({T("Agent"), T("License"), T("Organization"), T("API key"), T("Vendor sign-in"), T("Supported modes")}, 5, T("Loading…"));
        m_table->setMinimumHeight(420);
        card->body()->addWidget(m_table);
        connect(m_table, &QTableWidget::cellDoubleClicked, this, [this] { edit(); });
        body()->addWidget(card, 1);
        addAction(T("Configure"), "pencil", "primary", [this] { edit(); });
        body()->addWidget(makeLabel(T("API keys are stored in the system keyring only, never in a configuration file. A key is given to an agent only when \"API key\" is the selected mode, so that a subscription is never bypassed."), "muted"));
    }

protected:
    void reload() override {
        load([](AppContext& context, const TaskContext&) {
            std::vector<LicenseRow> rows;
            for (const Provider& provider : context.catalog.providers())
                for (const Product& product : provider.products) {
                    if (product.auth.methods.isEmpty()) continue;
                    LicenseRow row;
                    row.id = product.id;
                    if (const auto profile = context.auth.profile(product)) row.profile = *profile;
                    row.key = context.auth.hasApiKey(product);
                    if (const auto status = context.agents.status(product)) row.installed = status->installed;
                    rows.push_back(std::move(row));
                }
            std::ranges::stable_sort(rows, std::greater{}, &LicenseRow::installed);
            return rows;
        }, [this](const std::vector<LicenseRow>& rows) {
            const auto context = m_shell.context();
            QStringList logins;
            if (const auto& sync = m_shell.lastSync())
                for (const InventoryItem& item : sync->current.of("login")) logins << item.id;
            m_table->beginRows();
            for (const LicenseRow& row : rows) {
                const Product* product = context->catalog.product(row.id);
                if (!product) continue;
                QStringList methods;
                for (const QString& method : product->auth.methods) methods << methodName(method);
                m_table->addRow(row.id, {{product->name, {}, {}, QIcon(productLogo(context->catalog, row.id, 20))}, {methodName(row.profile.method), {}, row.profile.method.isEmpty() ? QString() : QStringLiteral("ok")}, {row.profile.organisation},
                                         !row.key ? Cell{T("Keyring unavailable"), {}, "warning", {}, row.key.error().describe()} : *row.key ? Cell{T("Stored"), {}, "ok"} : Cell{QStringLiteral("–")},
                                         logins.contains(row.id) ? Cell{T("Signed in"), {}, "ok"} : Cell{QStringLiteral("–")}, {methods.join(", ")}});
            }
            m_table->endRows();
        });
    }
    void open(const QString& argument) override {
        if (const Product* product = m_shell.context()->catalog.product(argument)) showLicenseDialog(m_shell, *product);
    }

private:
    void edit() {
        if (const Product* product = m_shell.context()->catalog.product(m_table->currentId().toString())) showLicenseDialog(m_shell, *product);
        else m_shell.toast(T("Select a row first"), "info");
    }
    DataTable* m_table;
};

struct UpdateRow {
    UpdateInfo info;
    std::optional<Error> error;
};

class UpdatesPage final : public Page {
public:
    explicit UpdatesPage(Shell& shell) : Page(shell, T("Updates"), T("Compare the installed versions with the official registries.")) {
        addAction(T("Check now"), "refresh-cw", "primary", [this] { check(); });
        m_updateAll = addAction(T("Update all"), "download", nullptr, [this] { update(true); });
        addAction(T("Update the selection"), "download", nullptr, [this] { update(false); });
        auto* card = new Card;
        m_table = new DataTable({T("Agent"), T("Installed"), T("Available"), T("Status"), T("Managed by")}, 3, T("No installed agent can be compared yet. Click \"Check now\"."));
        card->body()->addWidget(m_table);
        body()->addWidget(card);
        auto* notes = new Card(T("Release notes"));
        m_notes = new QTextBrowser;
        m_notes->setOpenExternalLinks(true);
        m_notes->setMinimumHeight(300);
        m_notes->setPlaceholderText(T("Select an agent to read what is new."));
        notes->body()->addWidget(m_notes);
        body()->addWidget(notes, 1);
        connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] { showNotes(); });
    }

protected:
    void reload() override { check(); }

private:
    void check() {
        load([](AppContext& context, const TaskContext& task) {
            std::vector<UpdateRow> rows;
            for (const Product* product : context.catalog.installable()) {
                const auto status = context.agents.status(*product);
                if (!status || !status->installed) continue;
                UpdateRow row;
                row.info = {product->id, status->version, {}, false, status->managed};
                if (const auto info = context.updates.check(*product, task)) row.info = *info;
                else row.error = info.error();
                rows.push_back(std::move(row));
            }
            return rows;
        }, [this](std::vector<UpdateRow> rows) {
            m_rows = std::move(rows);
            const auto context = m_shell.context();
            m_table->beginRows();
            int updatable = 0;
            for (const UpdateRow& row : m_rows) {
                updatable += row.info.updateAvailable && row.info.managed;
                m_table->addRow(row.info.productId, {{productName(context->catalog, row.info.productId), {}, {}, QIcon(productLogo(context->catalog, row.info.productId, 20))}, {row.info.installed}, {row.info.available},
                    row.error ? Cell{T("Check failed"), {}, "warning", {}, row.error->describe()} : row.info.updateAvailable ? Cell{T("Update available"), {}, "info"} : Cell{T("Up to date"), {}, "ok"},
                    {row.info.managed ? T("This application") : T("Another tool")}});
            }
            m_table->endRows();
            m_table->fitHeight(3, 12);
            m_updateAll->setEnabled(updatable > 0);
        });
    }

    void showNotes() {
        const QString id = m_table->currentId().toString();
        const auto row = std::ranges::find(m_rows, id, [](const UpdateRow& r) { return r.info.productId; });
        if (row == m_rows.end()) return;
        m_notes->setPlainText(T("Loading…"));
        load([id, since = row->info.installed](AppContext& context, const TaskContext& task) { return context.updates.changelog(*context.catalog.product(id), since, task); },
             [this, id](const Result<QString>& text) {
                 if (m_table->currentId().toString() != id) return;
                 if (!text) m_notes->setPlainText(text.error().describe());
                 else if (text->trimmed().isEmpty()) m_notes->setPlainText(T("No newer release note."));
                 else m_notes->setMarkdown(*text);
             });
    }

    void update(bool all) {
        QStringList ids;
        for (const UpdateRow& row : m_rows)
            if (row.info.managed && row.info.updateAvailable && (all || row.info.productId == m_table->currentId().toString())) ids << row.info.productId;
        if (ids.isEmpty()) {
            m_shell.toast(T("Nothing to update here. Agents installed by another tool are updated with that tool."), "info");
            return;
        }
        performStatus(T("Updating"), T("The current version is kept, so that you can return to it."), [ids](AppContext& context, const TaskContext& task) -> Status {
            for (qsizetype i = 0; i < ids.size(); ++i) {
                const Product& product = *context.catalog.product(ids[i]);
                const auto status = context.agents.status(product);
                if (!status || !status->record) continue;
                task.advance(static_cast<int>(i), static_cast<int>(ids.size()));
                if (const Status result = context.agents.install(product, {status->record->mode, status->record->sandboxed, {}}, task); !result) return result;
            }
            return {};
        }, T("Agents updated"), [this] {
            m_shell.invalidate();
            m_shell.synchronize(false);
            check();
        });
    }

    std::vector<UpdateRow> m_rows;
    QPushButton* m_updateAll;
    DataTable* m_table;
    QTextBrowser* m_notes;
};

struct EditorState {
    IdeEditor editor;
    QHash<QString, QString> installed;
    std::optional<Error> error;
};

class IdePage final : public Page {
public:
    explicit IdePage(Shell& shell) : Page(shell, T("Code editors"), T("Install and configure the AI extensions of VS Code, VSCodium and the editors derived from them.")) {
        auto* row = new WrapRow;
        m_editor = new QComboBox;
        m_editor->setMinimumWidth(220);
        m_editor->setAccessibleName(T("Editor"));
        row->addWidget(m_editor);
        row->addWidget(makeButton(T("Install"), "download", "primary", [this] { change(true); }));
        row->addWidget(makeButton(T("Settings"), "settings", nullptr, [this] { configure(); }));
        row->addWidget(makeButton(T("Recommend to a repository"), "folder-git-2", nullptr, [this] { recommend(); }));
        row->addWidget(makeButton(T("Remove"), "trash-2", "danger", [this] { change(false); }));
        body()->addLayout(row);
        auto* card = new Card(T("Extensions"));
        m_table = new DataTable({T("Extension"), T("Vendor"), T("Status"), T("Description")}, 3, T("No compatible editor was found on this computer."));
        m_table->setMinimumHeight(360);
        card->body()->addWidget(m_table);
        m_note = makeLabel({}, "muted");
        card->body()->addWidget(m_note);
        body()->addWidget(card);
        body()->addWidget(makeLabel(T("Every known editor and application builder"), "sectionTitle"));
        m_all = new GridFlow(270, GridFlow::Fill::Fixed);
        body()->addLayout(m_all);
        body()->addStretch();
        connect(m_editor, &QComboBox::activated, this, [this] { fill(); });
        connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] {
            const IdeExtension* extension = current();
            m_note->setText(extension ? extension->note : QString());
        });
    }

protected:
    void reload() override {
        load([](AppContext& context, const TaskContext&) {
            std::vector<EditorState> states;
            for (const IdeEditor& editor : context.ide.detect()) {
                EditorState state{editor, {}, {}};
                if (!editor.path.isEmpty() && editor.family == u"vscode") {
                    if (auto installed = context.ide.installed(editor)) state.installed = std::move(*installed);
                    else state.error = installed.error();
                }
                states.push_back(std::move(state));
            }
            return states;
        }, [this](std::vector<EditorState> states) {
            m_states = std::move(states);
            const QString selected = m_editor->currentData().toString();
            m_editor->clear();
            clearLayout(m_all);
            for (const EditorState& state : m_states) {
                const IdeEditor& editor = state.editor;
                if (!editor.path.isEmpty() && editor.family == u"vscode") m_editor->addItem(QIcon(logo(editor.logo, 18)), editor.name, editor.id);
                auto* card = new Card;
                auto* name = makeLabel(editor.name);
                name->setStyleSheet(QStringLiteral("font-weight:600"));
                card->body()->addWidget(name);
                card->body()->addWidget(makeLabel(editor.description, "muted"));
                card->body()->addStretch();
                auto* badges = new WrapRow;
                badges->addWidget(editor.family == u"web" ? makeBadge(T("Web service"), "neutral") : editor.path.isEmpty() ? makeBadge(T("Not installed"), "neutral") : makeBadge(T("Installed"), "ok"));
                badges->addWidget(makeLink(T("Website"), editor.homepage));
                card->body()->addLayout(badges);
                m_all->addWidget(card);
            }
            m_editor->setCurrentIndex(std::max(0, m_editor->findData(selected)));
            fill();
        });
    }

private:
    [[nodiscard]] const EditorState* state() const {
        const auto it = std::ranges::find(m_states, m_editor->currentData().toString(), [](const EditorState& s) { return s.editor.id; });
        return it == m_states.end() ? nullptr : &*it;
    }
    [[nodiscard]] const IdeExtension* current() const {
        const auto& extensions = m_shell.context()->ide.extensions();
        const auto it = std::ranges::find(extensions, m_table->currentId().toString(), &IdeExtension::id);
        return it == extensions.end() ? nullptr : &*it;
    }

    void fill() {
        m_table->beginRows();
        if (const EditorState* s = state()) {
            if (s->error) m_shell.toast(s->error->message, "warning");
            for (const IdeExtension& extension : m_shell.context()->ide.extensions()) {
                const QString version = s->installed.value(extension.id.toLower());
                m_table->addRow(extension.id, {{extension.name, {}, {}, QIcon(logo(extension.logo, 20)), extension.id}, {extension.vendor},
                    !version.isEmpty() ? Cell{T("Installed %1").arg(version), {}, "ok"} : extension.availableFor(s->editor) ? Cell{T("Available")} : Cell{T("Not published for this editor"), {}, "warning"}, {extension.description}});
            }
        }
        m_table->endRows();
    }

    void change(bool install) {
        const EditorState* s = state();
        const IdeExtension* extension = current();
        if (!s || !extension) {
            m_shell.toast(T("Select a row first"), "info");
            return;
        }
        if (!install && !confirm(m_shell.window(), T("Remove"), T("Remove %1 from %2?").arg(extension->name, s->editor.name), T("Remove"), true)) return;
        performStatus(install ? T("Installing %1").arg(extension->name) : T("Removing %1").arg(extension->name), s->editor.name,
                      [install, editor = s->editor, item = *extension](AppContext& context, const TaskContext& task) { return install ? context.ide.install(editor, item, task) : context.ide.uninstall(editor, item, task); },
                      install ? T("Extension installed") : T("Extension removed"), [this] {
                          m_shell.acknowledge();
                          reload();
                      });
    }

    void configure() {
        const EditorState* s = state();
        const IdeExtension* extension = current();
        if (!s || !extension) {
            m_shell.toast(T("Select a row first"), "info");
            return;
        }
        load([editor = s->editor, item = *extension](AppContext& context, const TaskContext&) { return context.ide.settings(editor, item); },
             [this, editor = s->editor, name = extension->name](const Result<std::vector<IdeSetting>>& settings) {
                 if (!settings) showError(m_shell.window(), settings.error());
                 else showSettings(editor, name, *settings);
             });
    }

    void showSettings(const IdeEditor& editor, const QString& name, const std::vector<IdeSetting>& settings) {
        QDialog dialog(m_shell.window());
        dialog.setWindowTitle(QStringLiteral("%1 – %2").arg(name, editor.name));
        dialog.resize(720, 600);
        auto* layout = new QVBoxLayout(&dialog);
        layout->setContentsMargins(22, 20, 22, 18);
        layout->addWidget(makeLabel(T("These settings are declared by the extension itself. Comments of your settings file are kept."), "muted"));
        auto* scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        auto* content = new QWidget;
        content->setObjectName(QStringLiteral("pageBody"));
        auto* list = new QVBoxLayout(content);
        list->setSpacing(12);
        std::vector<std::function<Status()>> writers;
        const auto context = m_shell.context();
        for (const IdeSetting& setting : settings) {
            auto* card = new Card;
            auto* key = makeLabel(setting.key);
            key->setStyleSheet(QStringLiteral("font-weight:600"));
            card->body()->addWidget(key);
            if (!setting.description.isEmpty()) card->body()->addWidget(makeLabel(setting.description, "muted"));
            const QJsonValue value = setting.value.isUndefined() ? setting.defaultValue : setting.value;
            const auto write = [context, editor, id = setting.key, value](const QJsonValue& changed) { return changed == value ? Status{} : context->ide.setSetting(editor, id, changed); };
            if (setting.type == u"boolean") {
                auto* box = new QCheckBox(T("Enabled"));
                box->setChecked(value.toBool());
                card->body()->addWidget(box);
                writers.emplace_back([box, write, value] { return box->isChecked() == value.toBool() ? Status{} : write(box->isChecked()); });
            } else if (!setting.choices.isEmpty()) {
                auto* combo = new QComboBox;
                combo->addItems(setting.choices);
                combo->setCurrentText(value.toString());
                const QString initial = combo->currentText();
                card->body()->addWidget(combo);
                writers.emplace_back([combo, write, initial] { return combo->currentText() == initial ? Status{} : write(combo->currentText()); });
            } else {
                // Strings are edited as is, any other type as JSON.
                const bool text = setting.type == u"string";
                const auto toText = [text](const QJsonValue& v) {
                    if (text) return v.toString();
                    if (v.isUndefined() || v.isNull()) return QString();
                    const QByteArray json = QJsonDocument(QJsonArray{v}).toJson(QJsonDocument::Compact);
                    return QString::fromUtf8(json.mid(1, json.size() - 2));
                };
                auto* edit = new QLineEdit(toText(value));
                const QString initial = edit->text();
                card->body()->addWidget(edit);
                writers.emplace_back([edit, write, text, initial, id = setting.key]() -> Status {
                    if (edit->text() == initial) return {};
                    if (text) return write(edit->text());
                    if (edit->text().trimmed().isEmpty()) return write(QJsonValue(QJsonValue::Undefined));
                    const QJsonDocument document = QJsonDocument::fromJson('[' + edit->text().toUtf8() + ']');
                    return document.array().size() == 1 ? write(document.array().first()) : fail(ErrorCode::InvalidArgument, QStringLiteral("Not a valid JSON value"), id);
                });
            }
            list->addWidget(card);
        }
        if (settings.empty()) list->addWidget(makeLabel(T("This extension declares no setting."), "muted"));
        list->addStretch();
        scroll->setWidget(content);
        layout->addWidget(scroll, 1);
        auto* buttons = new QHBoxLayout;
        buttons->addStretch();
        buttons->addWidget(makeButton(T("Cancel"), {}, nullptr, [&dialog] { dialog.reject(); }));
        buttons->addWidget(makeButton(T("Save"), "save", "primary", [&] {
            for (const auto& writer : writers)
                if (const Status status = writer(); !status) {
                    showError(&dialog, status.error());
                    return;
                }
            dialog.accept();
        }));
        layout->addLayout(buttons);
        if (dialog.exec() == QDialog::Accepted) m_shell.toast(T("Settings saved"));
    }

    void recommend() {
        const IdeExtension* extension = current();
        const QStringList repositories = m_shell.context()->settings.repositories;
        if (!extension || repositories.isEmpty()) {
            m_shell.toast(extension ? T("Add a repository first") : T("Select a row first"), "info");
            return;
        }
        QDialog dialog(m_shell.window());
        dialog.setWindowTitle(T("Recommend to a repository"));
        auto* layout = new QVBoxLayout(&dialog);
        layout->setContentsMargins(22, 20, 22, 18);
        layout->addWidget(makeLabel(T("Adds %1 to .vscode/extensions.json, so that the editor suggests it to the whole team.").arg(extension->name)));
        auto* combo = new QComboBox;
        combo->addItems(repositories);
        layout->addWidget(combo);
        auto* buttons = new QHBoxLayout;
        buttons->addStretch();
        buttons->addWidget(makeButton(T("Cancel"), {}, nullptr, [&dialog] { dialog.reject(); }));
        buttons->addWidget(makeButton(T("Add"), "plus", "primary", [&dialog] { dialog.accept(); }));
        layout->addLayout(buttons);
        if (dialog.exec() == QDialog::Accepted) report(m_shell, m_shell.context()->ide.recommend(combo->currentText(), {extension->id}), T("Recommendation added"));
    }

    std::vector<EditorState> m_states;
    QComboBox* m_editor;
    DataTable* m_table;
    QLabel* m_note;
    GridFlow* m_all;
};

struct ModelsData {
    std::vector<LocalModel> local;
    std::vector<UsageRow> used;
};

class ModelsPage final : public Page {
public:
    explicit ModelsPage(Shell& shell) : Page(shell, T("Models"), T("Models stored on this computer, and hosted models used by your agents.")) {
        auto* local = new Card(T("Installed on this computer"));
        m_local = new DataTable({T("Name"), T("Version"), T("Engine"), T("Installed on"), T("Size"), T("Location")}, 5, T("No local model was found (Ollama, Hugging Face, LM Studio, GGUF files)."));
        local->body()->addWidget(m_local);
        body()->addWidget(local);
        auto* used = new Card(T("Hosted models used by your agents"));
        m_used = new DataTable({T("Model"), T("Sessions"), T("Responses"), T("Total tokens"), T("First use"), T("Last use")}, 0, T("No activity in this period"));
        used->body()->addWidget(m_used);
        body()->addWidget(used);
        auto* offers = new Card(T("Model families of the vendors"));
        const auto context = m_shell.context();
        for (const Provider& provider : context->catalog.providers())
            for (const Product& product : provider.products) {
                if (product.type != ProductType::Model) continue;
                auto* row = new QHBoxLayout;
                auto* image = new QLabel;
                image->setPixmap(logo(provider.logo, 20));
                row->addWidget(image, 0, Qt::AlignTop);
                auto* texts = new QVBoxLayout;
                texts->setSpacing(1);
                texts->addWidget(makeLink(product.name, product.homepage));
                texts->addWidget(makeLabel(product.description, "muted"));
                row->addLayout(texts, 1);
                offers->body()->addLayout(row);
            }
        body()->addWidget(offers);
        body()->addStretch();
    }

protected:
    void reload() override {
        load([](AppContext& context, const TaskContext&) {
            ModelsData loaded;
            loaded.local = ModelInventory(context.paths.home).scan();
            if (const auto index = SessionIndex::open(context.paths.sessionIndexFile()))
                if (auto used = (*index)->usage(UsageGrouping::Model, {})) loaded.used = std::move(*used);
            return loaded;
        }, [this](const ModelsData& loaded) {
            m_local->beginRows();
            for (const LocalModel& model : loaded.local)
                m_local->addRow(model.path, {{model.name}, {model.version}, {model.engine}, {formatTime(model.installedAt), QDateTime::fromString(model.installedAt, Qt::ISODate).toMSecsSinceEpoch()}, {formatBytes(model.sizeBytes), model.sizeBytes}, {model.path}});
            m_local->endRows();
            m_local->fitHeight(2, 12);
            m_used->beginRows();
            for (const UsageRow& row : loaded.used)
                m_used->addRow(row.key, {{row.key.isEmpty() ? T("Unknown") : row.key}, {formatCount(row.sessions), row.sessions}, {formatCount(row.turns), row.turns}, {formatCount(row.usage.total()), row.usage.total()}, {formatTime(row.firstUse), row.firstUse}, {formatTime(row.lastUse), row.lastUse}});
            m_used->endRows();
            m_used->fitHeight(2, 14);
        });
    }

private:
    DataTable *m_local, *m_used;
};

} // namespace

void showProductDialog(Shell& shell, const Product& product) { (new ProductDialog(shell, product))->show(); }
void showLicenseDialog(Shell& shell, const Product& product) { (new LicenseDialog(shell, product))->show(); }

Page* createAgentsPage(Shell& shell) { return new AgentsPage(shell); }
Page* createLicensesPage(Shell& shell) { return new LicensesPage(shell); }
Page* createUpdatesPage(Shell& shell) { return new UpdatesPage(shell); }
Page* createIdePage(Shell& shell) { return new IdePage(shell); }
Page* createModelsPage(Shell& shell) { return new ModelsPage(shell); }

} // namespace aam
