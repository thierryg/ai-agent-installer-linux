// SPDX-License-Identifier: MIT
/// @file PagesOverview.cpp
/// @brief Dashboard and environment pages.
#include "ui/Shell.h"

#include "models/ModelInventory.h"
#include "sessions/SessionIndex.h"

#include <QComboBox>
#include <QDate>
#include <QLineEdit>
#include <QJsonDocument>
#include <map>

namespace aam {
namespace {

struct AgentRow {
    QString id;
    AgentStatus status;
    QString source;
    LicenseProfile license;
    UsageRow usage;
    QStringList models;
};

struct DashboardData {
    std::vector<AgentRow> agents;
    std::vector<LocalModel> localModels;
    UsageTotals totals;
    std::vector<UsageRow> days, models, products, efforts, directories;
    std::vector<std::pair<QString, int>> tools;
    std::optional<Error> error;
};

DashboardData collect(AppContext& context, const SessionFilter& filter, const std::optional<SyncReport>& sync) {
    DashboardData data;
    data.localModels = ModelInventory(context.paths.home).scan();
    const auto index = SessionIndex::open(context.paths.sessionIndexFile());
    if (!index) {
        data.error = index.error();
    } else {
        const SessionIndex& sessions = **index;
        const auto take = [&data](auto result, auto& target) {
            if (result) target = std::move(*result);
            else data.error = result.error();
        };
        take(sessions.totals(filter), data.totals);
        take(sessions.usage(UsageGrouping::Day, filter), data.days);
        take(sessions.usage(UsageGrouping::Model, filter), data.models);
        take(sessions.usage(UsageGrouping::Product, filter), data.products);
        take(sessions.usage(UsageGrouping::Effort, filter), data.efforts);
        take(sessions.usage(UsageGrouping::Directory, filter), data.directories);
        take(sessions.toolUsage(filter), data.tools);
    }
    for (const Product* product : context.catalog.detectable()) {
        const auto status = context.agents.status(*product);
        const auto usage = std::ranges::find(data.products, product->id, &UsageRow::key);
        const bool used = usage != data.products.end();
        if ((!status || !status->installed) && !used)
            continue;
        AgentRow row;
        row.id = product->id;
        if (status) row.status = *status;
        if (used) row.usage = *usage;
        if (sync)
            for (const InventoryItem& item : sync->current.items)
                if (item.category == u"agent" && item.id == product->id)
                    row.source = item.source;
        if (const auto license = context.auth.profile(*product)) row.license = *license;
        if (used && index) {
            SessionFilter own = filter;
            own.productId = product->id;
            if (const auto models = (*index)->usage(UsageGrouping::Model, own))
                for (const UsageRow& model : *models)
                    row.models << model.key;
        }
        data.agents.push_back(std::move(row));
    }
    return data;
}

QString usageTip(const QString& title, const UsageRow& row) {
    return QStringLiteral("%1\n%2: %3\n%4: %5\n%6: %7\n%8: %9")
        .arg(title, T("Total tokens"), formatCount(row.usage.total()), T("Input"), formatCount(row.usage.input), T("Output"), formatCount(row.usage.output), T("Cache"), formatCount(row.usage.cacheRead + row.usage.cacheWrite)) +
        QStringLiteral("\n%1: %2").arg(T("Sessions"), formatCount(row.sessions));
}

std::vector<Cell> usageCells(const QString& name, const UsageRow& row) {
    const auto number = [](qint64 value) { return Cell{formatCount(value), value}; };
    return {{name}, number(row.sessions), number(row.turns), number(row.usage.input), number(row.usage.output), number(row.usage.reasoning), number(row.usage.cacheRead), number(row.usage.cacheWrite), number(row.usage.total()),
            {formatTime(row.firstUse), row.firstUse}, {formatTime(row.lastUse), row.lastUse}};
}

class DashboardPage final : public Page {
public:
    explicit DashboardPage(Shell& shell) : Page(shell, T("Dashboard"), T("Your AI agents, their versions and their usage on this computer.")) {
        m_period = new QComboBox;
        for (const auto& [label, days] : {std::pair{T("Last 7 days"), 7}, {T("Last 30 days"), 30}, {T("Last 90 days"), 90}, {T("Last 12 months"), 365}, {T("All time"), 0}})
            m_period->addItem(label, days);
        m_period->setCurrentIndex(1);
        m_period->setAccessibleName(T("Period"));
        m_measure = new QComboBox;
        for (const auto& [label, id] : {std::pair{T("Total tokens"), "total"}, {T("Output tokens"), "output"}, {T("Input tokens"), "input"}, {T("Sessions"), "sessions"}})
            m_measure->addItem(label, QLatin1String(id));
        m_measure->setAccessibleName(T("Measure"));
        connect(m_period, &QComboBox::activated, this, [this] { reload(); });
        connect(m_measure, &QComboBox::activated, this, [this] { drawCharts(); });
        auto* filters = new WrapRow;
        filters->addWidget(m_period);
        filters->addWidget(m_measure);
        filters->addWidget(makeButton(T("Analyze again"), "refresh-cw", nullptr, [this] { m_shell.synchronize(true); }));
        filters->addWidget(makeButton(T("Export statistics"), "download", nullptr, [this] { saveAs(m_shell, "ai-usage.csv", "CSV (*.csv)", m_modelTable->toCsv().toUtf8()); }));
        body()->addLayout(filters);

        m_notice = new QVBoxLayout;
        body()->addLayout(m_notice);
        m_tiles = new GridFlow(170);
        body()->addLayout(m_tiles);

        auto* activity = new Card;
        m_activityTitle = makeLabel({}, "sectionTitle");
        activity->body()->addWidget(m_activityTitle);
        m_days = new ColumnChart;
        activity->body()->addWidget(m_days);
        body()->addWidget(activity);

        auto* charts = new GridFlow(360);
        const auto chart = [charts](const QString& title) {
            auto* card = new Card(title);
            auto* bars = new BarChart;
            card->body()->addWidget(bars);
            card->body()->addStretch();
            charts->addWidget(card);
            return bars;
        };
        m_models = chart(T("By model"));
        m_products = chart(T("By agent"));
        m_efforts = chart(T("By reasoning effort"));
        m_tools = chart(T("Most used tools (calls)"));
        body()->addLayout(charts);

        auto* agents = new Card(T("Configured agents"));
        m_agentTable = new DataTable({T("Agent"), T("Version"), T("Installed on"), T("Installed by"), T("License"), T("Sessions"), T("Total tokens"), T("Models used"), T("Last use"), T("Location")}, -1, T("No agent was found. Open \"Agents and products\" to install one."));
        connect(m_agentTable, &QTableWidget::cellDoubleClicked, this, [this] {
            if (const Product* product = m_shell.context()->catalog.product(m_agentTable->currentId().toString()))
                showProductDialog(m_shell, *product);
        });
        agents->body()->addWidget(m_agentTable);
        body()->addWidget(agents);

        const QStringList headers = {T("Sessions"), T("Responses"), T("Input"), T("Output"), T("Reasoning"), T("Cache read"), T("Cache write"), T("Total tokens"), T("First use"), T("Last use")};
        const auto table = [&](const QString& title, const QString& first) {
            auto* card = new Card(title);
            auto* result = new DataTable(QStringList{first} + headers, -1, T("No activity in this period"));
            card->body()->addWidget(result);
            body()->addWidget(card);
            return result;
        };
        m_modelTable = table(T("Usage by model"), T("Model"));
        m_directoryTable = table(T("Usage by project"), T("Directory"));
        auto* local = new Card(T("Models installed on this computer"));
        m_localTable = new DataTable({T("Name"), T("Version"), T("Engine"), T("Installed on"), T("Size")}, 0, T("No local model was found (Ollama, Hugging Face, LM Studio, GGUF files)."));
        local->body()->addWidget(m_localTable);
        body()->addWidget(local);
        body()->addWidget(makeLabel(T("Statistics come from the session files kept by the agents. Agents that do not record tokens show zero. They are not an invoice: check the vendor console for billing."), "muted"));
        body()->addStretch();
    }

protected:
    void reload() override {
        SessionFilter filter;
        if (const int days = m_period->currentData().toInt(); days > 0)
            filter.from = QDateTime(QDate::currentDate().addDays(1 - days), QTime(0, 0)).toMSecsSinceEpoch();
        load([filter, sync = m_shell.lastSync()](AppContext& context, const TaskContext&) { return collect(context, filter, sync); },
             [this](DashboardData loaded) {
                 m_data = std::move(loaded);
                 show();
             });
    }

private:
    void show() {
        const auto context = m_shell.context();
        const Catalog& catalog = context->catalog;
        clearLayout(m_notice);
        if (m_data.error)
            m_notice->addWidget(makeLabel(m_data.error->describe(), "muted"));
        if (const auto& sync = m_shell.lastSync(); sync && !sync->changes.empty()) {
            auto* notice = new QFrame;
            notice->setObjectName(QStringLiteral("notice"));
            auto* row = new QHBoxLayout(notice);
            row->setContentsMargins(16, 10, 10, 10);
            row->addWidget(makeLabel(T("%1 changes were made outside this application since the last analysis.").arg(sync->changes.size())), 1);
            row->addWidget(makeButton(T("Review"), {}, "quiet", [this] { m_shell.navigate("environment", "changes"); }));
            m_notice->addWidget(notice);
        }
        clearLayout(m_tiles);
        const auto installed = std::ranges::count_if(m_data.agents, [](const AgentRow& row) { return row.status.installed; });
        qint64 size = 0;
        for (const LocalModel& model : m_data.localModels) size += model.sizeBytes;
        const TokenUsage& usage = m_data.totals.usage;
        m_tiles->addWidget(new StatTile(T("Installed agents"), formatCount(installed)));
        m_tiles->addWidget(new StatTile(T("Sessions"), formatCount(m_data.totals.sessions), T("%1 messages").arg(formatCompact(m_data.totals.messages))));
        m_tiles->addWidget(new StatTile(T("Total tokens"), formatCompact(usage.total()), T("%1 from cache").arg(formatCompact(usage.cacheRead))));
        m_tiles->addWidget(new StatTile(T("Output tokens"), formatCompact(usage.output), T("%1 reasoning").arg(formatCompact(usage.reasoning))));
        m_tiles->addWidget(new StatTile(T("Active time"), formatDuration(m_data.totals.activeMs), T("pauses excluded")));
        m_tiles->addWidget(new StatTile(T("Local models"), formatCount(static_cast<qint64>(m_data.localModels.size())), formatBytes(size)));

        m_agentTable->beginRows();
        for (const AgentRow& row : m_data.agents) {
            const auto& status = row.status;
            const qint64 installedAt = QDateTime::fromString(status.installedAt, Qt::ISODate).toMSecsSinceEpoch();
            m_agentTable->addRow(row.id, {{productName(catalog, row.id), {}, {}, QIcon(productLogo(catalog, row.id, 20))},
                                          status.installed ? Cell{status.version.isEmpty() ? T("Unknown") : status.version} : Cell{T("Not installed"), {}, "warning"},
                                          {status.installed ? formatTime(status.installedAt) : QStringLiteral("–"), installedAt},
                                          {status.managed ? T("This application") : row.source},
                                          {methodName(row.license.method)}, {formatCount(row.usage.sessions), row.usage.sessions}, {formatCount(row.usage.usage.total()), row.usage.usage.total()},
                                          {row.models.join(", ")}, {formatTime(row.usage.lastUse), row.usage.lastUse}, {status.binaryPath}});
        }
        m_agentTable->endRows();
        m_agentTable->fitHeight(2, 12);

        const auto fill = [](DataTable* table, const std::vector<UsageRow>& rows) {
            table->beginRows();
            for (const UsageRow& row : rows) table->addRow(row.key, usageCells(row.key.isEmpty() ? T("Unknown") : row.key, row));
            table->endRows();
            table->fitHeight(2, 12);
        };
        fill(m_modelTable, m_data.models);
        fill(m_directoryTable, m_data.directories);
        m_localTable->beginRows();
        for (const LocalModel& model : m_data.localModels)
            m_localTable->addRow(model.path, {{model.name}, {model.version}, {model.engine}, {formatTime(model.installedAt), QDateTime::fromString(model.installedAt, Qt::ISODate).toMSecsSinceEpoch()}, {formatBytes(model.sizeBytes), model.sizeBytes}});
        m_localTable->endRows();
        m_localTable->fitHeight(2, 10);
        drawCharts();
    }

