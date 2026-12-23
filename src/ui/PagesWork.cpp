// SPDX-License-Identifier: MIT
/// @file PagesWork.cpp
/// @brief Session explorer and document editor.
#include "ui/Shell.h"

#include "core/FileUtil.h"
#include "editor/DocumentStore.h"
#include "sessions/SessionIndex.h"

#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDateEdit>
#include <QDesktopServices>
#include <QDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGuiApplication>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QSplitter>
#include <QSyntaxHighlighter>
#include <QTabWidget>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTreeWidget>
#include <QUrl>

namespace aam {
namespace {

struct SessionPageData {
    Result<std::vector<SessionSummary>> sessions;
    QStringList directories, models, efforts, products;
};

class SessionsPage final : public Page {
public:
    explicit SessionsPage(Shell& shell) : Page(shell, T("Sessions"), T("Search every past conversation of your agents, inspect it and resume it.")) {
        auto* filters = new WrapRow;
        m_text = new QLineEdit;
        m_text->setPlaceholderText(T("Search in the conversations, or paste a session ID…"));
        m_text->setClearButtonEnabled(true);
        m_text->setMinimumWidth(320);
        filters->addWidget(m_text);
        const auto combo = [&](const QString& name) {
            auto* box = new QComboBox;
            box->setAccessibleName(name);
            box->addItem(name, QString());
            box->setMaximumWidth(230);
            filters->addWidget(box);
            connect(box, &QComboBox::activated, this, [this] { search(); });
            return box;
        };
        m_product = combo(T("All agents"));
        m_directory = combo(T("All directories"));
        m_model = combo(T("All models"));
        m_effort = combo(T("All efforts"));
        m_dates = new QCheckBox(T("From"));
        m_from = new QDateEdit(QDate::currentDate().addMonths(-1));
        m_to = new QDateEdit(QDate::currentDate());
        for (QDateEdit* edit : {m_from, m_to}) {
            edit->setCalendarPopup(true);
            edit->setMinimumWidth(150);
            edit->setEnabled(false);
            edit->setLocale(I18n::instance().locale());
            connect(edit, &QDateEdit::dateChanged, this, [this] { search(); });
        }
        filters->addWidget(m_dates);
        filters->addWidget(m_from);
        auto* until = new QLabel(T("to"));
        filters->addWidget(until);
        filters->addWidget(m_to);
        m_subagents = new QCheckBox(T("Subagents"));
        filters->addWidget(m_subagents);
        body()->addLayout(filters);
        addAction(T("Update the index"), "refresh-cw", nullptr, [this] { refreshIndex(); });
        addAction(T("Export the list"), "download", nullptr, [this] {
            if (m_shell.context()->policy.checkSessionExport()) saveAs(m_shell, "sessions.csv", "CSV (*.csv)", summariesToCsv(m_sessions).toUtf8());
            else m_shell.toast(T("Forbidden by the policy of your organization."), "failure");
        });
        m_count = makeLabel({}, "muted");
        body()->addWidget(m_count);

        m_splitter = new QSplitter(Qt::Vertical);
        m_splitter->setChildrenCollapsible(false);
        m_table = new DataTable({T("Title"), T("Agent"), T("Started"), T("Ended"), T("Active time"), T("Model"), T("Effort"), T("Messages"), T("Tokens"), T("Directory"), T("Session ID")}, -1, T("No session matches. Clear the filters or update the index."));
        m_table->setMinimumHeight(260);
        m_splitter->addWidget(m_table);
        m_detail = new Card;
        m_detail->setMinimumHeight(400);
        m_splitter->addWidget(m_detail);
        body()->addWidget(m_splitter, 1);
        buildDetail();

        m_delay.setSingleShot(true);
        m_delay.setInterval(250);
        connect(&m_delay, &QTimer::timeout, this, [this] { search(); });
        connect(m_text, &QLineEdit::textChanged, this, [this] { m_delay.start(); });
        connect(m_subagents, &QCheckBox::toggled, this, [this] { search(); });
        connect(m_dates, &QCheckBox::toggled, this, [this](bool on) {
            m_from->setEnabled(on);
            m_to->setEnabled(on);
            search();
        });
        connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] { select(); });
    }

protected:
    void reload() override { search(true); }
    void open(const QString& argument) override { m_text->setText(argument); }

private:
    void buildDetail() {
        m_title = makeLabel(T("Select a session to see its details."), "sectionTitle");
        m_detail->body()->addWidget(m_title);
        auto* actions = new WrapRow;
        const auto action = [&](const QString& text, const char* iconName, const char* kind, std::function<void()> run) {
            auto* button = makeButton(text, iconName, kind, std::move(run));
            button->setEnabled(false);
            m_buttons.push_back(button);
            actions->addWidget(button);
        };
        action(T("Resume in a terminal"), "terminal", "primary", [this] { resume(false); });
        action(T("Resume in the browser"), "globe", nullptr, [this] { resumeWeb(); });
        action(T("Continue in a copy"), "git-fork", nullptr, [this] { resume(true); });
        action(T("Copy the command"), "copy", nullptr, [this] {
            const auto command = m_shell.context()->resume.shellCommand(m_current->summary, false);
            if (!command) return showError(m_shell.window(), command.error());
            QGuiApplication::clipboard()->setText(*command);
            m_shell.toast(T("Command copied"));
        });
        action(T("Copy the ID"), "copy", nullptr, [this] {
            QGuiApplication::clipboard()->setText(m_current->summary.id);
            m_shell.toast(T("ID copied"));
        });
        action(T("Export"), "download", nullptr, [this] {
            if (const Status allowed = m_shell.context()->policy.checkSessionExport(); !allowed) return showError(m_shell.window(), allowed.error());
            QMenu menu;
            QAction* markdown = menu.addAction(QStringLiteral("Markdown"));
            QAction* json = menu.addAction(QStringLiteral("JSON"));
            const QAction* chosen = menu.exec(QCursor::pos());
            const QString name = "session-" + m_current->summary.id.left(8);
            if (chosen == markdown) saveAs(m_shell, name + ".md", "Markdown (*.md)", sessionToMarkdown(*m_current).toUtf8());
            else if (chosen == json) saveAs(m_shell, name + ".json", "JSON (*.json)", sessionToJson(*m_current));
        });
        m_detail->body()->addLayout(actions);
        auto* tabs = new QTabWidget;
        m_overview = new QTextBrowser;
        m_conversation = new QTextBrowser;
        m_turns = new DataTable({T("Time"), T("Model"), T("Effort"), T("Input"), T("Output"), T("Reasoning"), T("Cache read"), T("Cache write")}, 1, T("This agent does not record each response."));
        m_tools = new DataTable({T("Tool"), T("Calls")}, 0, T("No tool call recorded."));
        m_files = new QListWidget;
        m_children = new DataTable({T("Title"), T("Started"), T("Model"), T("Tokens"), T("Session ID")}, 0, T("No subagent was used."));
        tabs->addTab(m_overview, T("Overview"));
        tabs->addTab(m_conversation, T("Conversation"));
        tabs->addTab(m_turns, T("Responses"));
        tabs->addTab(m_tools, T("Tools"));
        tabs->addTab(m_files, T("Modified files"));
        tabs->addTab(m_children, T("Subagents"));
        tabs->setUsesScrollButtons(true);
        m_detail->body()->addWidget(tabs, 1);
    }

