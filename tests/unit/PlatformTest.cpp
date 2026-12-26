// SPDX-License-Identifier: MIT
#include "TestSupport.h"
#include "platform/Autostart.h"
#include "platform/Browser.h"
#include "platform/Terminal.h"

#include <QElapsedTimer>
#include <thread>

using namespace aam;
using namespace aam::test;

struct DistroCase { const char* id; const char* like; DistroFamily family; const char* command; };
class Distro : public ::testing::TestWithParam<DistroCase> {};
TEST_P(Distro, FamilyAndInstallCommand) {
    SystemInfo info;
    info.family = SystemInfo::familyOf(GetParam().id, GetParam().like);
    EXPECT_EQ(info.family, GetParam().family);
    EXPECT_EQ(info.installCommand({"git"}).value(0), QString(GetParam().command));
}
INSTANTIATE_TEST_SUITE_P(Supported, Distro, ::testing::Values(
    DistroCase{"debian", "", DistroFamily::Debian, "apt-get"}, DistroCase{"ubuntu", "debian", DistroFamily::Debian, "apt-get"},
    DistroCase{"linuxmint", "ubuntu debian", DistroFamily::Debian, "apt-get"}, DistroCase{"fedora", "", DistroFamily::RedHat, "dnf"},
    DistroCase{"rhel", "fedora", DistroFamily::RedHat, "dnf"}, DistroCase{"rocky", "rhel centos fedora", DistroFamily::RedHat, "dnf"},
    DistroCase{"gentoo", "", DistroFamily::Gentoo, "emerge"}, DistroCase{"pop", "ubuntu debian", DistroFamily::Debian, "apt-get"},
    DistroCase{"arch", "", DistroFamily::Unknown, ""}));

TEST(SystemInfoTest, ParsesOsRelease) {
    const auto values = SystemInfo::parseOsRelease("# comment\nID=ubuntu\nPRETTY_NAME=\"Ubuntu 22.04.5 LTS\"\nNAME='Mint \"x\"'\nbroken\n=x\n");
    EXPECT_EQ(values.value("ID"), QString("ubuntu"));
    EXPECT_EQ(values.value("PRETTY_NAME"), QString("Ubuntu 22.04.5 LTS"));
    EXPECT_EQ(values.size(), 3);
}

TEST(SystemInfoTest, NormalizesDesktops) {
    const std::vector<std::pair<const char*, const char*>> cases = {{"ubuntu:GNOME", "GNOME"}, {"KDE", "KDE"}, {"X-Cinnamon", "Cinnamon"}, {"Budgie:GNOME", "Budgie"}, {"XFCE", "XFCE"}, {"LXDE", "LXDE"}, {"", "unknown"}, {"Weird", "Weird"}};
    for (const auto& [value, expected] : cases)
        EXPECT_EQ(SystemInfo::normalizeDesktop(value), QString(expected));
    EXPECT_TRUE(SystemInfo::detect().report().contains("Qt:"));
}

TEST(Process, CapturesOutputAndExitCode) {
    ProcessRunner runner;
    QStringList lines;
    const auto output = runner.run({"sh", {"-c", "echo out; echo err >&2; printf tail; exit 3"}}, TaskContext([&](const QString& l) { lines << l; }));
    ASSERT_OK(output);
    EXPECT_EQ(output->exitCode, 3);
    EXPECT_EQ(output->standardOutput, QString("out\ntail"));
    EXPECT_EQ(output->standardError, QString("err\n"));
    EXPECT_EQ(lines.size(), 3);
    EXPECT_ERROR(runner.runChecked({"sh", {"-c", "echo boom >&2; exit 1"}}), ErrorCode::ProcessFailed);
}

TEST(Process, PassesInputEnvironmentAndDirectory) {
    ProcessRunner runner;
    Command command{"sh", {"-c", "cat; echo \"$AAM_X\"; pwd"}};
    command.input = "in\n";
    command.environment.insert("AAM_X", "value");
    command.workingDirectory = "/usr";
    EXPECT_EQ(runner.run(command)->standardOutput, QString("in\nvalue\n/usr\n"));
}

TEST(Process, ReportsMissingTimeoutAndCrash) {
    ProcessRunner runner;
    EXPECT_ERROR(runner.run({"/nonexistent/x", {}}), ErrorCode::DependencyMissing);
    Command slow{"sleep", {"30"}};
    slow.timeoutMs = 200;
    EXPECT_ERROR(runner.run(slow), ErrorCode::Timeout);
    EXPECT_ERROR(runner.run({"sh", {"-c", "kill -SEGV $$"}}), ErrorCode::ProcessFailed);
}

TEST(Process, CanBeCancelled) {
    ProcessRunner runner;
    TaskContext task;
    std::thread canceller([task] { std::this_thread::sleep_for(std::chrono::milliseconds(150)); task.cancel(); });
    QElapsedTimer clock;
    clock.start();
    EXPECT_ERROR(runner.run({"sleep", {"30"}}, task), ErrorCode::Cancelled);
    canceller.join();
    EXPECT_LT(clock.elapsed(), 5000);
}

TEST(Http, ProxyExceptions) {
    EXPECT_TRUE(bypassesProxy("git.corp.example", "localhost, .corp.example"));
    EXPECT_TRUE(bypassesProxy("corp.example", ".corp.example"));
    EXPECT_FALSE(bypassesProxy("notcorp.example", ".corp.example"));
    EXPECT_TRUE(bypassesProxy("anything", "*"));
    EXPECT_FALSE(bypassesProxy("host", ""));
}

