// SPDX-License-Identifier: MIT
#include "ui/MainWindow.h"

#include "core/Logger.h"
#include "platform/Browser.h"
#include "sessions/SessionIndex.h"

#include <QApplication>
#include <QCloseEvent>
#include <QMenu>
#include <QPainter>
#include <QProgressBar>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QShortcut>
#include <QStackedWidget>
#include <QToolButton>
#include <array>

namespace aam {
namespace {

constexpr auto kWatchInterval = std::chrono::seconds(20);
constexpr int kCompactBelow = 980; ///< Window width under which the sidebar shows only icons.

/// Analysis of the computer followed by the session index.
struct SyncResult {
    Result<SyncReport> report;
    std::optional<Error> indexError;
    WatchSnapshot files; ///< Taken before the analysis: what changes meanwhile is reported afterwards.
};

/// Pages that show the files of @p key.
QStringList pagesOf(const WatchKey& key) {
    QStringList pages;
    switch (key.area) {
    case WatchArea::Agents: pages = {"agents", "dashboard", "environment"}; break;
    case WatchArea::Editors: pages = {"ide", "environment"}; break;
    case WatchArea::Models: pages = {"models", "dashboard", "environment"}; break;
    case WatchArea::Sessions: pages = {"sessions", "dashboard"}; break;
    case WatchArea::Documents: pages = {"editor", "environment"}; break;
    case WatchArea::Hooks: pages = {"hooks", "editor", "environment"}; break;
    case WatchArea::Mcp: pages = {"mcp", "editor", "environment"}; break;
    }
    if (!key.scope.isEmpty())
        pages << QStringLiteral("repositories");
    return pages;
}

/// "2 new, 1 modified"
QString countChanges(const std::vector<WatchChange>& changes, const std::function<bool(const WatchKey&)>& matches) {
    std::array<int, 3> counts{};
    for (const WatchChange& change : changes)
        if (matches(change.key))
            ++counts[static_cast<std::size_t>(change.kind)];
    QStringList parts;
    if (counts[0] > 0) parts << T("%1 new").arg(counts[0]);
    if (counts[1] > 0) parts << T("%1 modified").arg(counts[1]);
    if (counts[2] > 0) parts << T("%1 removed").arg(counts[2]);
    return parts.join(QStringLiteral(", "));
}

/// The icon of a page whose files changed carries a dot, also visible in the compact sidebar.
QIcon withDot(const QIcon& base) {
    QPixmap pixmap = base.pixmap(20, 20);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(Theme::current().sidebar, 1.5));
    painter.setBrush(Theme::current().warning);
    painter.drawEllipse(QRectF(12, 0.5, 7.5, 7.5));
    return QIcon(pixmap);
}

} // namespace

MainWindow::MainWindow(std::shared_ptr<AppContext> context) : m_context(std::move(context)) {
    setWindowIcon(QIcon(findAppData("assets/icons/aam.svg")));
    setMinimumSize(560, 480);
    resize(1240, 820);
    m_toastTimer.setSingleShot(true);
    qApp->installEventFilter(this);
    for (const char* scheme : {"http", "https"}) QDesktopServices::setUrlHandler(QLatin1String(scheme), this, "openLink");
    connect(&m_toastTimer, &QTimer::timeout, this, [this] { if (m_toast) m_toast->hide(); });
    connect(&m_watchTimer, &QTimer::timeout, this, [this] { checkChanges(); });
    connect(&m_updateTimer, &QTimer::timeout, this, [this] { checkUpdates(); });
    connect(new QShortcut(QKeySequence::HelpContents, this), &QShortcut::activated, this, [this] { navigate("help", m_current); });
    connect(new QShortcut(QKeySequence::Refresh, this), &QShortcut::activated, this, [this] { synchronize(true); });
    connect(&m_tasks, &TaskRunner::busyChanged, this, [this](bool busy) { if (m_busy) m_busy->setRange(0, busy ? 0 : 1); });
    I18n::instance().setLanguage(m_context->settings.language);
    Theme::apply(*qApp, m_context->settings.theme);
    buildInterface();
    buildTray();
}