    [[nodiscard]] SessionFilter filter() const {
        SessionFilter filter;
        filter.text = m_text->text().trimmed();
        filter.productId = m_product->currentData().toString();
        filter.directory = m_directory->currentData().toString();
        filter.model = m_model->currentData().toString();
        filter.effort = m_effort->currentData().toString();
        filter.includeSubagents = m_subagents->isChecked();
        if (m_dates->isChecked()) {
            filter.from = QDateTime(m_from->date(), QTime(0, 0)).toMSecsSinceEpoch();
            filter.to = QDateTime(m_to->date().addDays(1), QTime(0, 0)).toMSecsSinceEpoch();
        }
        return filter;
    }

    void search(bool choices = false) {
        const int request = ++m_request;
        load([filter = filter(), choices](AppContext& context, const TaskContext&) {
            SessionPageData loaded{std::vector<SessionSummary>{}, {}, {}, {}, {}};
            const auto index = SessionIndex::open(context.paths.sessionIndexFile());
            if (!index) {
                loaded.sessions = std::unexpected(index.error());
                return loaded;
            }
            loaded.sessions = (*index)->search(filter);
            // A pasted identifier is not part of the indexed text.
            if (loaded.sessions && loaded.sessions->empty() && filter.text.size() >= 6)
                if (const auto found = (*index)->find(filter.text)) loaded.sessions->push_back(*found);
            if (choices) {
                loaded.directories = (*index)->directories().value_or(QStringList());
                const auto keys = [&](UsageGrouping grouping, QStringList& out) {
                    if (const auto rows = (*index)->usage(grouping, {}))
                        for (const UsageRow& row : *rows) if (!row.key.isEmpty()) out << row.key;
                };
                keys(UsageGrouping::Model, loaded.models);
                keys(UsageGrouping::Effort, loaded.efforts);
                keys(UsageGrouping::Product, loaded.products);
            }
            return loaded;
        }, [this, request, choices](SessionPageData loaded) {
            if (choices) {
                const auto catalog = m_shell.context();
                const auto refill = [](QComboBox* box, const QStringList& values, const std::function<QString(const QString&)>& name) {
                    const QString selected = box->currentData().toString();
                    while (box->count() > 1) box->removeItem(1);
                    for (const QString& value : values) box->addItem(name(value), value);
                    box->setCurrentIndex(std::max(0, box->findData(selected)));
                };
                const auto same = [](const QString& v) { return v; };
                refill(m_product, loaded.products, [&](const QString& id) { return productName(catalog->catalog, id); });
                refill(m_directory, loaded.directories, same);
                refill(m_model, loaded.models, same);
                refill(m_effort, loaded.efforts, same);
            }
            if (request != m_request) return; // A newer search is running.
            if (!loaded.sessions) return showError(m_shell.window(), loaded.sessions.error());
            m_sessions = std::move(*loaded.sessions);
            fill();
        });
    }

