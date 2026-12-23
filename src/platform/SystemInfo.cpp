// SPDX-License-Identifier: MIT
#include "platform/SystemInfo.h"

#include "core/FileUtil.h"

#include <QFileInfo>
#include <QSysInfo>

namespace aam {

QString toString(DistroFamily family) {
    switch (family) {
    case DistroFamily::Debian: return QStringLiteral("debian");
    case DistroFamily::RedHat: return QStringLiteral("redhat");
    case DistroFamily::Gentoo: return QStringLiteral("gentoo");
    case DistroFamily::Unknown: break;
    }
    return QStringLiteral("unknown");
}

QHash<QString, QString> SystemInfo::parseOsRelease(const QString& content) {
    QHash<QString, QString> values;
    for (const QString& raw : content.split(u'\n')) {
        const QString line = raw.trimmed();
        const qsizetype equals = line.indexOf(u'=');
        if (line.startsWith(u'#') || equals <= 0)
            continue;
        QString value = line.mid(equals + 1);
        if (value.size() >= 2 && (value.front() == u'"' || value.front() == u'\'') && value.back() == value.front())
            value = value.mid(1, value.size() - 2);
        values.insert(line.left(equals), value.replace(QStringLiteral("\\\""), QStringLiteral("\"")));
    }
    return values;
}

DistroFamily SystemInfo::familyOf(const QString& id, const QString& idLike) {
    const QStringList names = QStringList{id.toLower()} + idLike.toLower().split(u' ', Qt::SkipEmptyParts);
    for (const QString& name : names) {
        if (name == u"debian" || name == u"ubuntu" || name == u"linuxmint")
            return DistroFamily::Debian;
        if (name == u"fedora" || name == u"rhel" || name == u"centos" || name == u"rocky" || name == u"almalinux")
            return DistroFamily::RedHat;
        if (name == u"gentoo")
            return DistroFamily::Gentoo;
    }
    return DistroFamily::Unknown;
}

QString SystemInfo::normalizeDesktop(const QString& value) {
    static const QHash<QString, QString> known = {
        {"gnome", "GNOME"},       {"unity", "Unity"},   {"kde", "KDE"},       {"xfce", "XFCE"},
        {"x-cinnamon", "Cinnamon"}, {"cinnamon", "Cinnamon"}, {"mate", "MATE"}, {"lxqt", "LXQt"},
        {"lxde", "LXDE"},         {"budgie", "Budgie"}, {"cosmic", "COSMIC"}, {"pantheon", "Pantheon"},
        {"sway", "Sway"},         {"hyprland", "Hyprland"}};
    // Budgie announces "Budgie:GNOME": the first known entry is the actual desktop.
    for (const QString& part : value.split(u':', Qt::SkipEmptyParts))
        if (const auto it = known.constFind(part.toLower()); it != known.cend())
            return *it;
    return value.isEmpty() ? QStringLiteral("unknown") : value;
}

SystemInfo SystemInfo::detect() {
    SystemInfo info;
    auto content = readFile(QStringLiteral("/etc/os-release"));
    if (!content)
        content = readFile(QStringLiteral("/usr/lib/os-release"));
    const auto release = parseOsRelease(content ? QString::fromUtf8(*content) : QString());
    info.distroId = release.value("ID", "linux");
    info.distroName = release.value("PRETTY_NAME", "Linux");
    info.distroVersion = release.value("VERSION_ID");
    info.family = familyOf(info.distroId, release.value("ID_LIKE"));
    info.architecture = QSysInfo::currentCpuArchitecture() == u"arm64" ? QStringLiteral("aarch64")
                                                                     : QSysInfo::currentCpuArchitecture();
    info.kernel = QSysInfo::kernelVersion();
    info.desktop = normalizeDesktop(qEnvironmentVariable("XDG_CURRENT_DESKTOP"));
    info.sessionType = qEnvironmentVariable("XDG_SESSION_TYPE");
    if (info.sessionType.isEmpty())
        info.sessionType = qEnvironmentVariableIsSet("WAYLAND_DISPLAY") ? QStringLiteral("wayland")
                           : qEnvironmentVariableIsSet("DISPLAY")       ? QStringLiteral("x11")
                                                                        : QStringLiteral("tty");
    info.systemd = QFileInfo::exists(QStringLiteral("/run/systemd/system"));
    return info;
}

QStringList SystemInfo::installCommand(const QStringList& packages) const {
    switch (family) {
    case DistroFamily::Debian: return QStringList{"apt-get", "install", "-y"} + packages;
    case DistroFamily::RedHat: return QStringList{"dnf", "install", "-y"} + packages;
    case DistroFamily::Gentoo: return QStringList{"emerge", "--noreplace"} + packages;
    case DistroFamily::Unknown: break;
    }
    return {};
}

QString SystemInfo::report() const {
    return QStringLiteral("Distribution: %1 (%2 family)\nKernel: %3 %4\nDesktop: %5 (%6)\nInit: %7\nQt: %8")
        .arg(distroName, toString(family), kernel, architecture, desktop, sessionType,
             systemd ? QStringLiteral("systemd") : QStringLiteral("other"), QLatin1String(qVersion()));
}

} // namespace aam