    [[nodiscard]] double measure(const UsageRow& row) const {
        const QString id = m_measure->currentData().toString();
        if (id == u"output") return static_cast<double>(row.usage.output);
        if (id == u"input") return static_cast<double>(row.usage.input);
        if (id == u"sessions") return row.sessions;
        return static_cast<double>(row.usage.total());
    }

    std::vector<ChartPoint> ranked(const std::vector<UsageRow>& rows, const std::function<QString(const QString&)>& name) const {
        std::vector<ChartPoint> points;
        for (const UsageRow& row : rows)
            if (measure(row) > 0) {
                const QString label = row.key.isEmpty() ? T("Unknown") : name(row.key);
                points.push_back({label, measure(row), usageTip(label, row)});
            }
        std::ranges::stable_sort(points, std::greater{}, &ChartPoint::value);
        if (points.size() > 7) {
            ChartPoint other{T("Other"), 0, {}};
            for (std::size_t i = 6; i < points.size(); ++i) other.value += points[i].value;
            other.tip = other.label + ": " + formatCount(static_cast<qint64>(other.value));
            points.resize(6);
            points.push_back(other);
        }
        return points;
    }

    void drawCharts() {
        const auto context = m_shell.context();
        const auto same = [](const QString& text) { return text; };
        m_activityTitle->setText(T("Activity") + QStringLiteral(" – ") + m_measure->currentText());
        m_models->setPoints(ranked(m_data.models, same));
        m_products->setPoints(ranked(m_data.products, [&](const QString& id) { return productName(context->catalog, id); }));
        m_efforts->setPoints(ranked(m_data.efforts, same));
        std::vector<ChartPoint> tools;
        for (const auto& [name, count] : m_data.tools)
            if (tools.size() < 7) tools.push_back({name, static_cast<double>(count), name + ": " + formatCount(count)});
        m_tools->setPoints(std::move(tools));

        // A continuous time axis: days without activity are shown, long periods are grouped.
        std::map<QDate, UsageRow> days;
        for (const UsageRow& row : m_data.days)
            if (const QDate date = QDate::fromString(row.key, Qt::ISODate); date.isValid()) days[date] = row;
        std::vector<ChartPoint> points;
        if (!days.empty()) {
            const QLocale locale = I18n::instance().locale();
            const int period = m_period->currentData().toInt();
            const QDate last = QDate::currentDate();
            const QDate first = period > 0 && period <= 90 ? last.addDays(1 - period) : days.begin()->first;
            const qint64 span = first.daysTo(last) + 1;
            const int step = span <= 92 ? 1 : span <= 400 ? 7 : 30;
            for (QDate date = first; date <= last; date = date.addDays(step)) {
                UsageRow sum;
                for (auto it = days.lower_bound(date); it != days.end() && it->first < date.addDays(step); ++it) {
                    sum.usage += it->second.usage;
                    sum.sessions += it->second.sessions;
                }
                const QString label = locale.toString(date, step == 1 ? QStringLiteral("d MMM") : step == 7 ? QStringLiteral("d MMM") : QStringLiteral("MMM yy"));
                const QString title = step == 1 ? locale.toString(date, QLocale::LongFormat) : locale.toString(date, QLocale::ShortFormat) + QStringLiteral(" – ") + locale.toString(date.addDays(step - 1), QLocale::ShortFormat);
                points.push_back({label, measure(sum), usageTip(title, sum)});
            }
        }
        m_days->setPoints(std::move(points));
    }