    static std::vector<Cell> cells(const SessionSummary& s, const Catalog& catalog) {
        const Cell tokens = s.usage.known ? Cell{formatCount(s.usage.total()), s.usage.total()} : Cell{T("Not recorded"), qint64(-1)};
        const QString title = s.title.isEmpty() ? T("Untitled") : s.title;
        return {{title.left(120), {}, {}, {}, s.excerpt.isEmpty() ? title : s.excerpt}, {productName(catalog, s.productId), {}, {}, QIcon(productLogo(catalog, s.productId, 20))},
                {formatTime(s.startedAt), s.startedAt}, {formatTime(s.endedAt), s.endedAt}, {formatDuration(s.activeMs), s.activeMs}, {s.models.join(", ")}, {s.efforts.join(", ")},
                {formatCount(s.messageCount), s.messageCount}, tokens, {s.directory}, {s.id}};
    }

    void fill() {
        const auto context = m_shell.context();
        m_table->beginRows();
        for (const SessionSummary& session : m_sessions) m_table->addRow(session.rowId, cells(session, context->catalog));
        m_table->endRows();
        TokenUsage total;
        for (const SessionSummary& session : m_sessions) total += session.usage;
        QString text = T("Sessions: %1 – Tokens: %2").arg(formatCount(static_cast<qint64>(m_sessions.size())), formatCompact(total.total()));
        if (static_cast<int>(m_sessions.size()) >= SessionFilter{}.limit) text += QStringLiteral(" – ") + T("only the most recent ones are listed, refine the search");
        m_count->setText(text);
        if (!m_sessions.empty()) m_table->selectRow(0);
    }

    void select() {
        const qint64 row = m_table->currentId().toLongLong();
        if (row == 0) return;
        load([row](AppContext& context, const TaskContext&) -> Result<SessionDetails> {
            const auto index = SessionIndex::open(context.paths.sessionIndexFile());
            if (!index) return std::unexpected(index.error());
            return (*index)->details(row);
        }, [this, row](Result<SessionDetails> details) {
            if (row != m_table->currentId().toLongLong()) return;
            if (!details) return showError(m_shell.window(), details.error());
            m_current = std::move(*details);
            showDetails();
        });
    }

