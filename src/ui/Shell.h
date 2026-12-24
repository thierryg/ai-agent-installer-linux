// SPDX-License-Identifier: MIT
/// @file Shell.h
/// @brief What a page may ask from the main window, and the base class of the pages.
#pragma once

#include "app/AppContext.h"
#include "ui/ProgressDialog.h"
#include "ui/Widgets.h"

#include <QScrollArea>

namespace aam {

class Shell {
public:
    virtual ~Shell() = default;
    /// Tasks must copy the pointer: the context is replaced when the settings change.
    [[nodiscard]] virtual std::shared_ptr<AppContext> context() const = 0;
    [[nodiscard]] virtual TaskRunner& tasks() = 0;
    /// Opens @p page; the meaning of @p argument depends on the page.
    virtual void navigate(const QString& page, const QString& argument = {}) = 0;
    /// Short confirmation that needs no answer.
    virtual void toast(const QString& text, const QString& state = QStringLiteral("ok")) = 0;
    /// Saves the preferences and rebuilds the services.
    virtual bool applySettings(const Settings& settings) = 0;
    /// Rebuilds the services after a policy change.
    virtual bool reloadContext() = 0;
    /// Marks the pages as outdated after a change of the computer.
    virtual void invalidate() = 0;
    /// Analyses the computer again.
    /// @param popup Shows the progress pop-up.
    virtual void synchronize(bool popup, std::function<void()> done = {}) = 0;
    /// To be called after the application itself changed files of the agents: they are not reported as external changes.
    virtual void acknowledge() = 0;
    /// The session index now matches the sessions of @p snapshot.
    virtual void sessionsIndexed(const WatchSnapshot& snapshot) = 0;
    [[nodiscard]] virtual const std::optional<SyncReport>& lastSync() const = 0;
    [[nodiscard]] virtual QWidget* window() = 0;
};

/// A page builds its widgets in the constructor and loads its data in reload().
class Page : public QWidget {
public:
    Page(Shell& shell, const QString& title, const QString& subtitle);

    /// Called when the page becomes visible.
    void activate(const QString& argument);
    void invalidate() { m_stale = true; }
    /// Whether the page may be left; asks the user about unsaved changes.
    [[nodiscard]] virtual bool canLeave() { return true; }

protected:
    /// Starts loading the data in a worker thread.
    virtual void reload() {}
    /// Handles the argument of Shell::navigate().
    virtual void open(const QString& argument) { Q_UNUSED(argument) }

    [[nodiscard]] QVBoxLayout* body() const { return m_body; }
    /// Adds a button to the header.
    QPushButton* addAction(const QString& text, const QString& iconName, const char* kind, std::function<void()> action);

    /// Runs @p work with the current context; the result reaches @p done in the interface thread.
    template <typename Work, typename Done>
    void load(Work work, Done done) {
        m_shell.tasks().run(this, [context = m_shell.context(), work = std::move(work)](const TaskContext& task) mutable { return work(*context, task); }, std::move(done));
    }
    /// Same with the progress pop-up, for operations that change something.
    template <typename Work, typename Done>
    void perform(const QString& title, const QString& description, Work work, Done done) {
        ProgressDialog::run(m_shell.tasks(), m_shell.window(), title, description,
                            [context = m_shell.context(), work = std::move(work)](const TaskContext& task) mutable { return work(*context, task); },
                            [owner = QPointer<QWidget>(this), done = std::move(done)](auto value) mutable { if (owner) done(std::move(value)); });
    }
    /// perform() for a Status: shows the error, or @p success and refreshes.
    void performStatus(const QString& title, const QString& description, std::function<Status(AppContext&, const TaskContext&)> work, const QString& success, std::function<void()> then = {});

    Shell& m_shell;

private:
    QVBoxLayout* m_body;
    WrapRow* m_actions;
    bool m_stale{true};
};

/// Reports @p result: error dialog, or toast. @return true on success.
bool report(Shell& shell, const Status& result, const QString& success);
/// Saves @p content where the user chooses.
void saveAs(Shell& shell, const QString& suggestedName, const QString& filter, const QByteArray& content);
/// Name and logo of a product, or of the identifier itself when the catalog does not know it.
[[nodiscard]] QString productName(const Catalog& catalog, const QString& id);
[[nodiscard]] QPixmap productLogo(const Catalog& catalog, const QString& id, int size);
/// Licence mode in words.
[[nodiscard]] QString methodName(const QString& method);
[[nodiscard]] QString severityName(Severity severity);

struct PageInfo {
    const char* id;
    const char* group;
    const char* title; ///< Translation key.
    const char* iconName;
    Page* (*create)(Shell&);
};
/// Every page, in navigation order.
[[nodiscard]] const std::vector<PageInfo>& pageRegistry();

Page* createDashboardPage(Shell& shell);
Page* createEnvironmentPage(Shell& shell);
Page* createAgentsPage(Shell& shell);
Page* createLicensesPage(Shell& shell);
Page* createUpdatesPage(Shell& shell);
Page* createIdePage(Shell& shell);
Page* createModelsPage(Shell& shell);
Page* createSessionsPage(Shell& shell);
Page* createWorkFilesPage(Shell& shell);
Page* createEditorPage(Shell& shell);
Page* createRepositoriesPage(Shell& shell);
Page* createHooksPage(Shell& shell);
Page* createMcpPage(Shell& shell);
Page* createSanityPage(Shell& shell);
Page* createBackupPage(Shell& shell);
Page* createEnterprisePage(Shell& shell);
Page* createSettingsPage(Shell& shell);
Page* createHelpPage(Shell& shell);
Page* createAboutPage(Shell& shell);

/// Installation and licence dialogs shared by several pages.
void showProductDialog(Shell& shell, const Product& product);
void showLicenseDialog(Shell& shell, const Product& product);

} // namespace aam
