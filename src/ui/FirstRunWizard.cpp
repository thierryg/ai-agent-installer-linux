// SPDX-License-Identifier: MIT
#include "ui/FirstRunWizard.h"

#include "platform/Autostart.h"
#include "sessions/SessionIndex.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QFileInfo>
#include <QRadioButton>
#include <QStackedWidget>
#include <QTimer>

namespace aam {

FirstRunWizard::FirstRunWizard(MainWindow& window) : QDialog(&window), m_window(window), m_settings(window.context()->settings) {
    setWindowTitle(QStringLiteral("AI Agent Manager"));
    resize(680, 600);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(34, 30, 34, 24);
    layout->setSpacing(16);
    m_steps = new QStackedWidget;
    layout->addWidget(m_steps, 1);
    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    m_next = makeButton({}, {}, "primary", [this] { next(); });
    m_next->setDefault(true);
    m_next->setMinimumWidth(170);
    buttons->addWidget(m_next);
    layout->addLayout(buttons);
    if (m_settings.profile.isEmpty())
        m_settings.profile = QStringLiteral("individual");
    rebuild(0);
}

int FirstRunWizard::step() const { return m_steps->currentIndex(); }

void FirstRunWizard::rebuild(int step) {
    while (m_steps->count() > 0) {
        QWidget* old = m_steps->widget(0);
        m_steps->removeWidget(old);
        old->deleteLater();
    }
    m_steps->addWidget(welcomeStep());
    m_steps->addWidget(resultStep());
    m_steps->addWidget(preferencesStep());
    m_steps->setCurrentIndex(step);
    m_next->setText(step == 0 ? T("Analyze this computer") : step == 1 ? T("Continue") : T("Finish"));
}

QWidget* FirstRunWizard::welcomeStep() {
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    auto* mark = new QLabel;
    mark->setPixmap(QIcon(findAppData("assets/icons/aam.svg")).pixmap(64, 64));
    layout->addWidget(mark);
    layout->addWidget(makeLabel(T("Welcome to AI Agent Manager"), "pageTitle"));
    layout->addWidget(makeLabel(T("One place to install, configure and follow your AI agents."), "muted"));
    auto* language = new QComboBox;
    language->setAccessibleName(T("Language"));
    for (const Language& item : I18n::languages())
        language->addItem(item.nativeName, item.code);
    language->setCurrentIndex(language->findData(I18n::instance().language()));
    connect(language, &QComboBox::activated, this, [this, language] {
        m_settings.language = language->currentData().toString();
        I18n::instance().setLanguage(m_settings.language);
        // The combo box belongs to the page that is rebuilt.
        QTimer::singleShot(0, this, [this] { rebuild(0); });
    });
    layout->addWidget(language, 0, Qt::AlignLeft);
    layout->addSpacing(8);
    layout->addWidget(makeLabel(T("How will you use it?"), "sectionTitle"));
    m_profile = new QButtonGroup(page);
    const auto choice = [&](const QString& id, const QString& title, const QString& text) {
        auto* card = new Card;
        auto* radio = new QRadioButton(title);
        radio->setProperty("profile", id);
        radio->setChecked(id == m_settings.profile);
        connect(radio, &QRadioButton::toggled, this, [this, id](bool on) { if (on) m_settings.profile = id; });
        m_profile->addButton(radio);
        card->body()->addWidget(radio);
        auto* note = makeLabel(text, "muted");
        note->setContentsMargins(26, 0, 0, 0);
        card->body()->addWidget(note);
        layout->addWidget(card);
    };
    choice("individual", T("Individual"), T("My own computer and my own accounts."));
    choice("enterprise", T("Enterprise"), T("A managed computer: proxy, private certificates, rules of the organization and audit journal come first."));
    layout->addStretch();
    layout->addWidget(makeLabel(T("The next step looks at what is already installed, for every agent. It is read-only and nothing leaves this computer."), "muted"));
    return page;
}

QWidget* FirstRunWizard::resultStep() {
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* page = new QWidget;
    page->setObjectName(QStringLiteral("pageBody"));
    m_result = new QVBoxLayout(page);
    m_result->setContentsMargins(0, 0, 8, 0);
    m_result->setSpacing(12);
    scroll->setWidget(page);
    return scroll;
}

void FirstRunWizard::showResult(const QStringList& repositories) {
    clearLayout(m_result);
    m_result->addWidget(makeLabel(T("Here is what was found"), "pageTitle"));
    const Inventory inventory = m_window.lastSync() ? m_window.lastSync()->current : Inventory{};
    auto* tiles = new GridFlow(130);
    const auto tile = [&](const QString& name, const char* category) { tiles->addWidget(new StatTile(name, formatCount(static_cast<qint64>(inventory.of(QLatin1String(category)).size())))); };
    tile(T("Agents"), "agent");
    tile(T("Code editors"), "editor");
    tile(T("Skills"), "skill");
    tile(T("Local models"), "model");
    m_result->addLayout(tiles);
    const Catalog& catalog = m_window.context()->catalog;
    auto* agents = new Card(T("Agents"));
    for (const InventoryItem& item : inventory.of("agent")) {
        auto* row = new QHBoxLayout;
        auto* image = new QLabel;
        image->setPixmap(productLogo(catalog, item.id, 22));
        row->addWidget(image);
        row->addWidget(makeLabel(item.name + u' ' + item.version), 1);
        row->addWidget(makeBadge(item.source.isEmpty() ? T("Unknown") : item.source, "neutral"));
        agents->body()->addLayout(row);
    }
    if (inventory.of("agent").empty())
        agents->body()->addWidget(makeLabel(T("No agent yet: you can install one from the \"Agents and products\" page."), "muted"));
    m_result->addWidget(agents);
    m_repositories = nullptr;
    if (!repositories.isEmpty()) {
        auto* card = new Card(T("Repositories to follow"));
        card->body()->addWidget(makeLabel(T("Your agents already worked in these repositories."), "muted"));
        m_repositories = new DataTable({T("Repository")}, 0, {});
        m_repositories->beginRows();
        for (const QString& path : repositories)
            m_repositories->addRow(path, {{path}});
        m_repositories->endRows();
        for (int i = 0; i < m_repositories->rowCount(); ++i)
            m_repositories->setCheckable(i, i < 10);
        m_repositories->fitHeight(2, 8);
        card->body()->addWidget(m_repositories);
        m_result->addWidget(card);
    }
    m_result->addStretch();
}

QWidget* FirstRunWizard::preferencesStep() {
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    layout->addWidget(makeLabel(T("Last choices"), "pageTitle"));
    const auto option = [&](const QString& title, const QString& text, bool checked) {
        auto* card = new Card;
        auto* box = new QCheckBox(title);
        box->setChecked(checked);
        card->body()->addWidget(box);
        auto* note = makeLabel(text, "muted");
        note->setContentsMargins(26, 0, 0, 0);
        card->body()->addWidget(note);
        layout->addWidget(card);
        return box;
    };
    m_autostart = option(T("Start with the desktop session"), T("The icon stays in the notification area."), autostart::isEnabled(QFileInfo(m_window.context()->paths.config).absolutePath()));
    m_updates = option(T("Look for updates automatically"), T("Only the official registries are contacted."), m_settings.updateChecksEnabled);
    m_notifications = option(T("Show notifications"), T("One notification per new version."), m_settings.notificationsEnabled);
    layout->addStretch();
    layout->addWidget(makeLabel(T("Everything can be changed later in the settings."), "muted"));
    return page;
}

void FirstRunWizard::next() {
    if (step() == 0) {
        m_window.synchronize(true, [this] {
            if (!m_window.lastSync()) // Cancelled or failed: stay on this step.
                return;
            m_window.tasks().run(this, [context = m_window.context()](const TaskContext&) {
                const auto index = SessionIndex::open(context->paths.sessionIndexFile());
                return index ? context->discovery.suggestRepositories(**index) : QStringList();
            }, [this](const QStringList& repositories) {
                rebuild(1);
                showResult(repositories);
            });
        });
        return;
    }
    if (step() == 1) {
        if (m_repositories)
            for (const QVariant& id : m_repositories->checkedIds())
                if (!m_settings.repositories.contains(id.toString()))
                    m_settings.repositories << id.toString();
        m_steps->setCurrentIndex(2);
        m_next->setText(T("Finish"));
        return;
    }
    m_settings.updateChecksEnabled = m_updates->isChecked();
    m_settings.notificationsEnabled = m_notifications->isChecked();
    const QString configHome = QFileInfo(m_window.context()->paths.config).absolutePath();
    if (m_autostart->isChecked() != autostart::isEnabled(configHome))
        report(m_window, autostart::setEnabled(configHome, QCoreApplication::applicationFilePath(), m_autostart->isChecked()), {});
    if (!m_window.applySettings(m_settings))
        return;
    if (m_settings.profile == u"enterprise")
        m_window.navigate("settings"); // Proxy and certificates are usually needed first.
    accept();
}

} // namespace aam
