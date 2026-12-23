// SPDX-License-Identifier: MIT
/// @file I18n.h
/// @brief Interface translations, loaded from `translations/<language>.json`.
#pragma once

#include <QHash>
#include <QLocale>
#include <QString>
#include <vector>

namespace aam {

struct Language {
    QString code;
    QString nativeName;
};

/// Current interface language. The English text is the key, so a missing entry shows English.
class I18n {
public:
    static I18n& instance();
    static const std::vector<Language>& languages();

    /// Activates @p code, or the closest match of the desktop language when it is empty.
    void setLanguage(const QString& code);
    [[nodiscard]] QString language() const { return m_language; }
    [[nodiscard]] QLocale locale() const { return QLocale(m_language == u"zh-Hant" ? QStringLiteral("zh_TW") : m_language); }
    [[nodiscard]] QString text(const QString& source) const { return m_texts.value(source, source); }

private:
    QHash<QString, QString> m_texts;
    QString m_language{"en"};
};

/// Translates an interface string. The string extraction tool looks for this name.
[[nodiscard]] inline QString T(const char* source) { return I18n::instance().text(QString::fromUtf8(source)); }
/// Translates a string that comes from the core (feature titles, criteria, ...).
[[nodiscard]] inline QString T(const QString& source) { return I18n::instance().text(source); }

[[nodiscard]] QString formatCount(qint64 value);      ///< 1 234 567 in the current locale.
[[nodiscard]] QString formatCompact(qint64 value);    ///< 1.2 M
[[nodiscard]] QString formatBytes(qint64 value);
[[nodiscard]] QString formatDuration(qint64 milliseconds);
[[nodiscard]] QString formatTime(qint64 milliseconds); ///< Local date and time, or a dash.
[[nodiscard]] QString formatTime(const QString& iso);

} // namespace aam
