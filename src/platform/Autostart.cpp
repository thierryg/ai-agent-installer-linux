// SPDX-License-Identifier: MIT
#include "platform/Autostart.h"

#include "core/FileUtil.h"

#include <QFile>

namespace aam::autostart {

QString file(const QString& configHome) { return configHome + "/autostart/ai-agent-manager.desktop"; }

bool isEnabled(const QString& configHome) {
    const auto text = readFile(file(configHome));
    return text && !text->contains("Hidden=true");
}

Status setEnabled(const QString& configHome, const QString& program, bool enabled) {
    const QString path = file(configHome);
    if (!enabled)
        return !QFile::exists(path) || QFile::remove(path) ? Status{} : fail(ErrorCode::Io, QStringLiteral("Cannot delete the autostart entry"), path);
    // Desktop entry quoting: the reserved characters are escaped inside double quotes.
    QString quoted = program;
    quoted.replace(u'\\', QStringLiteral("\\\\")).replace(u'"', QStringLiteral("\\\"")).replace(u'$', QStringLiteral("\\$")).replace(u'`', QStringLiteral("\\`")).replace(u'%', QStringLiteral("%%"));
    return writeFile(path, QStringLiteral("[Desktop Entry]\nType=Application\nName=AI Agent Manager\nComment=Manage AI agents\nExec=\"%1\" --tray\n"
                                          "Icon=ai-agent-manager\nTerminal=false\nX-GNOME-Autostart-enabled=true\n").arg(quoted).toUtf8());
}

} // namespace aam::autostart
