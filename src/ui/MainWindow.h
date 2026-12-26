// SPDX-License-Identifier: MIT
/// @file MainWindow.h
/// @brief Main window: navigation, services and tray icon.
#pragma once

#include "ui/Shell.h"

#include <QHash>
#include <QMainWindow>
#include <QMenu>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QUrl>

class QProgressBar;
class QStackedWidget;
class QToolButton;

namespace aam {

class MainWindow final : public QMainWindow, public Shell {
    Q_OBJECT
public:
    explicit MainWindow(std::shared_ptr<AppContext> context);

    /// Starts the periodic work: analysis of the computer and update checks.
    void start();
    /// Shows the window in front of the others.
    void present();
    [[nodiscard]] bool hasTray() const { return m_tray != nullptr; }
    [[nodiscard]] QString currentPage() const { return m_current; }

    std::shared_ptr<AppContext> context() const override { return m_context; }
    TaskRunner& tasks() override { return m_tasks; }
    void navigate(const QString& page, const QString& argument = {}) override;
    void toast(const QString& text, const QString& state = QStringLiteral("ok")) override;
    bool applySettings(const Settings& settings) override;
    bool reloadContext() override;
    void invalidate() override;
    void synchronize(bool popup, std::function<void()> done = {}) override;
    void acknowledge() override;
    void sessionsIndexed(const WatchSnapshot& snapshot) override;
    /// Looks for files changed since the last analysis, and shows them above the page.
    void checkChanges();
    [[nodiscard]] const std::vector<WatchChange>& changes() const { return m_changes; }
    const std::optional<SyncReport>& lastSync() const override { return m_sync; }
    QWidget* window() override { return this; }

public slots:
    /// Receives every web link of the application, and opens it in the browser of the settings.
    void openLink(const QUrl& url);

protected:
    /// The wheel scrolls the page: it never changes a drop-down list or a number under the pointer.
    bool eventFilter(QObject* object, QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void buildInterface();
    void buildTray();
    void fillTrayMenu();
    void setCompact(bool compact);
    void checkUpdates();
    /// @param snapshot State of the files that the interface now reflects.
    void setBaseline(WatchSnapshot snapshot);
    /// Shows m_changes in the banner and in the sidebar.
    void showChanges();
    [[nodiscard]] QString changeSummary(const QString& page) const;
    void updateNavigation();
    void notify(const QString& title, const QString& text, const QString& page);

    std::shared_ptr<AppContext> m_context;
    std::optional<SyncReport> m_sync;
    QHash<QString, Page*> m_pages;
    QHash<QString, QToolButton*> m_navigation;
    QString m_current;
    QStackedWidget* m_stack{nullptr};
    QWidget* m_sidebar{nullptr};
    std::vector<QWidget*> m_wideOnly;
    QProgressBar* m_busy{nullptr};
    QFrame* m_toast{nullptr};
    QTimer m_toastTimer;
    QTimer m_updateTimer;
    QTimer m_watchTimer;
    QFrame* m_banner{nullptr};
    QLabel* m_bannerText{nullptr};
    std::optional<WatchSnapshot> m_baseline; ///< Files at the last analysis.
    std::optional<WatchSnapshot> m_seen;     ///< Files at the last check.
    std::vector<WatchChange> m_changes;
    std::vector<WatchChange> m_dismissed;    ///< Changes for which the user chose "Later".
    int m_watchGeneration{0};                ///< A check started before a new baseline is dropped.
    bool m_checking{false};
    bool m_offerResync{false};               ///< At each launch, even without a change.
    QSystemTrayIcon* m_tray{nullptr};
    std::unique_ptr<QMenu> m_trayMenu;
    QString m_notifiedPage;
    QStringList m_notifiedVersions;
    bool m_compact{false};
    bool m_synchronizing{false};
    TaskRunner m_watchTasks; ///< Apart, so that the checks do not animate the activity bar.
    TaskRunner m_tasks; ///< Last members: their destructors wait for the workers.
};

} // namespace aam
