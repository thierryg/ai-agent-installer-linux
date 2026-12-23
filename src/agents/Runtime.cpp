// SPDX-License-Identifier: MIT
#include "agents/Runtime.h"

#include "core/FileUtil.h"
#include "core/Version.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>

namespace aam {

QString RuntimeProvider::checksumFor(const QString& shasums, const QString& fileName) {
    for (const QString& line : shasums.split(u'\n')) {
        const QStringList fields = line.simplified().split(u' ');
        if (fields.size() == 2 && fields[1] == fileName && fields[0].size() == 64)
            return fields[0].toLower();
    }
    return {};
}

Result<QString> RuntimeProvider::node(const QString& minimum, bool allowSystem, const TaskContext& task) {
    const auto required = Version::parse(minimum.isEmpty() ? QStringLiteral("18.0.0") : minimum);
    const auto fits = [&](const QString& directory) {
        const QString path = directory + "/node";
        if (!QFileInfo(path).isExecutable() || !QFileInfo::exists(directory + "/npm"))
            return false;
        const auto output = m_runner.run({path, {"--version"}});
        const auto version = output ? Version::parse(output->standardOutput) : std::nullopt;
        return version && required && *version >= *required;
    };
    if (allowSystem)
        if (const QString path = m_runner.findExecutable("node"); !path.isEmpty())
            if (const QString directory = QFileInfo(path).absolutePath(); fits(directory))
                return directory;
    const QStringList installed = QDir(m_paths.runtimesDir()).entryList({"node-v*"}, QDir::Dirs);
    for (const QString& name : installed)
        if (const QString directory = m_paths.runtimesDir() + u'/' + name + "/bin"; fits(directory))
            return directory;

    // Newest long-term-support release that satisfies the requirement.
    const QString arch = m_system.architecture == u"x86_64" ? QStringLiteral("x64")
                         : m_system.architecture == u"aarch64" ? QStringLiteral("arm64") : QString();
    if (arch.isEmpty())
        return fail(ErrorCode::Unsupported, QStringLiteral("No Node.js build for this architecture"), m_system.architecture);
    const auto index = m_http.get(QUrl("https://nodejs.org/dist/index.json"), task);
    if (!index)
        return std::unexpected(index.error());
    QString release;
    std::optional<Version> best;
    for (const QJsonValue& value : QJsonDocument::fromJson(*index).array()) {
        const QString tag = value.toObject().value("version").toString();
        const auto version = Version::parse(tag);
        if (!value.toObject().value("lts").isString() || !version || !required || *version < *required)
            continue;
        if (!best || *version > *best) {
            best = version;
            release = tag;
        }
    }
    if (release.isEmpty())
        return fail(ErrorCode::NotFound, QStringLiteral("No Node.js LTS release satisfies the requirement"), minimum);

    const QString stem = QStringLiteral("node-%1-linux-%2").arg(release, arch);
    const QString file = stem + ".tar.gz";
    const QString base = QStringLiteral("https://nodejs.org/dist/%1/").arg(release);
    const auto sums = m_http.get(QUrl(base + "SHASUMS256.txt"), task);
    if (!sums)
        return std::unexpected(sums.error());
    const QString digest = checksumFor(QString::fromUtf8(*sums), file);
    if (digest.isEmpty())
        return fail(ErrorCode::Integrity, QStringLiteral("Node.js publishes no checksum for this file"), file);
    const QString archive = m_paths.downloadsDir() + u'/' + file;
    if (const Status status = m_http.download(QUrl(base + file), archive, digest, task); !status)
        return std::unexpected(status.error());
    if (!QDir().mkpath(m_paths.runtimesDir()))
        return fail(ErrorCode::Io, QStringLiteral("Cannot create directory"), m_paths.runtimesDir());
    const auto extracted = m_runner.runChecked(
        {"tar", {"-xzf", archive, "-C", m_paths.runtimesDir(), "--no-same-owner"}, {}, {}, {}, 300'000}, task);
    QFile::remove(archive);
    if (!extracted)
        return std::unexpected(extracted.error());
    const QString directory = m_paths.runtimesDir() + u'/' + stem + "/bin";
    if (!fits(directory))
        return fail(ErrorCode::DependencyMissing, QStringLiteral("The downloaded Node.js does not run here"), directory,
                    QStringLiteral("Install Node.js with the package manager of the distribution"));
    return directory;
}

std::optional<QString> RuntimeProvider::systemPython(const InstallSpec& spec) {
    const auto minimum = Version::parse(spec.minPython);
    const auto maximum = Version::parse(spec.maxPython);
    for (const QString& name : {QStringLiteral("python3"), "python" + spec.python}) {
        const QString path = m_runner.findExecutable(name);
        if (path.isEmpty())
            continue;
        // ensurepip is split into a separate package on Debian: check it before relying on it.
        const auto output = m_runner.run(
            {path, {"-I", "-c", "import ensurepip, platform; print(platform.python_version())"}});
        const auto version = output && output->ok() ? Version::parse(output->standardOutput) : std::nullopt;
        if (version && (!minimum || *version >= *minimum) && (!maximum || *version < *maximum))
            return path;
    }
    return std::nullopt;
}

Result<QString> RuntimeProvider::uv(const TaskContext& task) {
    if (const QString path = m_runner.findExecutable("uv", {m_paths.runtimesDir() + "/uv/bin"}); !path.isEmpty())
        return path;
    const QString python = m_runner.findExecutable("python3");
    if (python.isEmpty())
        return fail(ErrorCode::DependencyMissing, QStringLiteral("Python 3 is required"), {},
                    QStringLiteral("Install python3 and python3-venv"));
    const QString venv = m_paths.runtimesDir() + "/uv";
    if (const auto made = m_runner.runChecked({python, {"-m", "venv", venv}, {}, {}, {}, 120'000}, task); !made)
        return fail(ErrorCode::DependencyMissing, QStringLiteral("Cannot create a Python virtual environment"),
                    made.error().detail, QStringLiteral("Install the python3-venv package"));
    if (const auto pip = m_runner.runChecked(
            {venv + "/bin/python", {"-m", "pip", "install", "--disable-pip-version-check", "uv"}, {}, {}, {}, 300'000}, task); !pip)
        return std::unexpected(pip.error());
    return venv + "/bin/uv";
}

Status RuntimeProvider::createVenv(const InstallSpec& spec, const QString& directory, const TaskContext& task) {
    Command command;
    command.timeoutMs = 600'000;
    if (const auto python = systemPython(spec)) {
        command.program = *python;
        command.arguments = {"-m", "venv", directory};
    } else {
        const auto tool = uv(task);
        if (!tool)
            return std::unexpected(tool.error());
        command.program = *tool;
        command.arguments = {"venv", "--seed", "--python", spec.python.isEmpty() ? QStringLiteral("3.12") : spec.python, directory};
        command.environment.insert("UV_PYTHON_INSTALL_DIR", m_paths.runtimesDir() + "/python");
    }
    const auto made = m_runner.runChecked(command, task);
    return made ? Status{} : Status(std::unexpected(made.error()));
}

} // namespace aam
