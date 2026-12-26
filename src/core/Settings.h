// SPDX-License-Identifier: MIT
/// @file Settings.h
/// @brief User preferences, stored as a versioned JSON document.
#pragma once

#include "core/Error.h"

#include <QJsonObject>

namespace aam {

/// Preferences of the application. Contains no secret.
struct Settings {
    static constexpr int kSchema = 1;

    QString profile;                  ///< "individual", "enterprise", or empty before the first run.
    QString language;                 ///< BCP 47 code, or empty to follow the desktop.
    QString theme{"system"};          ///< "system", "light" or "dark".
    bool startMinimized{true};        ///< Start in the tray without opening the window.
    bool updateChecksEnabled{true};
    int updateIntervalHours{12};
    bool notificationsEnabled{true};
    QString channel{"stable"};        ///< "stable" or "prerelease".
    QString defaultInstallMode{"isolated"};
    QString terminal;                 ///< Preferred terminal emulator, empty for automatic.
    QString browser;                  ///< Preferred web browser, empty for the one of the desktop.
    QString httpProxy;                ///< Without credentials.
    QString noProxy;
    QString caBundle;                 ///< PEM file with corporate certificate authorities.
    QStringList repositories;         ///< Git repositories managed by the application.

    [[nodiscard]] QJsonObject toJson() const;
    [[nodiscard]] static Settings fromJson(const QJsonObject& object);

    /// Loads @p path. A missing file yields the defaults.
    [[nodiscard]] static Result<Settings> load(const QString& path);
    [[nodiscard]] Status save(const QString& path) const;
};

} // namespace aam
