// SPDX-License-Identifier: MIT
/// Drives the real windows on the "offscreen" platform, with a temporary home directory.
/// Set AAM_SCREENSHOTS to a directory to keep an image of every page.
#include "../unit/TestSupport.h"
#include "ui/FirstRunWizard.h"
#include "ui/MainWindow.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QRadioButton>
#include <QScrollArea>
#include <thread>

using namespace aam;
using namespace aam::test;

namespace {

bool waitFor(const std::function<bool()>& condition, int timeoutMs = 20'000) {
    QElapsedTimer clock;
    clock.start();
    while (!condition() && clock.elapsed() < timeoutMs)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return condition();
}

QPushButton* button(QWidget* parent, const QString& text) {
    for (QPushButton* candidate : parent->findChildren<QPushButton*>())
        if (candidate->text() == text && candidate->isVisibleTo(parent->window())) return candidate;
    ADD_FAILURE() << "no button " << text.toStdString();
    return nullptr;
}

ProgressDialog* popup() {
    for (QWidget* widget : QApplication::topLevelWidgets())
        if (auto* dialog = dynamic_cast<ProgressDialog*>(widget); dialog && dialog->isVisible()) return dialog;
    return nullptr;
}

} // namespace

class InterfaceTest : public HomeTest {
protected:
    void SetUp() override {
        HomeTest::SetUp();
        qputenv("HOME", home().toUtf8());
        const QByteArray today = QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toUtf8();
        put(".claude/projects/-p/aaaa-1111.jsonl", R"({"type":"user","sessionId":"aaaa-1111","timestamp":")" + today + R"(","cwd":")" + home("project").toUtf8() + R"(","message":{"role":"user","content":"Fix the <b>parser</b>"}}
{"type":"assistant","sessionId":"aaaa-1111","timestamp":")" + today + R"(","effort":"high","message":{"id":"m1","model":"model-a","content":[{"type":"text","text":"Done"}],"usage":{"input_tokens":1200,"output_tokens":3400}}}
)");
        put(".claude/skills/review/SKILL.md", "---\nname: review\ndescription: Reviews code\n---\n# Review\n");
        put(".claude.json", R"({"mcpServers":{"files":{"command":"npx","args":["-y","server"]}}})");
        put("project/README.md", "x");
        ProcessRunner runner;
        ASSERT_OK(runner.runChecked({"git", {"init", "-q", home("project")}}));
        settings.profile = "individual";
        settings.language = "en";
        settings.theme = "light";
        settings.repositories = {home("project")};
    }
    void TearDown() override { window.reset(); }
    void openWindow() {
        ASSERT_OK(settings.save(paths.settingsFile()));
        auto context = AppContext::create(paths);
        ASSERT_OK(context);
        window = std::make_unique<MainWindow>(*context);
        window->present();
    }
    void idle() { ASSERT_TRUE(waitFor([this] { return !window->tasks().isBusy(); })); QCoreApplication::processEvents(); }
    void sync() {
        bool done = false;
        window->synchronize(false, [&done] { done = true; });
        ASSERT_TRUE(waitFor([&done] { return done; }));
        idle();
    }
    Page* page() const {
        for (Page* candidate : window->findChildren<Page*>(QStringLiteral("page")))
            if (candidate->isVisible()) return candidate;
        return nullptr;
    }
    static void screenshot(QWidget& widget, const QString& name) {
        const QString folder = qEnvironmentVariable("AAM_SCREENSHOTS");
        if (!folder.isEmpty()) widget.grab().save(folder + u'/' + name + ".png");
    }

    Settings settings;
    std::unique_ptr<MainWindow> window;
};

TEST_F(InterfaceTest, EveryPageFitsNarrowAndWideWindows) {
    openWindow();
    sync();
    for (const PageInfo& info : pageRegistry()) {
        window->navigate(info.id);
        idle();
        EXPECT_EQ(window->currentPage(), QString(info.id));
        for (const int width : {1240, 600}) {
            window->resize(width, 820);
            QCoreApplication::processEvents();
            const auto* scroll = page()->findChild<QScrollArea*>();
            EXPECT_LE(scroll->widget()->minimumSizeHint().width(), scroll->viewport()->width()) << info.id << " is cut at " << width;
            screenshot(*window, QStringLiteral("%1-%2").arg(info.id).arg(width));
        }
    }
}

TEST_F(InterfaceTest, EveryLanguageAndThemeOpens) {
    openWindow();
    for (const Language& language : I18n::languages()) {
        Settings changed = window->context()->settings;
        changed.language = language.code;
        changed.theme = changed.theme == u"light" ? "dark" : "light";
        ASSERT_TRUE(window->applySettings(changed));
        EXPECT_EQ(I18n::instance().language(), language.code);
        window->resize(1000, 760);
        for (const char* id : {"dashboard", "backup", "settings"}) {
            window->navigate(id);
            idle();
            const auto* scroll = page()->findChild<QScrollArea*>();
            EXPECT_LE(scroll->widget()->minimumSizeHint().width(), scroll->viewport()->width()) << id << ' ' << language.code.toStdString();
        }
        screenshot(*window, "language-" + language.code);
    }
}

