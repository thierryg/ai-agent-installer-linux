// SPDX-License-Identifier: MIT
#include "core/Paths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

namespace aam {
namespace {

QString xdg(const char* variable, const QString& fallback) {
    const QString value = qEnvironmentVariable(variable);
    // The XDG specification requires relative values to be ignored.
    return QDir::isAbsolutePath(value) ? value : fallback;
}

} // namespace

Paths Paths::forCurrentUser() {
    const QString app = QStringLiteral("/ai-agent-manager");
    Paths paths;
    paths.home = QDir::homePath();
    paths.config = xdg("XDG_CONFIG_HOME", paths.home + "/.config") + app;
    paths.data = xdg("XDG_DATA_HOME", paths.home + "/.local/share") + app;
    paths.cache = xdg("XDG_CACHE_HOME", paths.home + "/.cache") + app;
    paths.temporary = xdg("CLAUDE_CODE_TMPDIR", QStringLiteral("/tmp"));
    return paths;
}

Paths Paths::under(const QString& root) {
    Paths paths;
    paths.home = root;
    paths.config = root + "/.config/ai-agent-manager";
    paths.data = root + "/.local/share/ai-agent-manager";
    paths.cache = root + "/.cache/ai-agent-manager";
    paths.temporary = root + "/tmp";
    return paths;
}

QString findAppData(const QString& relative) {
    QStringList roots;
    if (const QString env = qEnvironmentVariable("AAM_DATA_DIR"); !env.isEmpty())
        roots << env;
    if (QCoreApplication::instance() != nullptr)
        roots << QCoreApplication::applicationDirPath() + "/../share/ai-agent-manager";
    roots << QStringLiteral(AAM_INSTALL_DATADIR) << QStringLiteral(AAM_SOURCE_DIR);
    for (const QString& root : roots) {
        const QFileInfo candidate(root + u'/' + relative);
        if (candidate.exists())
            return QDir::cleanPath(candidate.absoluteFilePath());
    }
    return {};
}

} // namespace aam