void MainWindow::buildInterface() {
    m_pages.clear();
    m_navigation.clear();
    m_wideOnly.clear();
    setWindowTitle(QStringLiteral("AI Agent Manager"));
    auto* root = new QWidget;
    auto* layout = new QHBoxLayout(root);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_sidebar = new QFrame;
    m_sidebar->setObjectName(QStringLiteral("sidebar"));
    auto* outer = new QVBoxLayout(m_sidebar);
    outer->setContentsMargins(0, 14, 0, 8);
    outer->setSpacing(6);
    auto* brand = new QHBoxLayout;
    brand->setContentsMargins(16, 0, 10, 6);
    auto* mark = new QLabel;
    mark->setPixmap(windowIcon().pixmap(28, 28));
    brand->addWidget(mark);
    auto* name = makeLabel(QStringLiteral("AI Agent Manager"), "brand");
    name->setWordWrap(false);
    brand->addWidget(name, 1);
    m_wideOnly.push_back(name);
    outer->addLayout(brand);
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet(QStringLiteral("QScrollArea, #navigation { background: transparent; }"));
    auto* list = new QWidget;
    list->setObjectName(QStringLiteral("navigation"));
    auto* column = new QVBoxLayout(list);
    column->setContentsMargins(10, 0, 10, 0);
    column->setSpacing(2);
    m_stack = new QStackedWidget;
    QString group;
    std::vector<PageInfo> pages = pageRegistry();
    if (m_context->settings.profile == u"enterprise") {
        // The rules of the organization come first on a managed computer.
        const auto policy = std::ranges::find(pages, QLatin1String("enterprise"), [](const PageInfo& p) { return QLatin1String(p.id); });
        policy->group = "Overview";
        std::rotate(pages.begin() + 2, policy, policy + 1);
    }
    for (const PageInfo& info : pages) {
        if (group != QLatin1String(info.group)) {
            group = QLatin1String(info.group);
            auto* title = makeLabel(T(info.group), "navGroup");
            column->addWidget(title);
            m_wideOnly.push_back(title);
        }
        auto* button = new QToolButton;
        button->setText(u' ' + T(info.title));
        button->setToolTip(T(info.title));
        button->setIcon(icon(QLatin1String(info.iconName), Theme::current().muted));
        button->setIconSize({20, 20});
        button->setCheckable(true);
        button->setCursor(Qt::PointingHandCursor);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        button->setFocusPolicy(Qt::StrongFocus);
        const QString id = QLatin1String(info.id);
        connect(button, &QToolButton::clicked, this, [this, id] { navigate(id); });
        column->addWidget(button);
        m_navigation.insert(id, button);
    }
    column->addStretch();
    scroll->setWidget(list);
    outer->addWidget(scroll, 1);
    m_busy = new QProgressBar;
    m_busy->setTextVisible(false);
    m_busy->setRange(0, m_tasks.isBusy() ? 0 : 1);
    m_busy->setFixedHeight(3);
    m_busy->setStyleSheet(QStringLiteral("QProgressBar { min-height: 3px; max-height: 3px; border-radius: 0; background: transparent; }"));
    outer->addWidget(m_busy);
    layout->addWidget(m_sidebar);
    auto* content = new QVBoxLayout;
    content->setSpacing(0);
    m_banner = new QFrame;
    m_banner->setObjectName(QStringLiteral("changes"));
    auto* row = new QHBoxLayout(m_banner);
    row->setContentsMargins(26, 8, 16, 8);
    m_bannerText = makeLabel({});
    m_bannerText->setTextFormat(Qt::PlainText);
    row->addWidget(m_bannerText, 1);
    row->addWidget(makeButton(T("Resync"), "refresh-cw", "primary", [this] { synchronize(true); }));
    row->addWidget(makeButton(T("Later"), {}, "quiet", [this] {
        m_offerResync = false;
        m_dismissed = m_changes;
        showChanges();
    }));
    content->addWidget(m_banner);
    content->addWidget(m_stack, 1);
    layout->addLayout(content, 1);

    m_toast = new QFrame(root);
    m_toast->setObjectName(QStringLiteral("toast"));
    auto* message = new QHBoxLayout(m_toast);
    message->setContentsMargins(16, 10, 18, 10);
    message->addWidget(new QLabel);
    message->addWidget(new QLabel);
    m_toast->hide();
    setCentralWidget(root);
    m_compact = width() >= kCompactBelow; // Forces the first call to apply.
    setCompact(!m_compact);
    showChanges();
}

