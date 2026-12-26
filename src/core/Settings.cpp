// SPDX-License-Identifier: MIT
#include "core/Settings.h"

#include "core/FileUtil.h"

#include <algorithm>

namespace aam {

QJsonObject Settings::toJson() const {
    return {{"schema", kSchema},
            {"profile", profile},
            {"language", language},
            {"theme", theme},
            {"startMinimized", startMinimized},
            {"updateChecksEnabled", updateChecksEnabled},
            {"updateIntervalHours", updateIntervalHours},
            {"notificationsEnabled", notificationsEnabled},
            {"channel", channel},
            {"defaultInstallMode", defaultInstallMode},
            {"terminal", terminal},
            {"browser", browser},
            {"httpProxy", httpProxy},
            {"noProxy", noProxy},
            {"caBundle", caBundle},
            {"repositories", QJsonArray::fromStringList(repositories)}};
}

Settings Settings::fromJson(const QJsonObject& o) {
    Settings s;
    const auto oneOf = [&](const char* key, const QStringList& allowed, QString& target) {
        if (const QString value = o.value(QLatin1String(key)).toString(); allowed.contains(value))
            target = value;
    };
    oneOf("profile", {"individual", "enterprise"}, s.profile);
    s.language = o.value("language").toString();
    oneOf("theme", {"system", "light", "dark"}, s.theme);
    s.startMinimized = o.value("startMinimized").toBool(s.startMinimized);
    s.updateChecksEnabled = o.value("updateChecksEnabled").toBool(s.updateChecksEnabled);
    s.updateIntervalHours = std::clamp(o.value("updateIntervalHours").toInt(s.updateIntervalHours), 1, 24 * 30);
    s.notificationsEnabled = o.value("notificationsEnabled").toBool(s.notificationsEnabled);
    oneOf("channel", {"stable", "prerelease"}, s.channel);
    oneOf("defaultInstallMode", {"isolated", "user", "global"}, s.defaultInstallMode);
    s.terminal = o.value("terminal").toString();
    s.browser = o.value("browser").toString();
    s.httpProxy = o.value("httpProxy").toString();
    s.noProxy = o.value("noProxy").toString();
    s.caBundle = o.value("caBundle").toString();
    s.repositories = toStringList(o.value("repositories"));
    return s;
}

Result<Settings> Settings::load(const QString& path) {
    const auto object = readJsonObjectOrEmpty(path);
    if (!object)
        return std::unexpected(object.error());
    if (object->value("schema").toInt(kSchema) > kSchema)
        return fail(ErrorCode::Unsupported, QStringLiteral("Settings were written by a newer version"), path);
    return fromJson(*object);
}

Status Settings::save(const QString& path) const {
    return writeJsonObject(path, toJson(), true);
}

} // namespace aam
