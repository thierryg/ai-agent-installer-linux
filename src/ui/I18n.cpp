// SPDX-License-Identifier: MIT
#include "ui/I18n.h"

#include "core/FileUtil.h"
#include "core/Logger.h"
#include "core/Paths.h"

#include <QDateTime>
#include <algorithm>

namespace aam {

I18n& I18n::instance() {
    static I18n i18n;
    return i18n;
}

const std::vector<Language>& I18n::languages() {
    static const std::vector<Language> list = {{"en", "English"}, {"fr", "Français"}, {"de", "Deutsch"}, {"nl", "Nederlands"}, {"es", "Español"}, {"it", "Italiano"},
                                               {"pt", "Português"}, {"id", "Bahasa Indonesia"}, {"zh-Hant", "繁體中文"}, {"ja", "日本語"}, {"ru", "Русский"}, {"ko", "한국어"}};
    return list;
}

void I18n::setLanguage(const QString& requested) {
    QString code = requested;
    if (code.isEmpty()) {
        const QString system = QLocale::system().name();
        code = system.startsWith(QStringLiteral("zh")) ? QStringLiteral("zh-Hant") : system.section(u'_', 0, 0);
    }
    if (std::ranges::find(languages(), code, &Language::code) == languages().end())
        code = QStringLiteral("en");
    m_language = code;
    m_texts.clear();
    if (code == u"en")
        return;
    const auto object = readJsonObject(findAppData("translations/" + code + ".json"));
    if (!object) {
        logWarning("i18n", object.error().describe());
        return;
    }
    for (auto it = object->begin(); it != object->end(); ++it)
        m_texts.insert(it.key(), it.value().toString());
}

QString formatCount(qint64 value) { return I18n::instance().locale().toString(value); }

QString formatCompact(qint64 value) {
    const QLocale locale = I18n::instance().locale();
    const auto scaled = [&](double divisor, const char* unit) { return locale.toString(static_cast<double>(value) / divisor, 'f', value / divisor < 100 ? 1 : 0) + QLatin1String(unit); };
    if (value >= 1'000'000'000) return scaled(1e9, " G");
    if (value >= 1'000'000) return scaled(1e6, " M");
    if (value >= 10'000) return scaled(1e3, " k");
    return locale.toString(value);
}

QString formatBytes(qint64 value) {
    QString text = I18n::instance().locale().formattedDataSize(value, 1, QLocale::DataSizeTraditionalFormat);
    // French users read "o, Ko, Mo, Go, To"; Qt writes "octets" and "ko".
    if (I18n::instance().language() == u"fr") text.replace(QStringLiteral("octets"), QStringLiteral("o")).replace(QStringLiteral("ko"), QStringLiteral("Ko"));
    return text;
}

QString formatDuration(qint64 milliseconds) {
    const qint64 minutes = milliseconds / 60'000;
    if (minutes >= 60) return QStringLiteral("%1 h %2").arg(minutes / 60).arg(minutes % 60, 2, 10, QLatin1Char('0'));
    if (minutes > 0) return QStringLiteral("%1 min").arg(minutes);
    return QStringLiteral("%1 s").arg(milliseconds / 1000);
}

QString formatTime(qint64 milliseconds) {
    return milliseconds > 0 ? I18n::instance().locale().toString(QDateTime::fromMSecsSinceEpoch(milliseconds), QLocale::ShortFormat) : QStringLiteral("–");
}

QString formatTime(const QString& iso) {
    const QDateTime time = QDateTime::fromString(iso, Qt::ISODate);
    return time.isValid() ? formatTime(time.toMSecsSinceEpoch()) : QStringLiteral("–");
}

} // namespace aam