TEST(Http, RefusesClearText) {
    HttpClient client{Settings{}};
    EXPECT_ERROR(client.get(QUrl("http://example.com")), ErrorCode::InvalidArgument);
    EXPECT_ERROR(client.get(QUrl("file:///etc/passwd")), ErrorCode::InvalidArgument);
}

TEST(Terminal, PrefersTheChoiceThenTheDesktop) {
    FakeRunner runner;
    runner.executables = {{"gnome-terminal", "/usr/bin/gnome-terminal"}, {"konsole", "/usr/bin/konsole"}, {"xterm", "/usr/bin/xterm"}};
    const TerminalLauncher launcher(runner);
    Command command{"aamctl", {"run", "x", "--", "it's"}};
    command.workingDirectory = "/my dir";
    EXPECT_EQ(launcher.wrap(command, {}, "KDE")->program, QString("/usr/bin/konsole"));
    EXPECT_EQ(launcher.wrap(command, "xterm", "KDE")->program, QString("/usr/bin/xterm"));
    const auto gnome = launcher.wrap(command, {}, "GNOME");
    ASSERT_OK(gnome);
    EXPECT_EQ(gnome->arguments.first(), QString("--"));
    EXPECT_TRUE(gnome->arguments.last().startsWith("cd '/my dir' || exit 1; aamctl run x -- 'it'\\''s'; exec"));
    runner.executables.clear();
    EXPECT_ERROR(launcher.wrap(command, {}, "GNOME"), ErrorCode::DependencyMissing);
}

TEST(Terminal, TerminatorReceivesTheRestOfTheCommandLine) {
    FakeRunner runner;
    runner.executables = {{"terminator", "/usr/bin/terminator"}, {"gnome-terminal", "/usr/bin/gnome-terminal"}};
    const TerminalLauncher launcher(runner);
    ASSERT_EQ(launcher.available().size(), 2U);
    const auto command = launcher.wrap({"aamctl", {"run"}}, "terminator", "GNOME");
    ASSERT_OK(command);
    EXPECT_EQ(command->program, QString("/usr/bin/terminator"));
    EXPECT_EQ(command->arguments.mid(0, 3), QStringList({"-x", "sh", "-c"}));
}

TEST(Browser, OpensOnlyWebAddressesInAKnownBrowser) {
    FakeRunner runner;
    runner.executables = {{"google-chrome", "/usr/bin/google-chrome"}, {"google-chrome-stable", "/usr/bin/google-chrome-stable"}, {"evil", "/usr/bin/evil"}};
    const BrowserLauncher launcher(runner);
    ASSERT_EQ(launcher.available().size(), 1U); // One line for the two names of a browser.
    EXPECT_EQ(launcher.available()[0].name, QString("Google Chrome"));
    const auto command = launcher.command(QUrl("https://example.com/a?b=c d"), "google-chrome");
    ASSERT_OK(command);
    EXPECT_EQ(command->program, QString("/usr/bin/google-chrome"));
    EXPECT_EQ(command->arguments, QStringList{"https://example.com/a?b=c%20d"});
    EXPECT_ERROR(launcher.command(QUrl("file:///etc/passwd"), "google-chrome"), ErrorCode::InvalidArgument);
    EXPECT_ERROR(launcher.command(QUrl("https://example.com"), "firefox"), ErrorCode::DependencyMissing);
    EXPECT_ERROR(launcher.command(QUrl("https://example.com"), "evil"), ErrorCode::DependencyMissing);
}

TEST(Autostart, CreatesAndRemovesTheEntry) {
    QTemporaryDir config;
    EXPECT_FALSE(autostart::isEnabled(config.path()));
    ASSERT_OK(autostart::setEnabled(config.path(), "/opt/my \"app\" 100%/aam", true));
    EXPECT_TRUE(autostart::isEnabled(config.path()));
    const auto text = readFile(autostart::file(config.path()));
    ASSERT_OK(text);
    EXPECT_TRUE(text->contains("Exec=\"/opt/my \\\"app\\\" 100%%/aam\" --tray")) << text->toStdString();
    ASSERT_OK(writeFile(autostart::file(config.path()), "[Desktop Entry]\nHidden=true\n"));
    EXPECT_FALSE(autostart::isEnabled(config.path())) << "disabled by the desktop";
    ASSERT_OK(autostart::setEnabled(config.path(), "aam", false));
    ASSERT_OK(autostart::setEnabled(config.path(), "aam", false));
    EXPECT_FALSE(QFile::exists(autostart::file(config.path())));
}

TEST(TaskContext, ScalesTheProgressOfAPart) {
    std::vector<int> seen;
    const TaskContext whole({}, [&seen](int done, int total) { seen.push_back(100 * done / total); });
    const TaskContext part = whole.scaled(40, 60);
    part.advance(0, 10);
    part.advance(5, 10);
    part.advance(10, 10);
    part.advance(1, 0); // Unknown size: no progress rather than a division by zero.
    EXPECT_EQ(seen, (std::vector<int>{40, 50, 60}));
    part.cancel();
    EXPECT_TRUE(whole.isCancelled()) << "the cancellation is shared";
}
