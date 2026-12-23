// SPDX-License-Identifier: MIT
#include "repo/RepoScanner.h"

#include "core/FileUtil.h"
#include "core/Redactor.h"

#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <algorithm>
#include <array>

namespace aam {
namespace {

const QHash<QString, QString>& languageByExtension() {
    static const QHash<QString, QString> table = {
        {"c", "C"}, {"h", "C/C++ header"}, {"cpp", "C++"}, {"cc", "C++"}, {"cxx", "C++"}, {"hpp", "C++"}, {"hh", "C++"},
        {"py", "Python"}, {"rs", "Rust"}, {"go", "Go"}, {"java", "Java"}, {"kt", "Kotlin"}, {"js", "JavaScript"}, {"jsx", "JavaScript"},
        {"mjs", "JavaScript"}, {"ts", "TypeScript"}, {"tsx", "TypeScript"}, {"rb", "Ruby"}, {"php", "PHP"}, {"cs", "C#"}, {"swift", "Swift"},
        {"sh", "Shell"}, {"bash", "Shell"}, {"pl", "Perl"}, {"lua", "Lua"}, {"scala", "Scala"}, {"dart", "Dart"}, {"qml", "QML"},
        {"html", "HTML"}, {"css", "CSS"}, {"scss", "CSS"}, {"sql", "SQL"}, {"tf", "Terraform"}, {"asm", "Assembly"}, {"s", "Assembly"},
        {"bb", "BitBake"}, {"bbappend", "BitBake"}, {"zig", "Zig"}, {"ex", "Elixir"}, {"exs", "Elixir"}};
    return table;
}

/// A file that reveals a tool, with the commands it implies.
struct Marker {
    const char* file;
    const char* tool;
    const char* build;
    const char* test;
};

constexpr std::array kBuild = {
    Marker{"CMakeLists.txt", "CMake", "cmake -B build && cmake --build build", "ctest --test-dir build --output-on-failure"},
    Marker{"meson.build", "Meson", "meson setup build && meson compile -C build", "meson test -C build"},
    Marker{"Cargo.toml", "Cargo", "cargo build", "cargo test"},
    Marker{"go.mod", "Go modules", "go build ./...", "go test ./..."},
    Marker{"package.json", "npm", "npm run build", "npm test"},
    Marker{"pyproject.toml", "Python project", "", "python3 -m pytest"},
    Marker{"setup.py", "setuptools", "", "python3 -m pytest"},
    Marker{"pom.xml", "Maven", "mvn package", "mvn test"},
    Marker{"build.gradle", "Gradle", "./gradlew build", "./gradlew test"},
    Marker{"build.gradle.kts", "Gradle", "./gradlew build", "./gradlew test"},
    Marker{"configure.ac", "Autotools", "./configure && make", "make check"},
    Marker{"Makefile", "Make", "make", "make test"},
};

} // namespace

int RepoReport::score() const {
    int total = 0;
    int earned = 0;
    for (const ReadinessItem& item : readiness) {
        total += item.points;
        earned += item.met ? item.points : 0;
    }
    return total == 0 ? 0 : earned * 100 / total;
}

Result<RepoReport> RepoScanner::scan(const QString& path, const TaskContext& task) const {
    const auto top = m_runner.run({"git", {"-C", path, "rev-parse", "--show-toplevel"}});
    if (!top)
        return std::unexpected(top.error());
    if (!top->ok())
        return fail(ErrorCode::InvalidArgument, QStringLiteral("Not a Git working tree"), path);
    RepoReport report;
    report.path = top->standardOutput.trimmed();
    if (const auto branch = m_runner.run({"git", {"-C", path, "symbolic-ref", "--short", "-q", "HEAD"}}))
        report.branch = branch->standardOutput.trimmed();
    if (const auto remote = m_runner.run({"git", {"-C", path, "remote", "get-url", "origin"}}); remote && remote->ok())
        report.remote = redactSecrets(remote->standardOutput.trimmed());

    // Tracked files plus new files that are not ignored: never node_modules or build trees.
    const auto listing = m_runner.runChecked({"git", {"-C", report.path, "ls-files", "-z", "--cached", "--others", "--exclude-standard"}});
    if (!listing)
        return std::unexpected(listing.error());
    const QStringList files = listing->standardOutput.split(QChar(0), Qt::SkipEmptyParts);
    report.fileCount = static_cast<int>(files.size());
    QHash<QString, qint64> sizes;
    QSet<QString> top_level;
    bool tests = false;
    for (const QString& file : files) {
        if (task.isCancelled())
            return fail(ErrorCode::Cancelled, QStringLiteral("Operation cancelled"));
        const QString suffix = file.section(u'/', -1).section(u'.', 1).section(u'.', -1).toLower();
        if (const auto it = languageByExtension().constFind(suffix); it != languageByExtension().cend())
            sizes[*it] += QFileInfo(report.path + u'/' + file).size();
        if (!file.contains(u'/'))
            top_level.insert(file);
        tests |= file.contains(QStringLiteral("test"), Qt::CaseInsensitive) || file.contains(QStringLiteral("spec"), Qt::CaseInsensitive);
        if (file.startsWith(QStringLiteral(".github/workflows/")) && !report.ci.contains("GitHub Actions"))
            report.ci << "GitHub Actions";
        const QString name = file.section(u'/', -1);
        if ((name.startsWith(QStringLiteral("Dockerfile")) || name == u"Containerfile") && !report.containers.contains(name))
            report.containers << name;
    }
    if (top_level.contains(".gitlab-ci.yml")) report.ci << "GitLab CI";
    if (top_level.contains("Jenkinsfile")) report.ci << "Jenkins";
    qint64 total = 0;
    for (const qint64 size : sizes)
        total += size;
    for (auto it = sizes.cbegin(); it != sizes.cend() && total > 0; ++it)
        report.languages.emplace_back(it.key(), 100.0 * static_cast<double>(it.value()) / static_cast<double>(total));
    std::ranges::sort(report.languages, [](const auto& a, const auto& b) { return a.second > b.second; });

    for (const Marker& marker : kBuild) {
        if (!top_level.contains(QLatin1String(marker.file)))
            continue;
        report.buildSystems << QLatin1String(marker.tool);
        if (report.buildCommand.isEmpty()) report.buildCommand = QLatin1String(marker.build);
        if (report.testCommand.isEmpty() && tests) report.testCommand = QLatin1String(marker.test);
    }
    if (tests && !report.testCommand.isEmpty())
        report.testTools << (report.testCommand.contains(QStringLiteral("pytest")) ? QStringLiteral("pytest") : report.testCommand.section(u' ', 0, 0));
    const auto hasPrefix = [&](const QString& prefix) {
        return std::ranges::any_of(top_level, [&](const QString& f) { return f.startsWith(prefix, Qt::CaseInsensitive); });
    };
    report.hasReadme = hasPrefix("README");
    report.hasLicense = hasPrefix("LICENSE") || hasPrefix("COPYING");

    const auto exists = [&](const QString& relative) { return !relative.isEmpty() && QFileInfo::exists(report.path + u'/' + relative); };
    bool instructions = false;
    bool skills = false;
    for (const Product* agent : m_catalog.agents()) {
        const FileSpec& f = agent->files;
        if (exists(f.projectInstructions) || exists(f.projectSettings) || exists(f.projectSkills))
            report.agents << agent->id;
        instructions |= exists(f.projectInstructions);
        skills |= exists(f.projectSkills);
    }
    const auto ignore = readFile(report.path + "/.gitignore");
    const bool ignoresEnv = ignore && ignore->contains(".env");
    report.readiness = {
        {"instructions", QStringLiteral("Agent instructions are present"), 25, instructions, "instructions"},
        {"build", QStringLiteral("A build system or project file was recognized"), 10, !report.buildSystems.isEmpty(), {}},
        {"tests", QStringLiteral("Automated tests exist"), 15, tests, {}},
        {"ci", QStringLiteral("Continuous integration is configured"), 10, !report.ci.isEmpty(), {}},
        {"readme", QStringLiteral("A README exists"), 10, report.hasReadme, {}},
        {"hooks", QStringLiteral("Hooks are declared"), 10, exists(".aam/hooks.json") || exists(".pre-commit-config.yaml") || exists(".husky"), "git-secrets"},
        {"skills", QStringLiteral("Project skills are available"), 10, skills, "skill-review"},
        {"secrets", QStringLiteral("Environment files are ignored by Git"), 10, ignoresEnv, "gitignore"},
    };
    return report;
}

} // namespace aam