    void showDetails() {
        const auto context = m_shell.context();
        const SessionSummary& s = m_current->summary;
        const Product* product = context->catalog.product(s.productId);
        m_title->setText(s.title.isEmpty() ? T("Untitled") : s.title);
        const bool resumable = context->resume.arguments(s, false).has_value();
        const bool forkable = context->resume.arguments(s, true).has_value();
        const auto web = context->resume.webArguments(s);
        const std::vector<bool> enabled = {resumable, web.has_value(), forkable, resumable, true, true};
        for (std::size_t i = 0; i < m_buttons.size(); ++i) m_buttons[i]->setEnabled(enabled[i]);
        m_buttons[1]->setToolTip(web ? QString() : web.error().message);

        QString html = QStringLiteral("<table cellpadding=\"5\">");
        const auto row = [&html](const QString& name, const QString& value) {
            html += QStringLiteral("<tr><td style=\"color:%3\">%1</td><td>%2</td></tr>").arg(name.toHtmlEscaped(), value.isEmpty() ? QStringLiteral("–") : value.toHtmlEscaped(), Theme::current().muted.name());
        };
        const auto tokens = [&](qint64 value) { return s.usage.known ? formatCount(value) : T("Not recorded"); };
        row(T("Session ID"), s.id);
        row(T("Agent"), (product ? product->name : s.productId) + u' ' + s.agentVersion);
        row(T("Started"), formatTime(s.startedAt));
        row(T("Ended"), formatTime(s.endedAt));
        row(T("Total duration"), formatDuration(s.endedAt - s.startedAt));
        row(T("Active time"), formatDuration(s.activeMs) + QStringLiteral(" (") + T("pauses excluded") + u')');
        row(T("Directory"), s.directory);
        row(T("Git branch"), s.branch);
        row(T("Models"), s.models.join(", "));
        row(T("Reasoning effort"), s.efforts.isEmpty() ? T("Not recorded") : s.efforts.join(", "));
        row(T("Messages"), formatCount(s.messageCount));
        row(T("Responses"), formatCount(s.turnCount));
        row(T("Input tokens"), tokens(s.usage.input));
        row(T("Output tokens"), tokens(s.usage.output));
        row(T("Reasoning tokens"), s.usage.reasoning > 0 ? formatCount(s.usage.reasoning) : T("Not recorded"));
        row(T("Cache read"), tokens(s.usage.cacheRead));
        row(T("Cache write"), tokens(s.usage.cacheWrite));
        row(T("Total tokens"), tokens(s.usage.total()));
        row(T("Source file"), s.file);
        m_overview->setHtml(html + "</table>");

        // Very long conversations would freeze the text layout: show both ends, export has it all.
        constexpr std::size_t kShown = 400;
        QString talk;
        const auto& messages = m_current->messages;
        for (std::size_t i = 0; i < messages.size(); ++i) {
            if (messages.size() > kShown && i == kShown / 2) {
                i = messages.size() - kShown / 2;
                talk += QStringLiteral("<p align=\"center\"><i>%1</i></p>").arg(T("%1 messages hidden. Export the session to read everything.").arg(messages.size() - kShown).toHtmlEscaped());
            }
            const SessionMessage& message = messages[i];
            const QColor color = message.role == u"user" ? Theme::current().accent : message.role == u"tool" ? Theme::current().muted : Theme::current().text;
            QString text = message.text.left(8000).toHtmlEscaped();
            text.replace(u'\n', QStringLiteral("<br>"));
            const QString role = message.role == u"user" ? T("You") : message.role == u"tool" ? T("Tool") : T("Agent");
            talk += QStringLiteral("<p><b style=\"color:%1\">%2</b> <span style=\"color:%3\">%4</span><br>%5</p>").arg(color.name(), role.toHtmlEscaped(), Theme::current().muted.name(), formatTime(message.timestamp), text);
        }
        m_conversation->setHtml(talk);

        m_turns->beginRows();
        const auto number = [](qint64 v) { return Cell{formatCount(v), v}; };
        for (const SessionTurn& turn : m_current->turns)
            m_turns->addRow({}, {{formatTime(turn.timestamp), turn.timestamp}, {turn.model}, {turn.effort.isEmpty() ? QStringLiteral("–") : turn.effort}, number(turn.usage.input), number(turn.usage.output), number(turn.usage.reasoning), number(turn.usage.cacheRead), number(turn.usage.cacheWrite)});
        m_turns->endRows();
        m_tools->beginRows();
        for (const auto& [name, count] : m_current->tools) m_tools->addRow(name, {{name}, number(count)});
        m_tools->endRows();
        m_files->clear();
        m_files->addItems(m_current->files);
        m_children->beginRows();
        for (const SessionSummary& child : m_current->subagents)
            m_children->addRow(child.rowId, {{child.title}, {formatTime(child.startedAt), child.startedAt}, {child.models.join(", ")}, number(child.usage.total()), {child.id}});
        m_children->endRows();
    }

    void resume(bool fork) {
        const auto context = m_shell.context();
        const auto arguments = context->resume.arguments(m_current->summary, fork);
        const Status status = arguments ? context->resume.openTerminal(m_current->summary, *arguments, context->terminal, context->system.desktop) : Status(std::unexpected(arguments.error()));
        report(m_shell, status, T("Terminal opened"));
    }

    void resumeWeb() {
        const auto context = m_shell.context();
        const auto arguments = context->resume.webArguments(m_current->summary);
        if (!arguments) return showError(m_shell.window(), arguments.error());
        const Product* product = context->catalog.product(m_current->summary.productId);
        if (!confirm(m_shell.window(), T("Resume in the browser"), T("The agent starts in a terminal and makes this session reachable from the web page of the vendor, with your account. Keep the terminal open while you use the browser."), T("Continue"))) return;
        if (!report(m_shell, context->resume.openTerminal(m_current->summary, *arguments, context->terminal, context->system.desktop), {})) return;
        if (product && !product->sessions.webUrl.isEmpty()) QDesktopServices::openUrl(QUrl(product->sessions.webUrl));
    }

    void refreshIndex() {
        perform(T("Updating the session index"), T("Only new and modified files are read."), [](AppContext& context, const TaskContext& task) -> Result<RefreshReport> {
            const auto index = SessionIndex::open(context.paths.sessionIndexFile());
            if (!index) return std::unexpected(index.error());
            return (*index)->refresh(context.catalog, context.paths.home, task);
        }, [this](const Result<RefreshReport>& result) {
            if (!result) return showError(m_shell.window(), result.error());
            m_shell.toast(T("%1 files indexed").arg(result->indexed));
            m_shell.invalidate();
            search(true);
        });
    }

