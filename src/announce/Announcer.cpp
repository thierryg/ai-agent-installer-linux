// SPDX-License-Identifier: MIT
#include "announce/Announcer.h"

#include "core/FileUtil.h"
#include "core/Redactor.h"
#include "sessions/SessionIndex.h"
#include "sessions/SessionReader.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QLockFile>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <algorithm>

namespace aam {
namespace {

// Versions checked with this application: the module of Piper was renamed between two of them.
const QString kPiperVersion = QStringLiteral("1.9.2");
const QString kKokoroVersion = QStringLiteral("2.3.2");
constexpr qsizetype kSummaryLength = 200;

struct Voice {
    const char* language;
    const char* phrase;
    const char* project;
    const char* session;
    const char* espeak;
    const char* piper;
    const char* kokoroLanguage; ///< Null when Kokoro does not speak it.
    const char* kokoroVoice;
};

constexpr Voice kVoices[] = {
    {"en", "Task completed", "Project", "Session", "en-us", "en_US-lessac-medium", "en-us", "af_heart"},
    {"fr", "Tâche terminée", "Projet", "Session", "fr-fr", "fr_FR-siwis-medium", "fr-fr", "ff_siwis"},
    {"de", "Aufgabe erledigt", "Projekt", "Sitzung", "de", "de_DE-thorsten-medium", nullptr, nullptr},
    {"nl", "Taak voltooid", "Project", "Sessie", "nl", "nl_NL-mls-medium", nullptr, nullptr},
    {"es", "Tarea terminada", "Proyecto", "Sesión", "es", "es_ES-davefx-medium", nullptr, nullptr},
    {"it", "Attività completata", "Progetto", "Sessione", "it", "it_IT-paola-medium", "it", "if_sara"},
    {"pt", "Tarefa concluída", "Projeto", "Sessão", "pt-br", "pt_BR-faber-medium", nullptr, nullptr},
    {"id", "Tugas selesai", "Proyek", "Sesi", "id", "id_ID-news_tts-medium", nullptr, nullptr},
    {"zh-Hant", "任務已完成", "專案", "工作階段", "cmn", "zh_CN-huayan-medium", "cmn", "zf_xiaobei"},
    {"ja", "タスクが完了しました", "プロジェクト", "セッション", "ja", "ja_JP-kokoro-medium", "ja", "jf_alpha"},
    {"ru", "Задача выполнена", "Проект", "Сеанс", "ru", "ru_RU-irina-medium", nullptr, nullptr},
    {"ko", "작업이 완료되었습니다", "프로젝트", "세션", "ko", "ko_KR-kss-medium", nullptr, nullptr},
};

const Voice* find(const QString& language) {
    const auto it = std::ranges::find_if(kVoices, [&](const Voice& v) { return language == QLatin1String(v.language); });
    return it == std::end(kVoices) ? nullptr : it;
}

struct Model {
    const char* file;
    const char* sha256;
};
constexpr Model kKokoroModels[] = {
    {"kokoro-v1.0.onnx", "7d5df8ecf7d4b1878015a32686053fd0eebe2bc377234608764cc0ef3636a6c5"},
    {"voices-v1.0.bin", "d19762d46cf0e6648cb28a7711df1637aad15818185d13f4ff840d57f2f6dfed"},
};

/// The agents do not agree on the case of the names.
QString field(const QJsonObject& event, std::initializer_list<const char*> names) {
    for (const char* name : names)
        if (const QString value = event.value(QLatin1String(name)).toString(); !value.isEmpty())
            return value;
    return {};
}

} // namespace

const std::vector<AnnouncementKind>& Announcer::kinds() {
    static const std::vector<AnnouncementKind> list = {AnnouncementKind::Sound, AnnouncementKind::Notification, AnnouncementKind::Speech};
    return list;
}

QString Announcer::toString(AnnouncementKind kind) {
    switch (kind) {
    case AnnouncementKind::Sound: return QStringLiteral("sound");
    case AnnouncementKind::Notification: return QStringLiteral("notification");
    case AnnouncementKind::Speech: return QStringLiteral("speech");
    }
    return {};
}

std::optional<AnnouncementKind> Announcer::kindOf(const QString& name) {
    for (const AnnouncementKind kind : kinds())
        if (toString(kind) == name)
            return kind;
    return std::nullopt;
}

QStringList Announcer::knownParts(const QString& list) {
    const QStringList names = list.split(u',');
    QStringList parts;
    for (const QString& part : allParts())
        if (names.contains(part))
            parts << part;
    return parts;
}

const QStringList& Announcer::engines() {
    static const QStringList list = {"piper", "kokoro", "espeak"};
    return list;
}

const QStringList& Announcer::allParts() {
    static const QStringList list = {"agent", "project", "session", "summary"};
    return list;
}

QString Announcer::command(const Announcement& a, const QString& program) {
    QString text = shellQuote(program) + " announce " + toString(a.kind) + " --agent " + a.productId;
    if (a.kind == AnnouncementKind::Speech) {
        if (!a.language.isEmpty())
            text += " --language " + a.language;
        if (!a.engine.isEmpty())
            text += " --engine " + a.engine;
        if (a.parts != Announcement{}.parts)
            text += " --say " + (a.parts.isEmpty() ? QStringLiteral("nothing") : a.parts.join(u','));
    }
    return text + " >/dev/null 2>&1 || true";
}

std::optional<Announcement> Announcer::parse(const QString& command) {
    static const QRegularExpression pattern(QStringLiteral("aamctl'? announce (\\w+) --agent ([\\w-]+)(?: --language ([\\w-]+))?(?: --engine (\\w+))?(?: --say ([\\w,]+))? >/dev/null 2>&1 \\|\\| true$"));
    const auto match = pattern.match(command);
    const auto kind = match.hasMatch() ? kindOf(match.captured(1)) : std::nullopt;
    if (!kind)
        return std::nullopt;
    Announcement result{*kind, match.captured(2), match.captured(3), match.captured(4)};
    if (!match.captured(5).isEmpty())
        result.parts = knownParts(match.captured(5));
    return result;
}

QString Announcer::endEvent(const Product& product) {
    for (const char* event : {"Stop", "AfterAgent", "agentStop"})
        if (product.hooks.events.contains(QLatin1String(event)))
            return QLatin1String(event);
    return {};
}

Result<std::vector<Announcement>> Announcer::configured(const QString& repository) const {
    const auto hooks = m_services.hooks.list(repository);
    if (!hooks)
        return std::unexpected(hooks.error());
    std::vector<Announcement> result;
    for (const Hook& hook : *hooks)
        if (auto announcement = parse(hook.command); hook.enabled && announcement) {
            announcement->productId = hook.productId;
            result.push_back(*announcement);
        }
    return result;
}

Status Announcer::configure(const QString& repository, const QString& productId, const std::vector<Announcement>& wanted) {
    const Product* product = m_services.catalog.product(productId);
    const QString event = product ? endEvent(*product) : QString();
    if (event.isEmpty())
        return fail(ErrorCode::Unsupported, QStringLiteral("This agent does not tell when a task ends"), productId);
    // Without the program in PATH, the hooks of this computer need its location. A repository is shared: it keeps the name.
    QString program = QStringLiteral("aamctl");
    if (repository.isEmpty() && m_services.runner.findExecutable(program).isEmpty())
        if (const QString sibling = QCoreApplication::applicationDirPath() + "/aamctl"; QFileInfo(sibling).isExecutable())
            program = sibling;
    const auto existing = m_services.hooks.list(repository);
    if (!existing)
        return std::unexpected(existing.error());
    QStringList missing;
    for (const Announcement& announcement : wanted)
        missing << command(announcement, program);
    for (const Hook& hook : *existing) {
        if (hook.productId != productId || !parse(hook.command))
            continue;
        if (hook.enabled && hook.event == event && missing.removeOne(hook.command))
            continue;
        if (const Status status = m_services.hooks.remove(repository, hook); !status)
            return status;
    }
    for (const Announcement& announcement : wanted) {
        const QString text = command(announcement, program);
        if (!missing.removeOne(text))
            continue;
        const char* description = announcement.kind == AnnouncementKind::Sound ? "Soft sound at the end of a task"
                                  : announcement.kind == AnnouncementKind::Notification ? "Notification at the end of a task" : "Voice at the end of a task";
        if (const Status status = m_services.hooks.add(repository, {productId, event, {}, text, 10, true, QLatin1String(description)}); !status)
            return status;
    }
    return {};
}

QString Announcer::answer(const QJsonObject& event, const QString& productId) const {
    if (const QString text = field(event, {"last_assistant_message", "lastAssistantMessage", "prompt_response"}); !text.isEmpty())
        return text;
    const auto session = transcript(event, productId);
    if (!session)
        return {};
    const auto last = std::ranges::find(session->messages.rbegin(), session->messages.rend(), QStringLiteral("assistant"), &SessionMessage::role);
    return last == session->messages.rend() ? QString() : last->text;
}

std::optional<Session> Announcer::transcript(const QJsonObject& event, const QString& productId) const {
    const QString path = field(event, {"transcript_path", "transcriptPath"});
    const Product* product = m_services.catalog.product(productId);
    const auto reader = product && !path.isEmpty() ? makeSessionReader(product->sessions.format) : nullptr;
    auto sessions = reader ? reader->read(path, {}) : Result<std::vector<Session>>{};
    if (!sessions || sessions->empty())
        return std::nullopt;
    return std::move(sessions->back());
}

QString Announcer::sessionTitle(const QJsonObject& event, const QString& productId) const {
    // The journal is the most recent source; the index answers when the agent does not give it.
    QString title;
    if (const auto session = transcript(event, productId))
        title = session->title;
    const QString id = field(event, {"session_id", "sessionId"});
    if (title.isEmpty() && !id.isEmpty() && QFileInfo::exists(m_paths.sessionIndexFile()))
        if (const auto index = SessionIndex::open(m_paths.sessionIndexFile()))
            if (const auto found = (*index)->find(id))
                title = found->title;
    return summary(title.left(100));
}

QString Announcer::sentence(const QString& language, const QStringList& parts, const QHash<QString, QString>& values) {
    const Voice* voice = find(language) ? find(language) : kVoices;
    const bool wide = language == u"ja" || language == u"zh-Hant";
    QString text = QString::fromUtf8(voice->phrase) + (wide ? QStringLiteral("。") : QStringLiteral("."));
    for (const QString& part : allParts()) {
        QString value = values.value(part).trimmed();
        if (!parts.contains(part) || value.isEmpty())
            continue;
        if (part == u"project")
            value.prepend(QString::fromUtf8(voice->project) + u' ');
        else if (part == u"session")
            value.prepend(QString::fromUtf8(voice->session) + (wide ? QStringLiteral("、") : QStringLiteral(": ")));
        if (!value.back().isPunct())
            value += wide ? QStringLiteral("。") : QStringLiteral(".");
        text += (wide ? QString() : QStringLiteral(" ")) + value;
    }
    return text;
}

QString Announcer::summary(const QString& answer) {
    static const QRegularExpression fence(QStringLiteral("^\\s*(```|~~~)")), skipped(QStringLiteral("^\\s*(#|\\||[-*_]{3,}\\s*$)")),
        bullet(QStringLiteral("^\\s*(?:[-*+>]|\\d+[.)])\\s+")), link(QStringLiteral("!?\\[([^\\]]*)\\]\\([^)]*\\)")), url(QStringLiteral("https?://\\S+")),
        marks(QStringLiteral("[`*]|__|~~|<[^>]+>")), sentence(QStringLiteral("[^.!?…。！？]*(?:[.!?…]+(?=\\s|$)|[。！？]|[.!?…]|$)"));
    QStringList lines;
    bool code = false;
    for (QString line : redactSecrets(answer.left(20'000)).split(u'\n')) {
        if (fence.match(line).hasMatch()) {
            code = !code;
            continue;
        }
        if (code || skipped.match(line).hasMatch())
            continue;
        line = line.remove(bullet).replace(link, QStringLiteral("\\1")).remove(url).remove(marks).simplified();
        if (line.isEmpty())
            continue;
        // The voice needs a pause between two items of a list.
        lines << (line.back().isPunct() ? line : line + u'.');
    }
    const QString text = lines.join(u' ');
    // Whole sentences, as long as they are short. A dot inside "1.2" or "main.cpp" does not end one.
    qsizetype end = 0;
    for (auto it = sentence.globalMatch(text); it.hasNext();) {
        const auto match = it.next();
        const qsizetype stop = match.capturedEnd();
        if (stop > kSummaryLength)
            break;
        const bool wide = stop > 0 && QStringLiteral("。！？").contains(text[stop - 1]);
        if (stop == text.size() || wide || text[stop].isSpace())
            end = stop;
    }
    if (end > 0)
        return text.left(end).trimmed();
    if (text.size() <= kSummaryLength)
        return text;
    const qsizetype space = text.lastIndexOf(u' ', kSummaryLength);
    return text.left(space > 0 ? space : kSummaryLength) + u'…';
}

QString Announcer::resolveLanguage(const QString& language) const {
    QString code = !language.isEmpty() ? language : !m_services.settings.language.isEmpty() ? m_services.settings.language : QLocale::system().name();
    if (find(code))
        return code;
    code = code.startsWith(QStringLiteral("zh")) ? QStringLiteral("zh-Hant") : code.left(2);
    return find(code) ? code : QStringLiteral("en");
}

QString Announcer::phrase(const QString& language) {
    const Voice* voice = find(language);
    return QString::fromUtf8((voice ? voice : kVoices)->phrase);
}

bool Announcer::alreadyAnnounced(const Announcement& announcement, const QJsonObject& event) const {
    const QString session = field(event, {"session_id", "sessionId"});
    if (session.isEmpty())
        return false;
    const QString directory = m_paths.cache + "/announce";
    QDir().mkpath(directory);
    QLockFile lock(directory + "/lock");
    if (!lock.tryLock(2000))
        return false;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (const QFileInfo& old : QDir(directory).entryInfoList({"*.last"}, QDir::Files))
        if (now - old.lastModified().toMSecsSinceEpoch() > 60'000)
            QFile::remove(old.filePath());
    const QByteArray key = QCryptographicHash::hash((session + toString(announcement.kind)).toUtf8(), QCryptographicHash::Sha256).toHex().left(32);
    const QString file = directory + u'/' + QString::fromLatin1(key) + ".last";
    if (const QFileInfo info(file); info.exists() && now - info.lastModified().toMSecsSinceEpoch() < 3000)
        return true;
    (void)writeFile(file, {}, true);
    return false;
}

Status Announcer::play(const QString& wav, const TaskContext& task) const {
    // Two agents that finish together, or the sound and the voice, are heard one after the other.
    QDir().mkpath(m_paths.cache);
    QLockFile lock(m_paths.cache + "/audio.lock");
    lock.setStaleLockTime(60'000);
    (void)lock.tryLock(30'000);
    for (const char* player : {"pw-play", "paplay", "aplay"}) {
        const QString program = m_services.runner.findExecutable(QLatin1String(player));
        if (program.isEmpty())
            continue;
        // A player may be present without its sound server: the next one is tried.
        if (const auto output = m_services.runner.runChecked({program, {wav}}, task); output || task.isCancelled())
            return {};
    }
    return fail(ErrorCode::DependencyMissing, QStringLiteral("No program can play a sound"), {}, QStringLiteral("Install pulseaudio-utils or alsa-utils"));
}

Announcer::Engine Announcer::status(const QString& engine, const QString& language) const {
    const Voice* voice = find(language);
    if (!voice)
        return Engine::Unsupported;
    if (engine == u"espeak")
        return m_services.runner.findExecutable("espeak-ng").isEmpty() ? Engine::Unsupported : Engine::Ready;
    if (engine == u"piper")
        return QFileInfo(speechDir() + "/piper/bin/python").isExecutable() && QFileInfo::exists(speechDir() + "/voices/" + voice->piper + ".onnx") ? Engine::Ready : Engine::Installable;
    if (engine != u"kokoro" || !voice->kokoroVoice)
        return Engine::Unsupported;
    const bool ready = QFileInfo(speechDir() + "/kokoro/bin/kokoro-tts").isExecutable() &&
                       std::ranges::all_of(kKokoroModels, [&](const Model& m) { return QFileInfo::exists(speechDir() + "/voices/" + m.file); });
    return ready ? Engine::Ready : Engine::Installable;
}

Status Announcer::install(const QString& engine, const QString& language, const TaskContext& task) const {
    const Voice* voice = find(language);
    if (!voice || (engine != u"piper" && engine != u"kokoro") || status(engine, language) == Engine::Unsupported)
        return fail(ErrorCode::Unsupported, QStringLiteral("This voice engine cannot be installed for this language"), engine + u' ' + language);
    const bool piper = engine == u"piper";
    const QString venv = speechDir() + u'/' + engine, voices = speechDir() + "/voices", python = venv + "/bin/python";
    if (!QDir().mkpath(voices))
        return fail(ErrorCode::Io, QStringLiteral("Cannot create directory"), voices);
    const auto run = [&](const QStringList& arguments, const TaskContext& part) -> Status {
        const auto output = m_services.runner.runChecked({python, arguments, {}, {}, {}, 1'800'000}, part);
        return output ? Status{} : Status(std::unexpected(output.error()));
    };
    task.advance(2, 100);
    if (!QFileInfo(python).isExecutable()) {
        InstallSpec spec;
        spec.python = "3.12";
        spec.minPython = piper ? "3.9" : "3.11";
        spec.maxPython = "3.13";
        RuntimeProvider runtime(m_services.runner, m_services.http, m_paths, m_services.system);
        if (const Status status = runtime.createVenv(spec, venv, task); !status)
            return status;
    }
    task.advance(15, 100);
    // Chinese and Japanese need a dictionary.
    const QString extra = piper && language == u"ja" ? QStringLiteral("[ja]") : piper && language == u"zh-Hant" ? QStringLiteral("[zh]") : QString();
    const QString package = piper ? "piper-tts" + extra + "==" + kPiperVersion : "kokoro-tts==" + kKokoroVersion;
    if (const Status status = run({"-m", "pip", "install", "--disable-pip-version-check", "--progress-bar", "off", package}, task); !status)
        return status;
    task.advance(55, 100);
    if (piper) {
        if (const Status status = run({"-m", "piper_tts.download_voices", "--data-dir", voices, QLatin1String(voice->piper)}, task); !status)
            return status;
    } else {
        for (const Model& model : kKokoroModels) {
            const QString file = voices + u'/' + QLatin1String(model.file);
            if (QFileInfo::exists(file))
                continue;
            const QUrl url("https://github.com/nazdridoy/kokoro-tts/releases/download/v1.0.0/" + QLatin1String(model.file));
            if (const Status status = m_services.http.download(url, file, QLatin1String(model.sha256), task.scaled(55, 98)); !status)
                return status;
        }
    }
    task.advance(100, 100);
    return status(engine, language) == Engine::Ready ? Status{} : fail(ErrorCode::ProcessFailed, QStringLiteral("The voice was not installed as expected"), venv);
}

Status Announcer::speak(const Announcement& announcement, const QString& text, const TaskContext& task) const {
    const QString language = resolveLanguage(announcement.language);
    const Voice& voice = *find(language);
    QTemporaryDir directory;
    const QString input = directory.filePath("text.txt"), wav = directory.filePath("voice.wav");
    if (const Status status = writeFile(input, text.toUtf8() + '\n', true); !status)
        return status;
    // The chosen engine first, then whatever can speak: a robotic voice is better than silence.
    QStringList order = engines();
    if (order.removeOne(announcement.engine))
        order.prepend(announcement.engine);
    std::optional<Error> error;
    for (const QString& engine : order) {
        if (status(engine, language) != Engine::Ready)
            continue;
        // The text goes through a file: the arguments of a process are public.
        Command command;
        command.workingDirectory = directory.path();
        if (engine == u"piper")
            command = {speechDir() + "/piper/bin/python", {"-m", "piper_tts", "-m", QLatin1String(voice.piper), "--data-dir", speechDir() + "/voices", "--input-file", input, "-f", wav}, {}, directory.path()};
        else if (engine == u"kokoro")
            command = {speechDir() + "/kokoro/bin/kokoro-tts", {input, wav, "--lang", QLatin1String(voice.kokoroLanguage), "--voice", QLatin1String(voice.kokoroVoice),
                       "--model", speechDir() + "/voices/" + kKokoroModels[0].file, "--voices", speechDir() + "/voices/" + kKokoroModels[1].file}, {}, directory.path()};
        else
            command = {m_services.runner.findExecutable("espeak-ng"), {"-v", QLatin1String(voice.espeak), "-s", "155", "-w", wav, "-f", input}, {}, directory.path()};
        const auto output = m_services.runner.runChecked(command, task);
        if (output && QFileInfo(wav).size() > 44)
            return play(wav, task);
        error = output ? Error{ErrorCode::ProcessFailed, QStringLiteral("The voice engine produced no sound"), engine, {}} : output.error();
        if (task.isCancelled())
            break;
    }
    if (error)
        return std::unexpected(*error);
    return fail(ErrorCode::DependencyMissing, QStringLiteral("No voice engine is installed for this language"), language, QStringLiteral("Install one in the Hooks page, or the espeak-ng package"));
}

Status Announcer::announce(const Announcement& announcement, const QJsonObject& event, const TaskContext& task) const {
    if (announcement.kind == AnnouncementKind::Sound) {
        const QString sound = findAppData(QStringLiteral("assets/") + kSoundFile);
        return sound.isEmpty() ? fail(ErrorCode::NotFound, QStringLiteral("The sound file is missing")) : play(sound, task);
    }
    const QString language = resolveLanguage(announcement.language);
    const Product* product = m_services.catalog.product(announcement.productId);
    const QString project = QFileInfo(field(event, {"cwd"})).fileName();
    if (announcement.kind == AnnouncementKind::Speech) {
        QHash<QString, QString> values{{"agent", product ? product->name : QString()}, {"project", project}};
        if (announcement.parts.contains(QStringLiteral("session")))
            values.insert("session", sessionTitle(event, announcement.productId));
        if (announcement.parts.contains(QStringLiteral("summary")))
            values.insert("summary", summary(answer(event, announcement.productId)));
        return speak(announcement, sentence(language, announcement.parts, values), task);
    }
    const QString text = summary(answer(event, announcement.productId));
    QStringList title{phrase(language)};
    if (product)
        title << product->name;
    if (!project.isEmpty())
        title << project;
    // The body accepts markup in most desktops.
    const auto output = m_services.runner.runChecked({"notify-send", {"--app-name=AI Agent Manager", "--icon=ai-agent-manager", "--", title.join(QStringLiteral(" – ")), text.toHtmlEscaped()}, {}, {}, {}, 10'000}, task);
    return output ? Status{} : fail(ErrorCode::DependencyMissing, QStringLiteral("The notification could not be shown"), output.error().describe(), QStringLiteral("Install libnotify (notify-send)"));
}

} // namespace aam
