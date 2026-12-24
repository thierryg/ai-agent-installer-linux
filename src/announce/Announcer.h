// SPDX-License-Identifier: MIT
/// @file Announcer.h
/// @brief Tells the user that an agent finished its task: soft sound, notification or voice.
#pragma once

#include "agents/Runtime.h"
#include "core/Settings.h"
#include "repo/HookManager.h"
#include "sessions/Session.h"

#include <QJsonObject>
#include <optional>

namespace aam {

enum class AnnouncementKind { Sound, Notification, Speech };

/// What a hook announces. Empty language and engine follow the preferences of the computer.
struct Announcement {
    AnnouncementKind kind{AnnouncementKind::Sound};
    QString productId;
    QString language; ///< Code of the interface languages, such as "fr"; speech only.
    QString engine;   ///< "piper", "kokoro", "espeak", or empty for the best one present; speech only.
    QStringList parts{QStringLiteral("summary")}; ///< Said after "Task completed", among Announcer::allParts(); speech only.

    bool operator==(const Announcement&) const = default;
};

/// The hooks call `aamctl announce`. That command must never disturb the agent: for several of them,
/// exit code 2 starts the task again, and any text on the standard output is an error.
class Announcer {
public:
    struct Services {
        const Catalog& catalog;
        IProcessRunner& runner;
        IHttpClient& http;
        HookManager& hooks;
        const Settings& settings;
        const SystemInfo& system;
    };
    enum class Engine { Ready, Installable, Unsupported };

    static constexpr auto kSoundFile = "sounds/done.wav";

    Announcer(Services services, const Paths& paths) : m_services(services), m_paths(paths) {}

    [[nodiscard]] static const std::vector<AnnouncementKind>& kinds();
    [[nodiscard]] static QString toString(AnnouncementKind kind);
    [[nodiscard]] static std::optional<AnnouncementKind> kindOf(const QString& name);
    [[nodiscard]] static const QStringList& engines(); ///< Best quality for its cost first.

    /// "agent", "project", "session" and "summary", in the order in which they are said.
    [[nodiscard]] static const QStringList& allParts();

    /// Keeps the known names of a comma-separated list.
    [[nodiscard]] static QStringList knownParts(const QString& list);

    /// Hook command of @p announcement. It always succeeds, even where the application is missing.
    [[nodiscard]] static QString command(const Announcement& announcement, const QString& program = QStringLiteral("aamctl"));
    /// Reads a command written by command(); nothing for any other hook.
    [[nodiscard]] static std::optional<Announcement> parse(const QString& command);
    /// Event of @p product fired at the end of a task, or an empty string.
    [[nodiscard]] static QString endEvent(const Product& product);

    /// Announcements of the scope, enabled ones only.
    [[nodiscard]] Result<std::vector<Announcement>> configured(const QString& repository) const;
    /// Makes @p wanted the only announcements of @p productId in the scope. The other hooks stay.
    [[nodiscard]] Status configure(const QString& repository, const QString& productId, const std::vector<Announcement>& wanted);

    /// Last answer of the agent, from the event or else from the transcript of the session.
    [[nodiscard]] QString answer(const QJsonObject& event, const QString& productId) const;
    /// First sentences of @p answer, without markup, code nor credentials.
    [[nodiscard]] static QString summary(const QString& answer);
    /// "Task completed", in @p language.
    [[nodiscard]] static QString phrase(const QString& language);

    /// Text of the voice in @p language. @p values holds the content of each part; an empty one is not said.
    [[nodiscard]] static QString sentence(const QString& language, const QStringList& parts, const QHash<QString, QString>& values);

    /// True when the same end was just announced: the hooks of the user and of the repository both run.
    [[nodiscard]] bool alreadyAnnounced(const Announcement& announcement, const QJsonObject& event) const;
    /// Plays the announcement and waits for its end.
    [[nodiscard]] Status announce(const Announcement& announcement, const QJsonObject& event, const TaskContext& task) const;

    [[nodiscard]] Engine status(const QString& engine, const QString& language) const;
    /// Installs a voice engine with the voice of @p language, for this user only.
    [[nodiscard]] Status install(const QString& engine, const QString& language, const TaskContext& task) const;
    /// @p language, or the one of the preferences or of the desktop.
    [[nodiscard]] QString resolveLanguage(const QString& language) const;

private:
    [[nodiscard]] QString speechDir() const { return m_paths.data + "/speech"; }
    [[nodiscard]] std::optional<Session> transcript(const QJsonObject& event, const QString& productId) const;
    [[nodiscard]] QString sessionTitle(const QJsonObject& event, const QString& productId) const;
    [[nodiscard]] Status play(const QString& wav, const TaskContext& task) const;
    [[nodiscard]] Status speak(const Announcement& announcement, const QString& text, const TaskContext& task) const;

    Services m_services;
    const Paths& m_paths;
};

} // namespace aam