    QLineEdit* m_text;
    QComboBox *m_product, *m_directory, *m_model, *m_effort;
    QCheckBox *m_dates, *m_subagents;
    QDateEdit *m_from, *m_to;
    QLabel *m_count, *m_title;
    QSplitter* m_splitter;
    DataTable *m_table, *m_turns, *m_tools, *m_children;
    Card* m_detail;
    QTextBrowser *m_overview, *m_conversation;
    QListWidget* m_files;
    std::vector<QPushButton*> m_buttons;
    std::vector<SessionSummary> m_sessions;
    std::optional<SessionDetails> m_current;
    QTimer m_delay;
    int m_request{0};
};

/// Light Markdown, front matter and JSON colouring.
class Highlighter final : public QSyntaxHighlighter {
public:
    using QSyntaxHighlighter::QSyntaxHighlighter;

protected:
    void highlightBlock(const QString& text) override {
        const Theme& theme = Theme::current();
        QTextCharFormat strong, accent, muted;
        strong.setFontWeight(QFont::Bold);
        accent.setForeground(theme.accent);
        muted.setForeground(theme.muted);
        // State 1: inside a fenced block. State 2: inside the front matter.
        int state = std::max(0, previousBlockState());
        if (text.startsWith(QStringLiteral("---")) && (currentBlock().blockNumber() == 0 || state == 2)) {
            setFormat(0, static_cast<int>(text.size()), muted);
            setCurrentBlockState(state == 2 ? 0 : 2);
            return;
        }
        if (text.trimmed().startsWith(QStringLiteral("```"))) {
            setFormat(0, static_cast<int>(text.size()), muted);
            setCurrentBlockState(state == 1 ? 0 : 1);
            return;
        }
        setCurrentBlockState(state);
        if (state == 2) {
            if (const qsizetype colon = text.indexOf(u':'); colon > 0) setFormat(0, static_cast<int>(colon), accent);
            return;
        }
        if (state == 0 && text.startsWith(u'#')) {
            setFormat(0, static_cast<int>(text.size()), strong);
            return;
        }
        static const QRegularExpression tokens(QStringLiteral(R"(`[^`]+`|"[^"]*"\s*:)"));
        for (auto it = tokens.globalMatch(text); it.hasNext();) {
            const auto match = it.next();
            setFormat(static_cast<int>(match.capturedStart()), static_cast<int>(match.capturedLength()), accent);
        }
    }
};

class EditorPage final : public Page {
public:
    explicit EditorPage(Shell& shell) : Page(shell, T("Skills and files"), T("Edit the instructions, skills, commands, subagents and settings of every agent.")) {
        addAction(T("New…"), "plus", "primary", [this] { create(); });
        m_save = addAction(T("Save"), "save", nullptr, [this] { save(); });
        m_copy = addAction(T("Copy the skill to…"), "copy", nullptr, [this] { copy(); });
        addAction(T("Open the folder"), "folder-open", nullptr, [this] {
            if (m_document) QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(m_document->path).absolutePath()));
        });
        m_remove = addAction(T("Delete"), "trash-2", "danger", [this] { remove(); });
        auto* splitter = new QSplitter;
        splitter->setChildrenCollapsible(false);
        auto* left = new QWidget;
        auto* leftLayout = new QVBoxLayout(left);
        leftLayout->setContentsMargins(0, 0, 0, 0);
        m_filter = new QLineEdit;
        m_filter->setPlaceholderText(T("Filter…"));
        m_filter->setClearButtonEnabled(true);
        leftLayout->addWidget(m_filter);
        m_tree = new QTreeWidget;
        m_tree->setHeaderHidden(true);
        m_tree->setMinimumSize(200, 440);
        leftLayout->addWidget(m_tree, 1);
        splitter->addWidget(left);
        auto* card = new Card;
        m_path = makeLabel(T("Choose a file on the left, or create one."), "muted");
        card->body()->addWidget(m_path);
        auto* tabs = new QTabWidget;
        m_text = new QPlainTextEdit;
        QFont font(QStringLiteral("monospace"));
        font.setStyleHint(QFont::Monospace);
        m_text->setFont(font);
        m_text->setStyleSheet(QStringLiteral("font-family: monospace;"));
        m_text->setTabStopDistance(4 * QFontMetricsF(font).horizontalAdvance(u' '));
        m_text->setEnabled(false);
        new Highlighter(m_text->document());
        m_preview = new QTextBrowser;
        m_preview->setOpenExternalLinks(true);
        auto* history = new QWidget;
        auto* historyLayout = new QVBoxLayout(history);
        historyLayout->setContentsMargins(0, 0, 0, 0);
        auto* row = new WrapRow;
        m_versions = new QComboBox;
        row->addWidget(m_versions);
        row->addWidget(makeButton(T("Restore this version"), "undo-2", nullptr, [this] {
            if (const auto text = readFile(m_versions->currentData().toString()); m_document && text) m_text->setPlainText(QString::fromUtf8(*text));
        }));
        historyLayout->addLayout(row);
        m_diff = new QTextBrowser;
        historyLayout->addWidget(m_diff, 1);
        tabs->addTab(m_text, T("Edit"));
        tabs->addTab(m_preview, T("Preview"));
        tabs->addTab(history, T("History"));
        card->body()->addWidget(tabs, 1);
        m_problems = new QListWidget;
        m_problems->setMaximumHeight(110);
        m_problems->setAccessibleName(T("Problems"));
        card->body()->addWidget(m_problems);
        splitter->addWidget(card);
        splitter->setStretchFactor(0, 1);
        splitter->setStretchFactor(1, 3);
        splitter->setSizes({260, 700});
        body()->addWidget(splitter, 1);
        connect(m_tree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item, QTreeWidgetItem* previous) {
            const QVariant index = item ? item->data(0, Qt::UserRole) : QVariant();
            if (!index.isValid() || m_restoring) return;
            if (!canLeave()) {
                m_restoring = true;
                m_tree->setCurrentItem(previous);
                m_restoring = false;
                return;
            }
            edit(m_documents[index.toUInt()]);
        });
        connect(m_filter, &QLineEdit::textChanged, this, [this] { fillTree(); });
        connect(m_text, &QPlainTextEdit::textChanged, this, [this] { m_validate.start(); });
        connect(m_text, &QPlainTextEdit::modificationChanged, this, [this] { updateButtons(); });
        connect(m_versions, &QComboBox::activated, this, [this] { showDiff(); });
        connect(m_problems, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
            const QTextBlock block = m_text->document()->findBlockByNumber(std::max(0, item->data(Qt::UserRole).toInt() - 1));
            m_text->setTextCursor(QTextCursor(block));
            m_text->setFocus();
        });
        m_validate.setSingleShot(true);
        m_validate.setInterval(300);
        connect(&m_validate, &QTimer::timeout, this, [this] { validate(); });
        updateButtons();
    }

    bool canLeave() override {
        if (!m_document || !m_text->document()->isModified()) return true;
        if (!confirm(m_shell.window(), T("Unsaved changes"), T("Discard the changes made to %1?").arg(m_document->title), T("Discard"), true)) return false;
        m_text->document()->setModified(false);
        return true;
    }