TEST_F(InterfaceTest, FirstRunShowsTheProgressPopup) {
    settings.profile.clear();
    settings.repositories.clear();
    openWindow();
    FirstRunWizard wizard(*window);
    wizard.show();
    screenshot(wizard, "wizard-1");
    EXPECT_EQ(wizard.step(), 0);
    for (QRadioButton* radio : wizard.findChildren<QRadioButton*>())
        if (radio->property("profile") == "enterprise") radio->setChecked(true);
    wizard.next();
    ProgressDialog* progress = popup();
    ASSERT_NE(progress, nullptr);
    ASSERT_NE(progress->findChild<QProgressBar*>(), nullptr);
    int highest = 0;
    bool captured = false;
    ASSERT_TRUE(waitFor([&] {
        if (ProgressDialog* dialog = popup()) {
            highest = std::max(highest, dialog->percent());
            if (dialog->percent() > 5 && !std::exchange(captured, true)) screenshot(*dialog, "popup");
        }
        return wizard.step() == 1;
    }));
    EXPECT_GT(highest, 0);
    EXPECT_EQ(popup(), nullptr);
    QCoreApplication::processEvents();
    screenshot(wizard, "wizard-2");
    wizard.next();
    EXPECT_EQ(wizard.step(), 2);
    screenshot(wizard, "wizard-3");
    wizard.next();
    EXPECT_FALSE(wizard.isVisible());
    const auto saved = Settings::load(paths.settingsFile());
    ASSERT_OK(saved);
    EXPECT_EQ(saved->profile, QString("enterprise"));
    EXPECT_EQ(saved->repositories, QStringList{home("project")}); // Suggested from the session.
    EXPECT_TRUE(QFileInfo::exists(paths.data + "/inventory.json"));
}