    DashboardData m_data;
    QComboBox *m_period, *m_measure;
    QVBoxLayout* m_notice;
    GridFlow* m_tiles;
    QLabel* m_activityTitle;
    ColumnChart* m_days;
    BarChart *m_models, *m_products, *m_efforts, *m_tools;
    DataTable *m_agentTable, *m_modelTable, *m_directoryTable, *m_localTable;
};

QString categoryName(const QString& category) {
    static const QHash<QString, const char*> names = {{"agent", "Agents"}, {"runtime", "Runtimes"}, {"configuration", "Configuration"}, {"login", "Sign-ins"}, {"variable", "Environment variables"}, {"skill", "Skills"}, {"hook", "Hooks"}, {"mcp", "MCP servers"}, {"editor", "Code editors"}, {"extension", "Extensions"}, {"model", "Local models"}, {"repository", "Repositories"}};
    return names.contains(category) ? T(names.value(category)) : category;
}

/// Modification dates are used as versions for files: show them as dates.
QString versionText(const QString& version) {
    const QDateTime time = QDateTime::fromString(version, Qt::ISODate);
    return version.contains(u'T') && time.isValid() ? formatTime(time.toMSecsSinceEpoch()) : version;
}

class EnvironmentPage final : public Page {
public:
    explicit EnvironmentPage(Shell& shell) : Page(shell, T("Environment"), T("What is already installed and configured, and what changed outside this application.")) {
        addAction(T("Analyze again"), "refresh-cw", "primary", [this] { m_shell.synchronize(true); });
        addAction(T("Export the inventory"), "download", nullptr, [this] {
            if (const auto& sync = m_shell.lastSync())
                saveAs(m_shell, "ai-inventory.json", "JSON (*.json)", QJsonDocument(sync->current.toJson()).toJson());
        });
        m_changesCard = new Card(T("Changes since the last analysis"));
        m_changes = new DataTable({T("Change"), T("Category"), T("Name"), T("Before"), T("Now"), T("Location")}, 5, T("Nothing changed."));
        m_changesCard->body()->addWidget(m_changes);
        body()->addWidget(m_changesCard);
        auto* card = new Card(T("Inventory"));
        m_time = makeLabel({}, "muted");
        card->body()->addWidget(m_time);
        auto* filters = new WrapRow;
        m_category = new QComboBox;
        m_search = new QLineEdit;
        m_search->setPlaceholderText(T("Filter…"));
        m_search->setClearButtonEnabled(true);
        m_search->setMinimumWidth(240);
        filters->addWidget(m_category);
        filters->addWidget(m_search);
        card->body()->addLayout(filters);
        m_table = new DataTable({T("Category"), T("Name"), T("Version or date"), T("Source"), T("Note"), T("Location")}, 5, T("Nothing was found."));
        m_table->setMinimumHeight(420);
        card->body()->addWidget(m_table);
        card->body()->addWidget(makeLabel(T("The analysis is read-only. Credential files are only checked for existence, their content is never read."), "muted"));
        body()->addWidget(card, 1);
        connect(m_category, &QComboBox::activated, this, [this] { fill(); });
        connect(m_search, &QLineEdit::textChanged, m_table, &DataTable::filter);
    }

protected:
    void reload() override {
        const auto& sync = m_shell.lastSync();
        m_changes->beginRows();
        if (sync)
            for (const InventoryChange& change : sync->changes) {
                const InventoryItem& item = change.kind == InventoryChange::Kind::Removed ? change.before : change.after;
                const Cell kind = change.kind == InventoryChange::Kind::Added ? Cell{T("Added"), {}, "ok"} : change.kind == InventoryChange::Kind::Removed ? Cell{T("Removed"), {}, "failure"} : Cell{T("Modified"), {}, "warning"};
                m_changes->addRow(item.key(), {kind, {categoryName(item.category)}, {item.name}, {versionText(change.before.version)}, {versionText(change.after.version)}, {item.path}});
            }
        m_changes->endRows();
        m_changes->fitHeight(2, 10);
        const QString selected = m_category->currentData().toString();
        m_category->clear();
        m_category->addItem(T("All categories"), QString());
        if (sync) {
            m_time->setText(T("Last analysis: %1").arg(formatTime(sync->current.takenAt)));
            QStringList seen;
            for (const InventoryItem& item : sync->current.items)
                if (!seen.contains(item.category)) {
                    seen << item.category;
                    m_category->addItem(QStringLiteral("%1 (%2)").arg(categoryName(item.category)).arg(sync->current.of(item.category).size()), item.category);
                }
        }
        m_category->setCurrentIndex(std::max(0, m_category->findData(selected)));
        fill();
    }

private:
    void fill() {
        const QString category = m_category->currentData().toString();
        m_table->beginRows();
        if (const auto& sync = m_shell.lastSync())
            for (const InventoryItem& item : sync->current.items)
                if (category.isEmpty() || item.category == category)
                    m_table->addRow(item.key(), {{categoryName(item.category)}, {item.name}, {versionText(item.version)}, {item.source}, {item.note}, {item.path}});
        m_table->endRows();
        m_table->filter(m_search->text());
    }

    Card* m_changesCard;
    QLabel* m_time;
    DataTable *m_changes, *m_table;
    QComboBox* m_category;
    QLineEdit* m_search;
};

} // namespace

Page* createDashboardPage(Shell& shell) { return new DashboardPage(shell); }
Page* createEnvironmentPage(Shell& shell) { return new EnvironmentPage(shell); }

} // namespace aam