void MainWindow::setCompact(bool compact) {
    if (m_compact == compact)
        return;
    m_compact = compact;
    m_sidebar->setFixedWidth(compact ? 64 : 264);
    for (QWidget* widget : m_wideOnly)
        widget->setVisible(!compact);
    for (QToolButton* button : std::as_const(m_navigation))
        button->setToolButtonStyle(compact ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
}

void MainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    if (m_sidebar)
        setCompact(width() < kCompactBelow);
}

void MainWindow::navigate(const QString& requested, const QString& argument) {
    const auto info = std::ranges::find(pageRegistry(), requested, [](const PageInfo& p) { return QString::fromLatin1(p.id); });
    if (info == pageRegistry().end())
        return;
    if (Page* current = m_pages.value(m_current); current && requested != m_current && !current->canLeave()) {
        m_navigation[requested]->setChecked(false);
        return;
    }
    Page*& page = m_pages[requested];
    if (!page) {
        page = info->create(*this);
        m_stack->addWidget(page);
    }
    m_current = requested;
    updateNavigation();
    m_stack->setCurrentWidget(page);
    page->activate(argument);
}

void MainWindow::toast(const QString& text, const QString& state) {
    auto* layout = static_cast<QHBoxLayout*>(m_toast->layout());
    auto* mark = static_cast<QLabel*>(layout->itemAt(0)->widget());
    auto* label = static_cast<QLabel*>(layout->itemAt(1)->widget());
    const Theme& theme = Theme::current();
    mark->setPixmap(icon(state == u"ok" ? "circle-check" : state == u"info" ? "info" : "triangle-alert", theme.window).pixmap(20, 20));
    label->setTextFormat(Qt::PlainText);
    label->setText(text);
    label->setWordWrap(label->fontMetrics().horizontalAdvance(text) > width() - 200);
    m_toast->setMaximumWidth(width() - 60);
    m_toast->adjustSize();
    QWidget* root = centralWidget();
    m_toast->move((root->width() + m_sidebar->width() - m_toast->width()) / 2, root->height() - m_toast->height() - 24);
    m_toast->raise();
    m_toast->show();
    m_toastTimer.start(state == u"ok" ? 3500 : 6000);
}

void MainWindow::openLink(const QUrl& url) {
    if (const QString& browser = m_context->settings.browser; !browser.isEmpty()) {
        const auto command = BrowserLauncher(m_context->runner).command(url, browser);
        if (command && TerminalLauncher::launchDetached(*command)) return;
    }
    // Inside a handler, Qt gives the link to the desktop instead of calling the handler again.
    QDesktopServices::openUrl(url);
}

bool MainWindow::applySettings(const Settings& settings) {
    if (const Status status = settings.save(m_context->paths.settingsFile()); !status) {
        showError(this, status.error());
        return false;
    }
    return reloadContext();
}

bool MainWindow::reloadContext() {
    auto context = AppContext::create(m_context->paths);
    if (!context) {
        showError(this, context.error());
        return false;
    }
    m_context = std::move(*context);
    I18n::instance().setLanguage(m_context->settings.language);
    Theme::apply(*qApp, m_context->settings.theme);
    // The caller is often a widget of the interface that is about to be replaced.
    const QString page = m_current;
    m_current.clear();
    QWidget* old = takeCentralWidget();
    old->hide();
    old->deleteLater();
    buildInterface();
    if (!page.isEmpty())
        navigate(page);
    fillTrayMenu();
    if (m_updateTimer.isActive())
        m_updateTimer.start(std::chrono::hours(m_context->settings.updateIntervalHours));
    acknowledge(); // The followed repositories may have changed.
    return true;
}

bool MainWindow::eventFilter(QObject* object, QEvent* event) {
    if (event->type() == QEvent::Wheel || event->type() == QEvent::Polish) {
        if (qobject_cast<QComboBox*>(object) || qobject_cast<QAbstractSpinBox*>(object)) {
            if (event->type() == QEvent::Wheel) {
                event->ignore(); // Qt then offers the event to the parent.
                return true;
            }
            static_cast<QWidget*>(object)->setFocusPolicy(Qt::StrongFocus); // Not by the wheel.
        }
    }
    return QMainWindow::eventFilter(object, event);
}

