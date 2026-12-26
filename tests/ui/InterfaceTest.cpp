// SPDX-License-Identifier: MIT
/// Drives the real windows on the "offscreen" platform, with a temporary home directory.
/// Set AAM_SCREENSHOTS to a directory to keep an image of every page.
#include "../unit/TestSupport.h"
#include "ui/FirstRunWizard.h"
#include "ui/MainWindow.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QRadioButton>
#include <QScrollArea>
#include <QTabWidget>
#include <QWheelEvent>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QListWidget>
#include <QScrollBar>
#include <QRegularExpression>
#include <QJsonObject>
#include <QJsonDocument>
#include <QTextBrowser>
#include <sys/time.h>
#include <thread>
#include <unistd.h>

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

void press(QWidget* widget, Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    widget->window()->activateWindow();
    widget->setFocus();
    for (const auto type : {QEvent::ShortcutOverride, QEvent::KeyPress, QEvent::KeyRelease}) {
        QKeyEvent event(type, key, modifiers);
        QApplication::sendEvent(widget, &event);
    }
}

/// One notch of a mouse wheel, sent as steps of @p delta: high-resolution wheels and touchpads send small ones.
void turnWheel(QWidget* widget, int notches, int delta) {
    const QPointF center = widget->rect().center();
    for (int sent = 0; sent < std::abs(notches) * 120; sent += delta) {
        QWheelEvent event(center, widget->mapToGlobal(center), {0, notches > 0 ? -delta : delta}, {0, notches > 0 ? -delta : delta}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(widget, &event);
    }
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
    const auto* command = page()->findChild<QLineEdit*>("resumeCommand");
    ASSERT_NE(command, nullptr);
    EXPECT_TRUE(command->isVisibleTo(page()));
    EXPECT_TRUE(command->text().endsWith("claude --resume aaaa-1111")) << command->text().toStdString();
    page()->findChild<QLineEdit*>()->setText("nothing matches this");
    EXPECT_TRUE(waitFor([this] { return page()->findChild<DataTable*>()->rowCount() == 0; }));
    page()->findChild<QLineEdit*>()->setText("aaaa-1111"); // An identifier also works.
    EXPECT_TRUE(waitFor([this] { return page()->findChild<DataTable*>()->rowCount() == 1; }));
}

TEST_F(InterfaceTest, SearchInsideASessionReachesTheHiddenMessages) {
    const QString stamp = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    QByteArray lines;
    for (int i = 0; i < 1000; ++i) {
        QString text = QStringLiteral("message %1\n    indented").arg(i);
        if (i == 10 || i == 500) text += QStringLiteral(" Clé  <b>needle</b>");
        if (i == 700) text = QString(20'000, u'x') + QStringLiteral(" the needle") + QString(9'000, u'y');
        lines += QJsonDocument(QJsonObject{{"type", "user"}, {"sessionId", "long-session"}, {"timestamp", stamp}, {"cwd", home("project")},
                                           {"message", QJsonObject{{"role", "user"}, {"content", text}}}}).toJson(QJsonDocument::Compact) + '\n';
    }
    put(".claude/projects/-p/long-session.jsonl", lines);
    openWindow();
    sync();
    window->navigate("sessions", "long-session");
    ASSERT_TRUE(waitFor([this] { return page()->findChild<DataTable*>()->rowCount() == 1; }));
    idle();
    auto* text = page()->findChild<QLineEdit*>("sessionSearch");
    auto* position = page()->findChild<QLabel*>("sessionSearchPosition");
    auto* tabs = page()->findChild<QTabWidget*>();
    tabs->setCurrentIndex(1);
    auto* view = tabs->currentWidget()->findChild<QTextBrowser*>();
    EXPECT_TRUE(text->text().isEmpty()) << "an identifier is not a text to look up";
    EXPECT_FALSE(view->toPlainText().contains("message 500"));
    // The highlighted text must be exactly the match, wherever it is.
    const auto current = [&] {
        for (const auto& mark : view->extraSelections())
            if (mark.format.foreground().style() != Qt::NoBrush) return mark.cursor.selectedText();
        return QString();
    };
    const auto visible = [&] {
        const QPoint center = view->cursorRect().center();
        return view->viewport()->rect().contains(center) && view->viewport()->visibleRegion().contains(center); // Also inside the page.
    };

    window->activateWindow();
    text->setFocus();
    ASSERT_TRUE(waitFor([&] { return text->hasFocus(); }));
    text->setText("NEEDLE");
    ASSERT_TRUE(waitFor([&] { return position->text() == u"1 of 3"; })) << position->text().toStdString();
    EXPECT_EQ(current(), QString("needle"));
    EXPECT_TRUE(visible());
    press(text, Qt::Key_Return);
    EXPECT_EQ(position->text(), QString("2 of 3"));
    EXPECT_TRUE(view->toPlainText().contains("message 500"));
    EXPECT_EQ(current(), QString("needle"));
    EXPECT_TRUE(visible());
    screenshot(*window, "session-search");
    press(text, Qt::Key_Return);
    EXPECT_EQ(position->text(), QString("3 of 3"));
    EXPECT_EQ(current(), QString("needle"));
    EXPECT_TRUE(visible());
    press(text, Qt::Key_Return);
    EXPECT_EQ(position->text(), QString("1 of 3"));
    press(text, Qt::Key_Return, Qt::ShiftModifier);
    EXPECT_EQ(position->text(), QString("3 of 3"));

    text->setText("cle <b>");
    EXPECT_TRUE(waitFor([&] { return position->text() == u"No match"; })); // Two spaces in the text.
    text->setText("cle");
    EXPECT_TRUE(waitFor([&] { return position->text() == u"1 of 2"; }));
    EXPECT_EQ(current(), QStringLiteral("Clé"));
    text->clear();
    EXPECT_TRUE(waitFor([&] { return position->text().isEmpty() && view->extraSelections().isEmpty(); }));

    // The words of the global search are looked up in the selected session.
    page()->findChild<QLineEdit*>()->setText("needle indented");
    EXPECT_TRUE(waitFor([&] { return text->text() == u"indented" && position->text().startsWith("1 of "); })) << text->text().toStdString();
}

TEST_F(InterfaceTest, TheWheelMovesEveryList) {
    openWindow();
    sync();
    window->resize(1240, 860);
    for (const PageInfo& info : pageRegistry()) {
        window->navigate(info.id);
        idle();
        auto* area = page()->findChild<QScrollArea*>();
        const auto check = [&](QAbstractScrollArea* list) {
            if (auto* table = dynamic_cast<QTableWidget*>(list)) { table->setSortingEnabled(false); table->setRowCount(0); table->setRowCount(80); }
            else if (auto* items = dynamic_cast<QListWidget*>(list)) { const QSignalBlocker b(items); for (int i = 0; i < 80; ++i) items->addItem("item"); }
            else if (auto* tree = dynamic_cast<QTreeWidget*>(list)) { for (int i = 0; i < 80; ++i) new QTreeWidgetItem(tree, {"item"}); }
            else if (auto* rich = dynamic_cast<QTextEdit*>(list)) rich->setPlainText(QString("line\n").repeated(200));
            else if (auto* plain = dynamic_cast<QPlainTextEdit*>(list)) { const QSignalBlocker b(plain); plain->setPlainText(QString("line\n").repeated(200)); }
            else return;
            list->setEnabled(true); // The editor waits for a file.
            QCoreApplication::processEvents();
            area->ensureWidgetVisible(list);
            for (const int delta : {120, 15}) {
                list->verticalScrollBar()->setValue(0);
                const int before = area->verticalScrollBar()->value();
                turnWheel(list->viewport(), 2, delta);
                const int down = list->verticalScrollBar()->value();
                EXPECT_GT(down, 0) << info.id << ' ' << list->metaObject()->className() << " ignores the wheel, step " << delta;
                EXPECT_EQ(area->verticalScrollBar()->value(), before) << info.id << ": the page moved instead of the list";
                turnWheel(list->viewport(), -1, delta);
                EXPECT_LT(list->verticalScrollBar()->value(), down) << info.id;
            }
        };
        // Over a drop-down list, the page moves and the value stays.
        for (auto* box : page()->findChildren<QComboBox*>()) {
            if (!box->isVisible() || box->count() < 2) continue;
            const int index = box->currentIndex();
            QWheelEvent event({5, 5}, box->mapToGlobal(QPointF(5, 5)), {}, {0, -120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(box, &event);
            EXPECT_FALSE(event.isAccepted()) << "the page must receive it";
            EXPECT_EQ(box->focusPolicy(), Qt::StrongFocus);
            EXPECT_EQ(box->currentIndex(), index) << info.id;
        }
        if (area->verticalScrollBar()->maximum() > 0) {
            area->verticalScrollBar()->setValue(0);
            turnWheel(area->viewport(), 1, 120); // Qt does not propagate a synthetic event to the parents.
            EXPECT_GT(area->verticalScrollBar()->value(), 0) << info.id << ": the page ignores the wheel";
        }
        for (auto* list : page()->findChildren<QAbstractScrollArea*>()) if (list->isVisible()) check(list);
        for (auto* tabs : page()->findChildren<QTabWidget*>())
            for (int i = 1; i < tabs->count(); ++i) {
                tabs->setCurrentIndex(i);
                QList<QAbstractScrollArea*> lists = tabs->currentWidget()->findChildren<QAbstractScrollArea*>();
                if (auto* self = qobject_cast<QAbstractScrollArea*>(tabs->currentWidget())) lists << self;
                for (auto* list : lists) if (list->isVisible()) check(list);
            }
    }
}

TEST_F(InterfaceTest, ABackgroundRefreshKeepsThePlaceInTheSessions) {
    const QByteArray stamp = QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toUtf8();
    for (int i = 0; i < 40; ++i)
        put(QStringLiteral(".claude/projects/-p/bbbb-%1.jsonl").arg(i), R"({"type":"user","sessionId":"bbbb-)" + QByteArray::number(i) + R"(","timestamp":")" + stamp + R"(","message":{"role":"user","content":"hello"}})" + '\n');
    openWindow();
    sync();
    window->navigate("sessions");
    auto* table = page()->findChild<DataTable*>();
    ASSERT_TRUE(waitFor([&] { return table->rowCount() == 41; }));
    idle();
    table->selectRow(20);
    idle();
    table->verticalScrollBar()->setValue(500);
    const QString id = table->item(20, table->columnCount() - 1)->text();
    sync();
    idle();
    EXPECT_EQ(table->item(table->currentRow(), table->columnCount() - 1)->text(), id);
    EXPECT_EQ(table->verticalScrollBar()->value(), 500);
    page()->findChild<QLineEdit*>()->setText("hello"); // Another search starts from the top.
    ASSERT_TRUE(waitFor([&] { return table->rowCount() == 40; }));
    EXPECT_EQ(table->verticalScrollBar()->value(), 0);
    EXPECT_EQ(table->currentRow(), 0);
}

TEST_F(InterfaceTest, ExternalChangesAreAnnouncedUntilTheResync) {
    settings.updateChecksEnabled = false;
    put(".claude/commands/open.md", "first");
    openWindow();
    sync();
    window->start();
    auto* banner = window->findChild<QFrame*>("changes");
    EXPECT_FALSE(banner->isVisible());

    const auto check = [&](std::size_t expected) {
        return waitFor([&] { window->checkChanges(); QCoreApplication::processEvents(); return window->changes().size() == expected; });
    };
    // A change made here is not an external one, whatever the page that did it.
    window->navigate("editor");
    idle();
    ASSERT_TRUE(check(0));
    auto* tree = page()->findChild<QTreeWidget*>();
    auto* text = page()->findChild<QPlainTextEdit*>();
    const auto select = [&] {
        for (QTreeWidgetItemIterator it(tree); *it; ++it)
            if ((*it)->toolTip(0) == home(".claude/commands/open.md")) tree->setCurrentItem(*it);
    };
    select();
    ASSERT_EQ(text->toPlainText(), QString("first"));
    text->setPlainText("ours");
    text->document()->setModified(true);
    button(page(), "Save")->click();
    idle();
    ASSERT_EQ(get(".claude/commands/open.md"), QByteArray("ours"));
    QElapsedTimer settle;
    settle.start();
    waitFor([&] { return settle.elapsed() > 1500; });
    ASSERT_TRUE(check(0));
    EXPECT_FALSE(banner->isVisible());

    put(".claude/projects/-p/cccc-1.jsonl", get(".claude/projects/-p/aaaa-1111.jsonl").replace("aaaa-1111", "cccc-1"));
    put(".claude/skills/extra/SKILL.md", "---\nname: extra\ndescription: d\n---\n");
    put(".claude/commands/open.md", "theirs");
    ASSERT_TRUE(check(3));
    EXPECT_TRUE(banner->isVisible());
    const QString message = banner->findChild<QLabel*>()->text();
    EXPECT_TRUE(message.contains("Sessions: 1 new")) << message.toStdString();
    EXPECT_TRUE(message.contains("Skills and files: 1 new, 1 modified")) << message.toStdString();
    window->navigate("sessions");
    idle();
    screenshot(*window, "changes");
    window->resize(600, 820);
    settle.start();
    waitFor([&] { return settle.elapsed() > 300; });
    screenshot(*window, "changes-600");
    window->resize(1240, 820);
    ASSERT_TRUE(window->reloadContext()); // Another interface, same news.
    idle();
    banner = window->centralWidget()->findChild<QFrame*>("changes");
    ASSERT_TRUE(check(3));
    EXPECT_TRUE(banner->isVisible());

    button(banner, "Later")->click();
    EXPECT_FALSE(banner->isVisible());
    ASSERT_TRUE(check(3));
    EXPECT_FALSE(banner->isVisible());
    put(".claude/skills/other/SKILL.md", "---\nname: other\ndescription: d\n---\n");
    ASSERT_TRUE(check(4));
    EXPECT_TRUE(banner->isVisible());

    window->navigate("editor");
    idle();
    tree = page()->findChild<QTreeWidget*>();
    text = page()->findChild<QPlainTextEdit*>();
    select();
    put(".claude/commands/open.md", "theirs again");
    button(banner, "Resync")->click();
    ASSERT_TRUE(waitFor([&] { return window->changes().empty() && !popup(); }));
    idle();
    EXPECT_FALSE(banner->isVisible());
    EXPECT_EQ(text->toPlainText(), QString("theirs again")) << "the open file follows the disk";
    text->setPlainText("typing");
    text->document()->setModified(true);
    put(".claude/commands/open.md", "once more");
    sync();
    EXPECT_EQ(text->toPlainText(), QString("typing"));
    text->document()->setModified(false);
    window->navigate("sessions", "parser");
    EXPECT_TRUE(waitFor([this] { return page()->findChild<DataTable*>()->rowCount() == 2; }));
}

TEST_F(InterfaceTest, EachLaunchOffersAResync) {
    settings.updateChecksEnabled = false;
    openWindow();
    sync();
    window.reset();
    put(".claude/skills/extra/SKILL.md", "---\nname: extra\ndescription: d\n---\n");
    openWindow();
    window->start();
    ASSERT_TRUE(window->lastSync()) << "the last known state is shown at once";
    auto* banner = window->findChild<QFrame*>("changes");
    EXPECT_TRUE(banner->isVisible());
    ASSERT_TRUE(waitFor([this] { return window->changes().size() == 1; }));
    EXPECT_TRUE(banner->findChild<QLabel*>()->text().contains("Skills and files: 1 new"));
    screenshot(*window, "launch");
    sync();
    EXPECT_FALSE(banner->isVisible());

    window.reset();
    openWindow(); // Nothing changed: the offer remains.
    window->start();
    idle();
    banner = window->findChild<QFrame*>("changes");
    EXPECT_TRUE(banner->isVisible());
    button(banner, "Later")->click();
    EXPECT_FALSE(banner->isVisible());
}

TEST_F(InterfaceTest, WorkingFilesAreInspectedAndDeleted) {
    const QString root = QStringLiteral("tmp/claude-%1/-p/").arg(::getuid());
    put(root + "aaaa-1111/tasks/build.log", "first line\nsecond line");
    put(root + "aaaa-1111/tasks/keep.txt", "keep");
    put(root + "bbbb-2222/tasks/old.log", QByteArray(50'000, 'x'));
    put(root + "cccc-3333/tasks/busy.log", "busy");
    const timeval past[] = {{QDateTime::currentSecsSinceEpoch() - 3600, 0}, {QDateTime::currentSecsSinceEpoch() - 3600, 0}};
    for (const char* file : {"aaaa-1111/tasks/build.log", "aaaa-1111/tasks/keep.txt", "bbbb-2222/tasks/old.log"})
        ASSERT_EQ(::utimes(QFile::encodeName(home(root + file)).constData(), past), 0);
    openWindow();
    sync();
    window->navigate("workfiles");
    idle();
    auto* tree = page()->findChild<QTreeWidget*>("workFiles");
    ASSERT_NE(tree, nullptr);
    ASSERT_EQ(tree->topLevelItemCount(), 3);
    const auto top = [tree](const QString& text) {
        for (int i = 0; i < tree->topLevelItemCount(); ++i)
            if (tree->topLevelItem(i)->text(0).contains(text)) return tree->topLevelItem(i);
        return static_cast<QTreeWidgetItem*>(nullptr);
    };
    EXPECT_TRUE(tree->topLevelItem(0)->text(0).contains("bbbb-2222")); // The largest first.
    QTreeWidgetItem* known = top("parser"); // Title of the indexed session.
    ASSERT_NE(known, nullptr);
    EXPECT_EQ(known->text(4), home("project"));
    ASSERT_NE(top("cccc-3333"), nullptr);
    EXPECT_FALSE(top("cccc-3333")->flags().testFlag(Qt::ItemIsUserCheckable)); // Just written.

    known->setExpanded(true);
    idle();
    ASSERT_EQ(known->childCount(), 1);
    known->child(0)->setExpanded(true);
    idle();
    ASSERT_EQ(known->child(0)->childCount(), 2);
    QTreeWidgetItem* log = known->child(0)->child(known->child(0)->child(0)->text(0) == u"build.log" ? 0 : 1);
    tree->setCurrentItem(log);
    idle();
    EXPECT_EQ(page()->findChild<QPlainTextEdit*>("workPreview")->toPlainText(), QString("first line\nsecond line"));
    log->setCheckState(0, Qt::Checked);
    EXPECT_EQ(known->checkState(0), Qt::PartiallyChecked);
    window->resize(1240, 900);
    screenshot(*window, "workfiles-expanded");

    const auto answer = [](const QString& choice) {
        QTimer::singleShot(0, [choice] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            ASSERT_NE(box, nullptr);
            for (QAbstractButton* candidate : box->buttons())
                if (candidate->text() == choice) return candidate->click();
            ADD_FAILURE() << "no answer " << choice.toStdString();
            box->reject();
        });
    };
    QPushButton *selected = nullptr, *all = nullptr;
    for (QPushButton* candidate : page()->findChildren<QPushButton*>()) {
        if (candidate->text().startsWith("Delete the selection")) selected = candidate;
        if (candidate->text() == "Delete everything") all = candidate;
    }
    ASSERT_TRUE(selected && all && selected->isEnabled());
    answer("Cancel");
    selected->click();
    idle();
    EXPECT_TRUE(QFileInfo::exists(home(root + "aaaa-1111/tasks/build.log")));
    answer("Delete");
    selected->click();
    idle();
    EXPECT_FALSE(QFileInfo::exists(home(root + "aaaa-1111/tasks/build.log")));
    EXPECT_TRUE(QFileInfo::exists(home(root + "aaaa-1111/tasks/keep.txt")));
    EXPECT_FALSE(selected->isEnabled());

    answer("Delete");
    all->click();
    idle();
    EXPECT_FALSE(QFileInfo::exists(home(root + "aaaa-1111")));
    EXPECT_FALSE(QFileInfo::exists(home(root + "bbbb-2222")));
    EXPECT_TRUE(QFileInfo::exists(home(root + "cccc-3333/tasks/busy.log")));
    EXPECT_EQ(tree->topLevelItemCount(), 1);
    EXPECT_FALSE(all->isEnabled());
    EXPECT_TRUE(QFileInfo::exists(home("project/README.md")));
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

TEST_F(InterfaceTest, AnnouncementsAreChosenByAgent) {
    openWindow();
    window->navigate("hooks", home("project"));
    idle();
    QTimer::singleShot(0, [] {
        QWidget* dialog = QApplication::activeModalWidget();
        ASSERT_NE(dialog, nullptr);
        ASSERT_EQ(dialog->objectName(), QString("announcements"));
        dialog->findChild<QCheckBox*>("claude-code/sound")->setChecked(true);
        dialog->findChild<QCheckBox*>("codex/speech")->setChecked(true);
        dialog->findChild<QCheckBox*>("say/agent")->setChecked(true);
        auto* language = dialog->findChild<QComboBox*>("speechLanguage");
        language->setCurrentIndex(language->findData("fr"));
        EXPECT_TRUE(dialog->findChild<QLabel*>("speechExample")->text().contains("Tâche terminée. "));
        QCoreApplication::processEvents();
        screenshot(*dialog, "announcements");
        button(dialog, "Save")->click();
    });
    button(page(), "End-of-task announcements…")->click();
    idle();
    const auto configured = window->context()->announcer.configured(home("project"));
    ASSERT_OK(configured);
    ASSERT_EQ(configured->size(), 2u);
    for (const Announcement& a : *configured) {
        if (a.kind == AnnouncementKind::Speech) {
            EXPECT_EQ(a, (Announcement{AnnouncementKind::Speech, "codex", "fr", {}, {"agent", "summary"}}));
        } else {
            EXPECT_EQ(a.productId, QString("claude-code"));
        }
    }
    EXPECT_EQ(page()->findChild<DataTable*>()->rowCount(), 2);
    EXPECT_TRUE(window->context()->announcer.configured({})->empty());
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

TEST_F(InterfaceTest, LinksOpenInTheChosenBrowser) {
    const QString opened = home("opened");
    put("bin/firefox", "#!/bin/sh\nprintf %s \"$1\" > '" + opened.toUtf8() + ".tmp' && mv '" + opened.toUtf8() + ".tmp' '" + opened.toUtf8() + "'\n");
    ASSERT_TRUE(QFile::setPermissions(home("bin/firefox"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    const QByteArray path = qgetenv("PATH");
    qputenv("PATH", home("bin").toUtf8() + ':' + path);
    openWindow();
    window->navigate("settings");
    auto* browser = page()->findChild<QComboBox*>("browser");
    ASSERT_NE(browser, nullptr);
    browser->setCurrentIndex(browser->findData("firefox"));
    button(page(), "Save")->click();
    idle();
    EXPECT_EQ(Settings::load(paths.settingsFile())->browser, QString("firefox"));
    QDesktopServices::openUrl(QUrl("https://example.com/session"));
    EXPECT_TRUE(waitFor([&] { return QFile::exists(opened); }));
    qputenv("PATH", path);
    QFile file(opened);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(file.readAll(), QByteArray("https://example.com/session"));
}

TEST_F(InterfaceTest, TheSessionPageOpensEvenWithoutRemoteControl) {
    const QString opened = home("opened");
    put("bin/firefox", "#!/bin/sh\nprintf %s \"$1\" > '" + opened.toUtf8() + ".tmp' && mv '" + opened.toUtf8() + ".tmp' '" + opened.toUtf8() + "'\n");
    ASSERT_TRUE(QFile::setPermissions(home("bin/firefox"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    const QByteArray path = qgetenv("PATH");
    qputenv("PATH", home("bin").toUtf8() + ':' + path);
    settings.browser = "firefox";
    openWindow();
    sync();
    const auto show = [this] {
        window->navigate("dashboard");
        window->navigate("sessions", "aaaa-1111");
        idle();
        ASSERT_TRUE(waitFor([this] { return page()->findChild<DataTable*>()->rowCount() == 1; }));
        idle();
    };
    show();
    auto* notice = page()->findChild<QLabel*>("webNotice");
    ASSERT_NE(notice, nullptr);
    EXPECT_FALSE(notice->isVisibleTo(page()));
    put(".claude/policy-limits.json", R"({"restrictions": {"allow_remote_control": {"allowed": false}}})");
    ASSERT_TRUE(window->reloadContext()); // Selects the session again.
    show();
    notice = page()->findChild<QLabel*>("webNotice");
    ASSERT_NE(notice, nullptr);
    EXPECT_TRUE(notice->isVisibleTo(page()));
    screenshot(*window, "sessions-blocked");
    ASSERT_TRUE(button(page(), "Resume in the browser")->isEnabled());
    button(page(), "Resume in the browser")->click();
    EXPECT_TRUE(waitFor([&] { return QFile::exists(opened); }));
    qputenv("PATH", path);
    QFile file(opened);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(file.readAll(), QByteArray("https://claude.ai/chat/aaaa-1111"));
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

TEST(Formats, SizesUseTheUnitsOfTheLanguage) {
    const auto units = [](const char* language) {
        I18n::instance().setLanguage(language);
        QStringList list;
        for (const qint64 value : {512LL, 4LL << 10, 5LL << 20, 29LL << 30, 3LL << 40}) list << formatBytes(value).section(QRegularExpression("\\s"), -1);
        return list;
    };
    EXPECT_EQ(units("fr"), (QStringList{"o", "Ko", "Mo", "Go", "To"}));
    // Always the largest unit that keeps a value of at least one.
    EXPECT_EQ(formatBytes((1LL << 30) - (1LL << 20)).section(QRegularExpression("\\s"), -1), QString("Mo"));
    EXPECT_TRUE(formatBytes(1LL << 30).startsWith("1,0"));
    EXPECT_TRUE(formatBytes(1LL << 30).endsWith("Go"));
    EXPECT_EQ(units("en"), (QStringList{"bytes", "kB", "MB", "GB", "TB"}));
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