protected:
    void reload() override {
        load([](AppContext& context, const TaskContext&) { return context.documents.list(context.settings.repositories); },
             [this](std::vector<Document> documents) {
                 m_documents = std::move(documents);
                 fillTree();
             });
    }

private:
    static QString kindName(DocumentKind kind) {
        switch (kind) {
        case DocumentKind::Instructions: return T("Instructions");
        case DocumentKind::Skill: return T("Skills");
        case DocumentKind::Command: return T("Commands");
        case DocumentKind::Agent: return T("Subagents");
        case DocumentKind::Settings: return T("Settings");
        case DocumentKind::Mcp: return T("MCP servers");
        case DocumentKind::Hooks: return T("Hooks");
        case DocumentKind::Memory: return T("Memories");
        case DocumentKind::Library: return T("Shared library");
        }
        return {};
    }

    void fillTree() {
        const auto context = m_shell.context();
        m_restoring = true;
        m_tree->clear();
        QHash<QString, QTreeWidgetItem*> groups;
        const auto group = [&](QTreeWidgetItem* parent, const QString& key, const QString& name, const QIcon& image) {
            QTreeWidgetItem*& item = groups[key];
            if (!item) {
                item = parent ? new QTreeWidgetItem(parent, {name}) : new QTreeWidgetItem(m_tree, {name});
                item->setIcon(0, image);
                item->setFlags(Qt::ItemIsEnabled);
            }
            return item;
        };
        const QString text = m_filter->text();
        for (std::size_t i = 0; i < m_documents.size(); ++i) {
            const Document& document = m_documents[i];
            if (!text.isEmpty() && !document.title.contains(text, Qt::CaseInsensitive) && !document.path.contains(text, Qt::CaseInsensitive)) continue;
            const QString scope = document.scope == u"user" ? T("My computer") : QFileInfo(document.scope).fileName();
            QTreeWidgetItem* parent = group(nullptr, document.scope, scope, icon(document.scope == u"user" ? "bot" : "folder-git-2", Theme::current().muted));
            parent->setToolTip(0, document.scope);
            const QString product = document.productId.isEmpty() ? T("Shared library") : productName(context->catalog, document.productId);
            parent = group(parent, document.scope + u'|' + document.productId, product, QIcon(productLogo(context->catalog, document.productId, 18)));
            auto* item = new QTreeWidgetItem(parent, {QStringLiteral("%1 · %2").arg(document.title, kindName(document.kind))});
            item->setData(0, Qt::UserRole, static_cast<uint>(i));
            item->setToolTip(0, document.path);
            if (!document.exists) {
                item->setForeground(0, Theme::current().muted);
                item->setText(0, item->text(0) + QStringLiteral(" (") + T("not created") + u')');
            }
            if (m_document && m_document->path == document.path) m_tree->setCurrentItem(item);
        }
        for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
            m_tree->topLevelItem(i)->setExpanded(true);
            if (!text.isEmpty())
                for (int j = 0; j < m_tree->topLevelItem(i)->childCount(); ++j) m_tree->topLevelItem(i)->child(j)->setExpanded(true);
        }
        m_restoring = false;
    }

    void edit(const Document& document, const QString& initial = {}) {
        QString text = initial;
        if (document.exists) {
            const auto content = readFile(document.path, 5 * 1024 * 1024);
            if (!content) return showError(m_shell.window(), content.error());
            text = QString::fromUtf8(*content);
        }
        m_document = document;
        m_text->setEnabled(true);
        m_text->setPlainText(text);
        m_saved = text;
        m_text->document()->setModified(!document.exists && !text.isEmpty());
        m_path->setText(document.path);
        fillHistory();
        validate();
        updateButtons();
    }

    void updateButtons() {
        m_save->setEnabled(m_document && m_text->document()->isModified());
        m_remove->setEnabled(m_document && m_document->exists);
        m_copy->setEnabled(m_document && m_document->exists && m_document->kind == DocumentKind::Skill);
    }

    void validate() {
        if (!m_document) return;
        const QString text = m_text->toPlainText();
        m_problems->clear();
        const auto diagnostics = DocumentStore::validate(m_document->kind, m_document->path, text);
        for (const Diagnostic& diagnostic : diagnostics) {
            auto* item = new QListWidgetItem(icon(diagnostic.error ? "circle-x" : "triangle-alert", Theme::current().state(diagnostic.error ? "failure" : "warning")),
                                             (diagnostic.line > 0 ? T("Line %1: ").arg(diagnostic.line) : QString()) + T(diagnostic.message));
            item->setData(Qt::UserRole, diagnostic.line);
            m_problems->addItem(item);
        }
        m_problems->setVisible(!diagnostics.empty());
        if (m_document->path.endsWith(QStringLiteral(".md"))) {
            QString markdown = text;
            // The front matter would be rendered as a title.
            if (markdown.startsWith(QStringLiteral("---\n")))
                if (const qsizetype end = markdown.indexOf(QStringLiteral("\n---"), 3); end > 0) markdown = QStringLiteral("```\n") + markdown.mid(4, end - 4) + QStringLiteral("\n```\n") + markdown.mid(end + 4);
            m_preview->setMarkdown(markdown);
        } else {
            m_preview->setPlainText(text);
        }
        showDiff();
    }

    void fillHistory() {
        m_versions->clear();
        m_versions->addItem(T("Changes since the last save"), QString());
        for (const QString& path : m_shell.context()->documents.history(m_document->path)) m_versions->addItem(formatTime(QFileInfo(path).lastModified().toMSecsSinceEpoch()), path);
    }

    void showDiff() {
        const QString version = m_versions->currentData().toString();
        const QString before = version.isEmpty() ? m_saved : QString::fromUtf8(readFile(version).value_or(QByteArray()));
        QString html = QStringLiteral("<pre>");
        bool changed = false;
        for (const DiffLine& line : diffLines(before, m_text->toPlainText())) {
            const QString color = line.tag == u'+' ? Theme::current().success.name() : line.tag == u'-' ? Theme::current().danger.name() : Theme::current().muted.name();
            changed |= line.tag != u' ';
            html += QStringLiteral("<span style=\"color:%1\">%2 %3</span>\n").arg(color, QString(line.tag), line.text.toHtmlEscaped());
        }
        m_diff->setHtml(changed ? html + "</pre>" : T("No difference."));
    }

    void save() {
        if (!m_document) return;
        const auto context = m_shell.context();
        Status status = context->documents.save(*m_document, m_text->toPlainText());
        if (!status && status.error().code == ErrorCode::Parse) {
            if (!confirm(m_shell.window(), T("The file has errors"), status.error().message + u'\n' + status.error().detail + QStringLiteral("\n\n") + T("Save it anyway?"), T("Save anyway"), true)) return;
            status = context->documents.save(*m_document, m_text->toPlainText(), true);
        }
        if (!report(m_shell, status, T("File saved"))) return;
        m_saved = m_text->toPlainText();
        m_document->exists = true;
        m_text->document()->setModified(false);
        fillHistory();
        showDiff();
        updateButtons();
        reload();
    }

    /// Agent and scope selectors shared by the dialogs.
    struct Target {
        QComboBox* product;
        QComboBox* scope;
    };
    Target addTarget(QFormLayout* form) {
        const auto context = m_shell.context();
        Target target{new QComboBox, new QComboBox};
        target.product->addItem(T("Shared library"), QString());
        for (const Product* product : context->catalog.agents()) target.product->addItem(QIcon(productLogo(context->catalog, product->id, 18)), product->name, product->id);
        target.product->setCurrentIndex(std::min(1, target.product->count() - 1));
        target.scope->addItem(T("My computer"), QString());
        for (const QString& repository : context->settings.repositories) target.scope->addItem(repository, repository);
        form->addRow(T("Agent"), target.product);
        form->addRow(T("Scope"), target.scope);
        return target;
    }

    void create() {
        if (!canLeave()) return;
        QDialog dialog(m_shell.window());
        dialog.setWindowTitle(T("New file"));
        dialog.setMinimumWidth(420);
        auto* layout = new QVBoxLayout(&dialog);
        layout->setContentsMargins(22, 20, 22, 18);
        auto* form = new QFormLayout;
        auto* kind = new QComboBox;
        kind->addItem(T("Skill"), static_cast<int>(DocumentKind::Skill));
        kind->addItem(T("Command"), static_cast<int>(DocumentKind::Command));
        kind->addItem(T("Subagent"), static_cast<int>(DocumentKind::Agent));
        form->addRow(T("Type"), kind);
        const Target target = addTarget(form);
        auto* name = new QLineEdit;
        name->setPlaceholderText(QStringLiteral("my-skill"));
        form->addRow(T("Name"), name);
        layout->addLayout(form);
        layout->addWidget(makeLabel(T("Lower-case letters, digits and hyphens."), "muted"));
        const auto context = m_shell.context();
        std::optional<Document> created;
        auto* buttons = new QHBoxLayout;
        buttons->addStretch();
        buttons->addWidget(makeButton(T("Cancel"), {}, nullptr, [&] { dialog.reject(); }));
        auto* accept = makeButton(T("Create"), "plus", "primary", [&] {
            const auto document = context->documents.create(context->catalog.product(target.product->currentData().toString()), static_cast<DocumentKind>(kind->currentData().toInt()), name->text().trimmed(), target.scope->currentData().toString());
            if (!document) return showError(&dialog, document.error());
            created = *document;
            dialog.accept();
        });
        accept->setDefault(true);
        buttons->addWidget(accept);
        layout->addLayout(buttons);
        if (dialog.exec() == QDialog::Accepted && created) edit(*created, DocumentStore::skeleton(created->kind, created->title));
    }

    void copy() {
        QDialog dialog(m_shell.window());
        dialog.setWindowTitle(T("Copy the skill to…"));
        auto* layout = new QVBoxLayout(&dialog);
        layout->setContentsMargins(22, 20, 22, 18);
        auto* form = new QFormLayout;
        const Target target = addTarget(form);
        layout->addLayout(form);
        auto* buttons = new QHBoxLayout;
        buttons->addStretch();
        buttons->addWidget(makeButton(T("Cancel"), {}, nullptr, [&] { dialog.reject(); }));
        buttons->addWidget(makeButton(T("Copy"), "copy", "primary", [&] { dialog.accept(); }));
        layout->addLayout(buttons);
        if (dialog.exec() != QDialog::Accepted) return;
        const auto context = m_shell.context();
        const auto copied = context->documents.copySkill(*m_document, context->catalog.product(target.product->currentData().toString()), target.scope->currentData().toString());
        if (!copied) return showError(m_shell.window(), copied.error());
        m_shell.toast(T("Skill copied"));
        reload();
    }

    void remove() {
        if (!m_document || !confirm(m_shell.window(), T("Delete"), T("Delete %1? A copy stays in the history.").arg(m_document->path), T("Delete"), true)) return;
        if (!report(m_shell, m_shell.context()->documents.remove(*m_document), T("File deleted"))) return;
        m_document.reset();
        m_text->clear();
        m_text->setEnabled(false);
        m_text->document()->setModified(false);
        m_path->setText(T("Choose a file on the left, or create one."));
        updateButtons();
        reload();
    }

    std::vector<Document> m_documents;
    std::optional<Document> m_document;
    QString m_saved;
    bool m_restoring{false};
    QLineEdit* m_filter;
    QTreeWidget* m_tree;
    QLabel* m_path;
    QPlainTextEdit* m_text;
    QTextBrowser *m_preview, *m_diff;
    QComboBox* m_versions;
    QListWidget* m_problems;
    QPushButton *m_save, *m_copy, *m_remove;
    QTimer m_validate;
};

} // namespace

Page* createSessionsPage(Shell& shell) { return new SessionsPage(shell); }
Page* createEditorPage(Shell& shell) { return new EditorPage(shell); }

} // namespace aam