TEST_F(InterfaceTest, PopupReportsProgressAndCancels) {
    openWindow();
    bool finished = false, cancelled = false;
    ProgressDialog::run(window->tasks(), window.get(), "Title", "Text", [](const TaskContext& task) {
        task.advance(1, 4);
        task.report("step sk-" + QString(24, u'a'));
        while (!task.isCancelled()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        return true;
    }, [&](bool result) { finished = true; cancelled = result; });
    ASSERT_TRUE(waitFor([] { return popup() && popup()->percent() == 25; }));
    for (const auto* text : popup()->findChildren<QPlainTextEdit*>()) EXPECT_FALSE(text->toPlainText().contains("sk-a")); // Redacted.
    popup()->reject();
    EXPECT_TRUE(waitFor([&] { return finished; }));
    EXPECT_TRUE(cancelled);
}

TEST_F(InterfaceTest, ResultIsDroppedWhenTheOwnerIsGone) {
    TaskRunner runner;
    auto owner = std::make_unique<QObject>();
    bool delivered = false;
    runner.run(owner.get(), [](const TaskContext&) { std::this_thread::sleep_for(std::chrono::milliseconds(30)); return 1; }, [&](int) { delivered = true; });
    owner.reset();
    EXPECT_TRUE(waitFor([&] { return !runner.isBusy(); }));
    EXPECT_FALSE(delivered);
}

TEST_F(InterfaceTest, DashboardAndSessionsShowTheIndexedData) {
    openWindow();
    sync();
    window->navigate("dashboard");
    idle();
    QStringList cells;
    for (const DataTable* table : page()->findChildren<DataTable*>())
        for (int row = 0; row < table->rowCount(); ++row) cells << table->item(row, 0)->text();
    EXPECT_TRUE(cells.contains("Claude Code"));
    EXPECT_TRUE(cells.contains("model-a"));

    window->navigate("sessions", "parser");
    ASSERT_TRUE(waitFor([this] { return page()->findChild<DataTable*>()->rowCount() == 1; }));
    idle();
    EXPECT_TRUE(button(page(), "Resume in a terminal")->isEnabled());
    page()->findChild<QLineEdit*>()->setText("nothing matches this");
    EXPECT_TRUE(waitFor([this] { return page()->findChild<DataTable*>()->rowCount() == 0; }));
    page()->findChild<QLineEdit*>()->setText("aaaa-1111"); // An identifier also works.
    EXPECT_TRUE(waitFor([this] { return page()->findChild<DataTable*>()->rowCount() == 1; }));
}

TEST_F(InterfaceTest, HookCheckBoxDisablesTheHook) {
    openWindow();
    const Hook hook{"claude-code", "PreToolUse", "Bash", "echo hi", 30, true, "test"};
    ASSERT_OK(window->context()->hooks.add(home("project"), hook));
    window->navigate("hooks", home("project"));
    idle();
    auto* table = page()->findChild<DataTable*>();
    ASSERT_EQ(table->rowCount(), 1);
    table->item(0, 0)->setCheckState(Qt::Unchecked);
    ASSERT_TRUE(waitFor([this] { return !window->context()->hooks.list(home("project"))->front().enabled; }));
    idle();
    EXPECT_EQ(table->item(0, 0)->checkState(), Qt::Unchecked);
    EXPECT_EQ(window->context()->audit.entries()->back().action, QString("hook.disable"));
}

TEST_F(InterfaceTest, SettingsAreSavedAndRebuildTheInterface) {
    openWindow();
    window->navigate("settings");
    for (QComboBox* box : page()->findChildren<QComboBox*>())
        if (const int index = box->findData("dark"); index >= 0) box->setCurrentIndex(index);
    button(page(), "Save")->click();
    idle();
    EXPECT_EQ(Settings::load(paths.settingsFile())->theme, QString("dark"));
    EXPECT_TRUE(Theme::current().dark);
    EXPECT_EQ(window->currentPage(), QString("settings"));
}

TEST_F(InterfaceTest, RebuildingTheInterfaceDoesNotAccumulateWidgets) {
    openWindow();
    const auto rebuild = [this] {
        ASSERT_TRUE(window->reloadContext());
        window->navigate("settings");
        idle();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    };
    rebuild();
    const auto expected = QApplication::allWidgets().size();
    for (int i = 0; i < 5; ++i) rebuild();
    // Reachable from Qt, hence invisible to LeakSanitizer.
    EXPECT_LE(QApplication::allWidgets().size(), expected + 5);
}

TEST_F(InterfaceTest, HelpExistsForEveryPage) {
    for (const PageInfo& info : pageRegistry()) {
        const QStringList files = QDir(QStringLiteral(AAM_SOURCE_DIR "/help/en")).entryList({QStringLiteral("*-%1.md").arg(info.id)});
        if (QString(info.id) != u"help" && QString(info.id) != u"about") {
            EXPECT_EQ(files.size(), 1) << info.id;
        }
    }
}

TEST_F(InterfaceTest, TableSortsNumbersAndFilters) {
    DataTable table({"Name", "Count"}, 0, "empty");
    table.beginRows();
    table.addRow(1, {{"a"}, {"9", 9}});
    table.addRow(2, {{"b"}, {"10", 10}});
    table.addRow(3, {{"=c"}, {"100", 100}});
    table.endRows();
    table.sortByColumn(1, Qt::DescendingOrder);
    EXPECT_EQ(table.item(0, 0)->text(), QString("=c"));
    EXPECT_EQ(table.item(2, 0)->text(), QString("a"));
    table.filter("B");
    EXPECT_TRUE(table.isRowHidden(0));
    EXPECT_FALSE(table.isRowHidden(1));
    EXPECT_TRUE(table.toCsv().contains("\"'=c\"")); // Formula neutralised.
}

TEST(Charts, AxisBounds) {
    EXPECT_EQ(niceCeiling(0), 1);
    EXPECT_EQ(niceCeiling(37), 50);
    EXPECT_EQ(niceCeiling(100), 100);
    EXPECT_EQ(niceCeiling(1'200'000), 2'000'000);
}

/// Images of README.md: "make screenshots" runs this test on the home directory of tools/demo_home.py.
TEST(Documentation, Screenshots) {
    const QString folder = qEnvironmentVariable("AAM_README_SCREENSHOTS");
    if (folder.isEmpty()) GTEST_SKIP() << "AAM_README_SCREENSHOTS is not set";
    const Paths paths = Paths::forCurrentUser();
    Settings settings;
    settings.profile = "individual";
    settings.language = "en";
    settings.theme = "light";
    settings.updateChecksEnabled = false;
    settings.repositories = {paths.home + "/projects/weather-api"};
    ASSERT_OK(settings.save(paths.settingsFile()));
    auto context = AppContext::create(paths);
    ASSERT_OK(context);
    MainWindow window(*context);
    window.present();
    window.resize(1280, 860);
    bool done = false;
    window.synchronize(false, [&done] { done = true; });
    ASSERT_TRUE(waitFor([&done] { return done; }));
    const auto shoot = [&](const QString& page, const QString& name) {
        window.navigate(page);
        ASSERT_TRUE(waitFor([&] { return !window.tasks().isBusy(); }));
        QElapsedTimer settle;
        settle.start();
        waitFor([&] { return settle.elapsed() > 400; });
        window.grab().save(folder + u'/' + name + ".png");
    };
    for (const QString page : {"dashboard", "environment", "agents", "sessions", "repositories", "backup"})
        shoot(page, page);
    settings.theme = "dark";
    ASSERT_TRUE(window.applySettings(settings));
    shoot("dashboard", "dashboard-dark");
}
