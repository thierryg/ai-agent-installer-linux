// SPDX-License-Identifier: MIT
/// @file main.cpp
/// @brief Privileged helper, started through pkexec for system-wide installations.
///
/// Attack surface is kept minimal: two verbs, a product identifier looked up in the catalog
/// installed next to the helper (owned by root), a strict version syntax, a clean environment
/// and no shell. The caller cannot supply a path, a URL or an option.
#include "catalog/Catalog.h"
#include "platform/Process.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <cstdio>
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>

using namespace aam;

namespace {

const QString kRoot = QStringLiteral("/opt/ai-agent-manager");
const QString kBin = QStringLiteral("/usr/local/bin");

int report(const Error& error) {
    std::fprintf(stderr, "%s\n", qPrintable(error.describe()));
    return 1;
}

Status removeProduct(const Product& product) {
    const QString prefix = kRoot + u'/' + product.id;
    if (!product.install.binary.isEmpty()) {
        // Only a link that points into our own prefix may be removed.
        const QFileInfo link(kBin + u'/' + product.install.binary);
        if (link.isSymLink() && link.symLinkTarget().startsWith(prefix + u'/'))
            QFile::remove(link.filePath());
    }
    if (QFileInfo::exists(prefix) && !QDir(prefix).removeRecursively())
        return fail(ErrorCode::Io, QStringLiteral("Cannot delete"), prefix);
    return {};
}

Status installProduct(const Product& product, const QString& version) {
    ProcessRunner runner;
    const TaskContext task([](const QString& line) { std::printf("%s\n", qPrintable(line)); std::fflush(stdout); });
    const QString prefix = kRoot + u'/' + product.id;
    const QString staging = prefix + ".new";
    const QString link = kBin + u'/' + product.install.binary;
    if (!product.install.binary.isEmpty()) {
        const QFileInfo existing(link);
        if ((existing.exists() || existing.isSymLink()) && !existing.symLinkTarget().startsWith(prefix + u'/'))
            return fail(ErrorCode::AlreadyExists, QStringLiteral("Another program already uses this command"), link);
    }
    QDir(staging).removeRecursively();
    QString binary;
    Command command;
    command.timeoutMs = 20 * 60 * 1000;
    if (product.install.kind == InstallKind::Npm) {
        command.program = runner.findExecutable("npm");
        if (command.program.isEmpty())
            return fail(ErrorCode::DependencyMissing, QStringLiteral("npm is not installed system-wide"), {}, QStringLiteral("Install Node.js with the package manager"));
        if (!QDir().mkpath(staging))
            return fail(ErrorCode::Io, QStringLiteral("Cannot create directory"), staging);
        command.arguments = {"install", "--prefix", staging, "--no-fund", "--no-audit", product.install.package + u'@' + (version.isEmpty() ? QStringLiteral("latest") : version)};
        binary = "/node_modules/.bin/" + product.install.binary;
    } else {
        // A virtual environment is not relocatable: it is created at its final place.
        if (const Status status = removeProduct(product); !status)
            return status;
        QDir(staging).removeRecursively();
        if (const auto venv = runner.runChecked({"python3", {"-m", "venv", prefix}, {}, {}, {}, 120'000}, task); !venv)
            return std::unexpected(venv.error());
        command.program = prefix + "/bin/python"; // Keeps the interpreter of the environment.
        command.arguments = {"-m", "pip", "install", "--disable-pip-version-check", version.isEmpty() ? product.install.package : product.install.package + "==" + version};
        binary = "/bin/" + product.install.binary;
    }
    if (const auto output = runner.runChecked(command, task); !output) {
        QDir(product.install.kind == InstallKind::Npm ? staging : prefix).removeRecursively();
        return std::unexpected(output.error());
    }
    if (product.install.kind == InstallKind::Npm) {
        if (const Status status = removeProduct(product); !status)
            return status;
        if (!QDir().rename(staging, prefix))
            return fail(ErrorCode::Io, QStringLiteral("Cannot activate the new version"), prefix);
    }
    if (product.install.binary.isEmpty())
        return {};
    if (!QFileInfo(prefix + binary).isExecutable())
        return fail(ErrorCode::ProcessFailed, QStringLiteral("The package did not provide the expected command"), binary);
    if (!QFileInfo::exists(link) && !QFile::link(prefix + binary, link))
        return fail(ErrorCode::Io, QStringLiteral("Cannot create the command link"), link);
    return {};
}

} // namespace

int main(int argc, char** argv) {
    // pkexec already sanitises the environment; do not rely on it.
    clearenv();
    setenv("PATH", "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin", 1);
    setenv("HOME", "/root", 1);
    setenv("LANG", "C.UTF-8", 1);
    umask(022);
    QCoreApplication app(argc, argv);
    const QStringList arguments = app.arguments().mid(1);
    if (geteuid() != 0)
        return report({ErrorCode::PermissionDenied, "This helper must run as root", {}, {}});
    if (arguments.size() < 2 || arguments.size() > 3)
        return report({ErrorCode::InvalidArgument, "Usage: aam-helper install|uninstall <product> [version]", {}, {}});

    const QString directory = QStringLiteral(AAM_INSTALL_DATADIR "/catalog");
    const QFileInfo info(directory);
    if (info.ownerId() != 0 || (info.permissions() & (QFile::WriteGroup | QFile::WriteOther)))
        return report({ErrorCode::Integrity, "The product catalog is not owned by root", directory, {}});
    const auto catalog = Catalog::load(directory);
    if (!catalog)
        return report(catalog.error());
    const Product* product = catalog->product(arguments[1]);
    if (product == nullptr || !product->isInstallable())
        return report({ErrorCode::NotFound, "Unknown product", arguments[1], {}});
    static const QRegularExpression safeVersion(QStringLiteral("\\A[0-9][0-9A-Za-z.+-]*\\z"));
    const QString version = arguments.value(2);
    if (!version.isEmpty() && !safeVersion.match(version).hasMatch())
        return report({ErrorCode::InvalidArgument, "Invalid version", version, {}});

    const Status status = arguments[0] == u"install"     ? installProduct(*product, version)
                          : arguments[0] == u"uninstall" ? removeProduct(*product)
                                                         : fail(ErrorCode::InvalidArgument, "Unknown verb", arguments[0]);
    return status ? 0 : report(status.error());
}