void MainWindow::invalidate() {
    for (Page* page : std::as_const(m_pages))
        page->invalidate();
}

void MainWindow::synchronize(bool popup, std::function<void()> done) {
    if (m_synchronizing) {
        toast(T("The analysis is already running"), "info");
        return;
    }
    m_synchronizing = true;
    const auto work = [context = m_context](const TaskContext& task) {
        WatchSnapshot files = context->watcher.capture(context->settings.repositories);
        SyncResult result{context->discovery.synchronize(context->settings.repositories, task.scaled(0, 40)), {}, std::move(files)};
        if (!result.report)
            return result;
        task.report(T("Reading the sessions…"));
        const auto index = SessionIndex::open(context->paths.sessionIndexFile());
        if (!index) {
            result.indexError = index.error();
        } else if (const auto refreshed = (*index)->refresh(context->catalog, context->paths.home, task.scaled(40, 100)); !refreshed) {
            result.indexError = refreshed.error();
        } else {
            for (const QString& warning : refreshed->warnings)
                logWarning("sessions", warning);
        }
        return result;
    };
    const auto finished = [this, done = std::move(done), popup](SyncResult result) {
        m_synchronizing = false;
        if (result.report) {
            m_sync = std::move(*result.report);
            if (!m_sync->changes.empty())
                logInfo("discovery", QStringLiteral("%1 changes made outside the application").arg(m_sync->changes.size()));
            m_seen = result.files;
            if (result.indexError) // The sessions still have to be read.
                result.files.replaceArea(WatchArea::Sessions, m_baseline.value_or(WatchSnapshot{}));
            m_offerResync = false;
            setBaseline(std::move(result.files));
        } else if (popup) {
            showError(this, result.report.error());
        } else {
            logWarning("discovery", result.report.error().describe());
        }
        if (result.indexError && result.indexError->code != ErrorCode::Cancelled)
            toast(result.indexError->message, "warning");
        invalidate();
        fillTrayMenu();
        if (Page* page = m_pages.value(m_current); page && isVisible())
            page->activate({});
        if (done)
            done();
    };
    if (popup)
        ProgressDialog::run(m_tasks, QApplication::activeWindow() ? QApplication::activeWindow() : this, T("Analyzing this computer"), T("Looking for agents, editors, models, settings and past sessions. Nothing is modified."), work, finished);
    else
        m_tasks.run(this, work, finished);
}

