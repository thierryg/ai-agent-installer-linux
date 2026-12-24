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
    const std::optional<SyncReport>& lastSync() const override { return m_sync; }
    QWidget* window() override { return this; }

protected:
    /// The wheel scrolls the page: it never changes a drop-down list or a number under the pointer.
    bool eventFilter(QObject* object, QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void buildInterface();
    void buildTray();
    void fillTrayMenu();
    void setCompact(bool compact);
    void checkUpdates();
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
    QSystemTrayIcon* m_tray{nullptr};
    std::unique_ptr<QMenu> m_trayMenu;
    QString m_notifiedPage;
    QStringList m_notifiedVersions;
    bool m_compact{false};
    bool m_synchronizing{false};
    TaskRunner m_tasks; ///< Last member: its destructor waits for the workers.
};

} // namespace aam
