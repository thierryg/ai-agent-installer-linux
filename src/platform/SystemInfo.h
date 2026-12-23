// SPDX-License-Identifier: MIT
/// @file SystemInfo.h
/// @brief Detection of the distribution, desktop, session type and available tools.
#pragma once

#include "core/Error.h"

#include <QHash>
#include <QString>
#include <QStringList>

namespace aam {

enum class DistroFamily { Debian, RedHat, Gentoo, Unknown };

/// What the host provides. Pure data: produced by SystemInfo::detect() or by a test.
struct SystemInfo {
    QString distroId;      ///< `ID` of os-release, such as "ubuntu".
    QString distroName;    ///< `PRETTY_NAME`.
    QString distroVersion; ///< `VERSION_ID`.
    DistroFamily family{DistroFamily::Unknown};
    QString architecture;  ///< Kernel naming: "x86_64", "aarch64".
    QString kernel;
    QString desktop;       ///< "GNOME", "KDE", "XFCE", ... or "unknown".
    QString sessionType;   ///< "wayland", "x11" or "tty".
    bool systemd{false};

    [[nodiscard]] static SystemInfo detect();
    /// Parses os-release content (shell-like quoting) into key/value pairs.
    [[nodiscard]] static QHash<QString, QString> parseOsRelease(const QString& content);
    /// Family from `ID`, then from `ID_LIKE` for derivatives.
    [[nodiscard]] static DistroFamily familyOf(const QString& id, const QString& idLike);
    /// Normalises `XDG_CURRENT_DESKTOP` ("ubuntu:GNOME" -> "GNOME").
    [[nodiscard]] static QString normalizeDesktop(const QString& xdgCurrentDesktop);

    /// Command installing @p packages on this family; empty when unsupported.
    [[nodiscard]] QStringList installCommand(const QStringList& packages) const;
    /// Multi-line report for the About page and bug reports. Holds no personal data.
    [[nodiscard]] QString report() const;
};

[[nodiscard]] QString toString(DistroFamily family);

} // namespace aam