void MainWindow::start() {
    if (!m_baseline)
        m_baseline = m_context->watcher.load();
    if (!m_sync) {
        if (auto inventory = m_context->discovery.lastInventory()) {
            // Show the last known state at once, and let the user decide when to read the files again.
            m_sync = SyncReport{false, std::move(*inventory), {}};
            m_offerResync = true;
            showChanges();
            invalidate();
            fillTrayMenu();
            if (Page* page = m_pages.value(m_current); page && isVisible())
                page->activate({});
        } else {
            synchronize(false);
        }
    }
    checkChanges();
    m_watchTimer.start(kWatchInterval);
    QTimer::singleShot(20'000, this, [this] { checkUpdates(); });
    m_updateTimer.start(std::chrono::hours(m_context->settings.updateIntervalHours));
}

void MainWindow::checkChanges() {
    if (!m_baseline || m_checking || m_synchronizing || !isVisible() || isMinimized())
        return;
    m_checking = true;
    m_watchTasks.run(this, [context = m_context](const TaskContext&) { return context->watcher.capture(context->settings.repositories); },
                     [this, generation = m_watchGeneration, started = QDateTime::currentMSecsSinceEpoch()](WatchSnapshot files) {
        m_checking = false;
        // Repositories on a network share answer slowly: spend at most 5 % of the time on them.
        const auto elapsed = std::chrono::milliseconds(std::max<qint64>(0, QDateTime::currentMSecsSinceEpoch() - started));
        m_watchTimer.setInterval(std::max<std::chrono::milliseconds>(kWatchInterval, 20 * elapsed));
        if (generation != m_watchGeneration)
            return;
        m_changes = ChangeWatcher::compare(*m_baseline, files, QDateTime::currentMSecsSinceEpoch());
        m_seen = std::move(files);
        showChanges();
    });
}

void MainWindow::setBaseline(WatchSnapshot snapshot) {
    ++m_watchGeneration;
    if (const Status status = m_context->watcher.save(snapshot); !status)
        logWarning("watcher", status.error().describe());
    if (!m_seen)
        m_seen = snapshot;
    m_baseline = std::move(snapshot);
    m_changes = ChangeWatcher::compare(*m_baseline, *m_seen, QDateTime::currentMSecsSinceEpoch());
    showChanges();
}

void MainWindow::acknowledge() {
    if (!m_baseline || !m_seen)
        return;
    const int generation = ++m_watchGeneration;
    m_watchTasks.run(this, [context = m_context](const TaskContext&) { return context->watcher.capture(context->settings.repositories); },
                     [this, generation](WatchSnapshot files) {
        if (generation != m_watchGeneration)
            return; // A later call or analysis covers this one.
        WatchSnapshot baseline = *m_baseline;
        baseline.absorb(*m_seen, files);
        m_seen = std::move(files);
        setBaseline(std::move(baseline));
    });
}

void MainWindow::sessionsIndexed(const WatchSnapshot& snapshot) {
    if (!m_baseline)
        return;
    WatchSnapshot baseline = *m_baseline;
    baseline.replaceArea(WatchArea::Sessions, snapshot);
    if (m_seen)
        m_seen->replaceArea(WatchArea::Sessions, snapshot);
    setBaseline(std::move(baseline));
}

QString MainWindow::changeSummary(const QString& page) const {
    return countChanges(m_changes, [&page](const WatchKey& key) { return pagesOf(key).contains(page); });
}

void MainWindow::updateNavigation() {
    for (const PageInfo& info : pageRegistry()) {
        const QString id = QLatin1String(info.id);
        const QString summary = changeSummary(id);
        const QIcon image = icon(QLatin1String(info.iconName), id == m_current ? Theme::current().accent : Theme::current().muted);
        QToolButton* button = m_navigation[id];
        button->setChecked(id == m_current);
        button->setIcon(summary.isEmpty() ? image : withDot(image));
        button->setToolTip(summary.isEmpty() ? T(info.title) : T(info.title) + u'\n' + summary);
    }
}

void MainWindow::showChanges() {
    updateNavigation();
    m_banner->setVisible(m_offerResync || (!m_changes.empty() && m_changes != m_dismissed));
    if (m_banner->isHidden())
        return;
    static constexpr std::pair<WatchArea, const char*> areas[] = {
        {WatchArea::Agents, "agents"}, {WatchArea::Editors, "ide"}, {WatchArea::Models, "models"}, {WatchArea::Sessions, "sessions"},
        {WatchArea::Documents, "editor"}, {WatchArea::Hooks, "hooks"}, {WatchArea::Mcp, "mcp"}};
    QStringList parts;
    for (const auto& [area, page] : areas) {
        const QString count = countChanges(m_changes, [wanted = area](const WatchKey& key) { return key.area == wanted; });
        const auto info = std::ranges::find(pageRegistry(), QLatin1String(page), [](const PageInfo& p) { return QLatin1String(p.id); });
        if (!count.isEmpty())
            parts << QStringLiteral("%1: %2").arg(T(info->title), count);
    }
    QString text = parts.isEmpty() ? T("Resync to read what your agents changed since the last analysis?") : T("Files changed since the last analysis.") + u'\n' + parts.join(QStringLiteral("  ·  "));
    if (m_offerResync && m_sync)
        text += u'\n' + T("Last analysis: %1").arg(formatTime(m_sync->current.takenAt));
    m_bannerText->setText(text);
    QStringList names;
    for (const WatchChange& change : m_changes) {
        if (names.size() == 15) {
            names << QStringLiteral("…");
            break;
        }
        names << change.key.name;
    }
    m_bannerText->setToolTip(names.isEmpty() ? QString() : "<p style='white-space:pre'>" + names.join(u'\n').toHtmlEscaped() + "</p>");
}

void MainWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    if (m_watchTimer.isActive())
        checkChanges();
}

void MainWindow::checkUpdates() {
    if (!m_context->settings.updateChecksEnabled)
        return;
    m_tasks.run(this, [context = m_context](const TaskContext& task) {
        std::vector<UpdateInfo> updates;
        for (const Product* product : context->catalog.installable()) {
            const auto status = context->agents.status(*product);
            if (task.isCancelled() || !status || !status->installed)
                continue;
            if (const auto info = context->updates.check(*product, task); info && info->updateAvailable)
                updates.push_back(*info);
        }
        return updates;
    }, [this](const std::vector<UpdateInfo>& updates) {
        QStringList names;
        for (const UpdateInfo& info : updates) {
            // One notification per version, not one per check.
            const QString key = info.productId + u'@' + info.available;
            if (m_notifiedVersions.contains(key))
                continue;
            m_notifiedVersions << key;
            names << productName(m_context->catalog, info.productId) + u' ' + info.available;
        }
        if (m_tray)
            m_tray->setIcon(QIcon(findAppData(updates.empty() ? "assets/icons/aam.svg" : "assets/icons/aam-attention.svg")));
        if (!names.isEmpty())
            notify(T("Updates available"), names.join(", "), "updates");
    });
}

void MainWindow::notify(const QString& title, const QString& text, const QString& page) {
    if (!m_context->settings.notificationsEnabled || !m_tray)
        return;
    m_notifiedPage = page;
    m_tray->showMessage(title, text, windowIcon(), 10'000);
}

void MainWindow::buildTray() {
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;
    m_tray = new QSystemTrayIcon(windowIcon(), this);
    m_tray->setToolTip(QStringLiteral("AI Agent Manager"));
    m_trayMenu = std::make_unique<QMenu>();
    m_tray->setContextMenu(m_trayMenu.get());
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
            present();
    });
    connect(m_tray, &QSystemTrayIcon::messageClicked, this, [this] {
        present();
        if (!m_notifiedPage.isEmpty())
            navigate(m_notifiedPage);
    });
    fillTrayMenu();
    m_tray->show();
}

void MainWindow::fillTrayMenu() {
    if (!m_trayMenu)
        return;
    m_trayMenu->clear();
    const auto page = [this](const QString& text, const char* id) {
        m_trayMenu->addAction(text, this, [this, id] {
            present();
            navigate(QLatin1String(id));
        });
    };
    page(T("Open"), "dashboard");
    m_trayMenu->addSeparator();
    if (m_sync) {
        auto* agents = m_trayMenu->addMenu(T("Start an agent"));
        for (const InventoryItem& item : m_sync->current.of("agent")) {
            const Product* product = m_context->catalog.product(item.id);
            if (!product || product->type != ProductType::Cli)
                continue;
            agents->addAction(QIcon(productLogo(m_context->catalog, item.id, 18)), product->name, this, [this, id = item.id] {
                if (const Status status = m_context->resume.openAgent(id, m_context->paths.home, {}, m_context->terminal, m_context->system.desktop); !status) {
                    present();
                    showError(this, status.error());
                }
            });
        }
        agents->setEnabled(!agents->isEmpty());
    }
    page(T("Sessions"), "sessions");
    page(T("Updates"), "updates");
    page(T("Health check"), "sanity");
    m_trayMenu->addAction(T("Analyze again"), this, [this] {
        present();
        synchronize(true);
    });
    m_trayMenu->addSeparator();
    page(T("Settings"), "settings");
    page(T("Help"), "help");
    page(T("About"), "about");
    m_trayMenu->addSeparator();
    m_trayMenu->addAction(T("Quit"), qApp, [this] {
        if (Page* current = m_pages.value(m_current); current && !current->canLeave())
            return;
        QApplication::quit();
    });
}

void MainWindow::present() {
    if (m_current.isEmpty())
        navigate("dashboard");
    setWindowState(windowState() & ~Qt::WindowMinimized);
    show();
    raise();
    activateWindow();
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (Page* current = m_pages.value(m_current); current && !current->canLeave()) {
        event->ignore();
        return;
    }
    event->accept();
    // Without a tray icon, a hidden window could not be reached again.
    if (!m_tray)
        QApplication::quit();
}

} // namespace aam
