// SPDX-License-Identifier: MIT
#include "sessions/WorkFiles.h"

#include "core/FileUtil.h"

#include <QByteArrayMatcher>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fts.h>
#include <limits>
#include <memory>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

namespace aam {
namespace {

/// A file written so recently belongs to a program that is still working.
constexpr qint64 kRecentMs = 10 * 60 * 1000;

/// A journal may name a folder a little before its creation.
constexpr qint64 kJournalDelayMs = 60 * 60 * 1000;

struct RunningSession {
    QString id;
    qint64 startedAt{0};
};

std::unexpected<Error> cancelled() { return fail(ErrorCode::Cancelled, QStringLiteral("Operation cancelled")); }

bool isInside(const QString& path, const QString& folder) { return path == folder || path.startsWith(folder + u'/'); }

/// Visits the tree below @p path without following the links nor entering another file system.
/// @param visit Returns false to stop.
template <typename Visit>
void walk(const QString& path, Visit visit) {
    QByteArray name = QFile::encodeName(path);
    char* const roots[] = {name.data(), nullptr};
    const std::unique_ptr<FTS, decltype(&fts_close)> tree(fts_open(roots, FTS_PHYSICAL | FTS_XDEV | FTS_NOCHDIR, nullptr), &fts_close);
    while (FTSENT* entry = tree ? fts_read(tree.get()) : nullptr)
        if (!visit(tree.get(), *entry))
            return;
}

/// Space released by the deletion of @p info. A file with several names is counted once.
qint64 occupied(const struct stat& info, QSet<quint64>& seen) {
    if (info.st_nlink > 1 && !S_ISDIR(info.st_mode)) {
        if (seen.contains(info.st_ino))
            return 0;
        seen.insert(info.st_ino);
    }
    return static_cast<qint64>(info.st_blocks) * 512;
}

WorkSize measure(const QString& path, const TaskContext& task) {
    WorkSize size;
    QSet<quint64> seen;
    qint64 directoryTime = 0;
    walk(path, [&](FTS*, const FTSENT& entry) {
        if (entry.fts_info == FTS_DP || entry.fts_info == FTS_NS || entry.fts_info == FTS_ERR || entry.fts_info == FTS_DNR)
            return !task.isCancelled();
        size.bytes += occupied(*entry.fts_statp, seen);
        const qint64 time = static_cast<qint64>(entry.fts_statp->st_mtime) * 1000;
        if (entry.fts_info == FTS_D) {
            if (entry.fts_level == FTS_ROOTLEVEL)
                directoryTime = time;
        } else {
            ++size.files;
            size.modified = std::max(size.modified, time);
            if (entry.fts_info == FTS_F)
                size.newestFile = std::max(size.newestFile, time);
        }
        return !task.isCancelled();
    });
    if (size.files == 0)
        size.modified = directoryTime;
    return size;
}

/// Start time of a process, in clock ticks: it tells a reused process number from the original.
QString startOf(qint64 pid) {
    QFile file(QStringLiteral("/proc/%1/stat").arg(pid));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QByteArray line = file.readAll();
    // The second field is the program name, in parentheses: it may hold spaces.
    return QString::fromLatin1(line.mid(line.lastIndexOf(')') + 2).split(' ').value(19));
}

/// Claude Code keeps one file by running process.
std::vector<RunningSession> runningSessions(const QString& directory) {
    std::vector<RunningSession> running;
    for (const QFileInfo& file : QDir(directory).entryInfoList({"*.json"}, QDir::Files)) {
        const auto object = readJsonObject(file.filePath());
        if (!object)
            continue;
        const auto pid = static_cast<qint64>(object->value("pid").toDouble());
        if (pid <= 0 || (::kill(static_cast<pid_t>(pid), 0) != 0 && errno == ESRCH))
            continue;
        const QString expected = object->value("procStart").toString();
        const QString actual = startOf(pid);
        if (!expected.isEmpty() && !actual.isEmpty() && expected != actual)
            continue;
        running.push_back({object->value("sessionId").toString(), static_cast<qint64>(object->value("startedAt").toDouble())});
    }
    return running;
}

/// Files below @p root that the programs of the user hold: open files, current directory, executable.
QStringList heldPaths(const QString& root) {
    QStringList held;
    const auto add = [&](const QString& link) {
        char target[4096];
        const ssize_t length = ::readlink(QFile::encodeName(link).constData(), target, sizeof target);
        if (length > 0)
            if (const QString path = QFile::decodeName(QByteArray(target, length)); isInside(path, root))
                held << path;
    };
    for (const QString& process : QDir(QStringLiteral("/proc")).entryList({"[1-9]*"}, QDir::Dirs)) {
        const QString base = "/proc/" + process;
        add(base + "/cwd");
        add(base + "/exe");
        for (const QString& descriptor : QDir(base + "/fd").entryList(QDir::Files | QDir::System))
            add(base + "/fd/" + descriptor);
    }
    return held;
}

/// Working directories recorded in a session journal. A resumed session may have several ones.
QSet<QString> recordedFolders(const QString& journal, const TaskContext& task) {
    static const QByteArray kMarker = "\"scratchpadDirectory\":\"";
    static const QByteArrayMatcher matcher(kMarker);
    constexpr qsizetype kOverlap = 4096;
    QSet<QString> folders;
    QFile file(journal);
    if (!file.open(QIODevice::ReadOnly))
        return folders;
    QByteArray buffer;
    while (!task.isCancelled()) {
        const QByteArray block = file.read(1 << 20);
        if (block.isEmpty())
            break;
        buffer = buffer.right(kOverlap) + block;
        for (qsizetype at = matcher.indexIn(buffer); at >= 0; at = matcher.indexIn(buffer, at + 1)) {
            const qsizetype from = at + kMarker.size();
            if (const qsizetype end = buffer.indexOf('"', from); end > from)
                folders.insert(QFileInfo(QString::fromUtf8(buffer.mid(from, end - from))).path());
        }
    }
    return folders;
}

/// Creation of a folder, or 0 when the file system does not tell.
qint64 createdAt(const QString& path) {
    const QDateTime time = QFileInfo(path).birthTime();
    return time.isValid() ? time.toMSecsSinceEpoch() : 0;
}

QStringList subfolders(const QString& path) {
    QStringList folders;
    for (const QFileInfo& info : QDir(path).entryInfoList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot | QDir::NoSymLinks))
        folders << info.filePath();
    return folders;
}

} // namespace

QString WorkFiles::root() const { return m_paths.temporary + QStringLiteral("/claude-%1").arg(::getuid()); }

Result<std::vector<WorkSession>> WorkFiles::locate(const TaskContext& task) const {
    std::vector<WorkSession> result;
    const auto agents = m_catalog.agents();
    const auto claude = std::ranges::find_if(agents, [](const Product* p) { return p->sessions.format == u"claude"; });
    // The temporary directory is shared: another user could have planted a link or a directory.
    struct stat info {};
    if (claude == agents.end() || ::lstat(QFile::encodeName(root()).constData(), &info) != 0)
        return result;
    if (!S_ISDIR(info.st_mode) || info.st_uid != ::getuid())
        return fail(ErrorCode::PermissionDenied, QStringLiteral("The temporary directory of the agent does not belong to you"), root());

    const QStringList numbered = subfolders(root() + "/s");
    const std::vector<RunningSession> running = runningSessions(m_paths.home + u'/' + (*claude)->files.home + "/sessions");
    const auto runs = [&](const QString& id) { return std::ranges::any_of(running, [&](const RunningSession& r) { return r.id == id; }); };

    // Session of each numbered folder. A journal older than every folder cannot name one of them.
    struct Link { QString session; bool running{false}; };
    QHash<QString, Link> links;
    QSet<QString> resolved;
    if (!numbered.isEmpty()) {
        qint64 oldest = std::numeric_limits<qint64>::max();
        for (const QString& folder : numbered)
            oldest = std::min(oldest, createdAt(folder));
        QFileInfoList journals;
        for (const QString& project : subfolders(m_paths.home + u'/' + (*claude)->sessions.directory))
            for (const QFileInfo& journal : QDir(project).entryInfoList({"*.jsonl"}, QDir::Files))
                if (journal.lastModified().toMSecsSinceEpoch() + kJournalDelayMs >= oldest)
                    journals << journal;
        // Oldest first: a copied session repeats the journal of the original, the most recent one wins.
        std::ranges::sort(journals, {}, [](const QFileInfo& f) { return f.lastModified(); });
        for (const QFileInfo& journal : journals) {
            const QString id = journal.completeBaseName();
            for (const QString& folder : recordedFolders(journal.filePath(), task)) {
                Link& link = links[folder];
                link.session = id;
                link.running |= runs(id);
                resolved.insert(id);
            }
            if (task.isCancelled())
                return cancelled();
        }
    }

    const QStringList held = heldPaths(root());
    QHash<QString, std::size_t> bySession;
    const auto add = [&](const QString& folder, const QString& session, bool inUse) {
        auto it = session.isEmpty() ? bySession.end() : bySession.find(session);
        if (it == bySession.end()) {
            if (!session.isEmpty())
                bySession.insert(session, result.size());
            result.push_back({(*claude)->id, session, {}, {}, false});
        }
        WorkSession& target = session.isEmpty() ? result.back() : result[bySession.value(session)];
        target.folders << folder;
        target.inUse |= inUse || std::ranges::any_of(held, [&](const QString& path) { return isInside(path, folder); });
    };
    for (const QString& folder : numbered) {
        const Link link = links.value(folder);
        bool inUse = link.running;
        if (link.session.isEmpty())
            // The folder may belong to a running session that did not write its journal yet.
            inUse = std::ranges::any_of(running, [&, created = createdAt(folder)](const RunningSession& r) { return !resolved.contains(r.id) && (created == 0 || created + 60'000 >= r.startedAt); });
        add(folder, link.session, inUse);
    }
    for (const QString& project : subfolders(root()))
        if (QFileInfo(project).fileName().startsWith(u'-'))
            for (const QString& folder : subfolders(project)) {
                const QString id = QFileInfo(folder).fileName();
                add(folder, id, runs(id));
            }
    return result;
}

Result<std::vector<WorkSession>> WorkFiles::scan(const TaskContext& task) const {
    auto sessions = locate(task);
    if (!sessions)
        return sessions;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (WorkSession& session : *sessions) {
        for (const QString& folder : session.folders) {
            const WorkSize size = measure(folder, task);
            session.size.bytes += size.bytes;
            session.size.files += size.files;
            session.size.modified = std::max(session.size.modified, size.modified);
            session.size.newestFile = std::max(session.size.newestFile, size.newestFile);
        }
        session.inUse |= session.size.newestFile > now - kRecentMs;
        if (task.isCancelled())
            return cancelled();
    }
    std::ranges::stable_sort(*sessions, std::ranges::greater{}, [](const WorkSession& s) { return s.size.bytes; });
    return sessions;
}

Result<std::vector<WorkEntry>> WorkFiles::list(const QString& directory, const TaskContext& task) const {
    if (QDir::cleanPath(directory) != directory || !isInside(QFileInfo(directory).canonicalFilePath(), QFileInfo(root()).canonicalFilePath()))
        return fail(ErrorCode::InvalidArgument, QStringLiteral("This is not a working folder"), directory);
    std::vector<WorkEntry> entries;
    for (const QFileInfo& info : QDir(directory).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)) {
        entries.push_back({info.fileName(), info.filePath(), info.isDir() && !info.isSymLink(), measure(info.filePath(), task)});
        if (task.isCancelled())
            return cancelled();
    }
    std::ranges::stable_sort(entries, std::ranges::greater{}, [](const WorkEntry& e) { return e.size.bytes; });
    return entries;
}

Result<RemovalReport> WorkFiles::remove(const QStringList& paths, const TaskContext& task) const {
    // The state may have changed since the user looked at it: everything is checked again.
    auto sessions = locate(task);
    if (!sessions)
        return std::unexpected(sessions.error());
    const qint64 recent = QDateTime::currentMSecsSinceEpoch() - kRecentMs;
    QSet<const WorkSession*> checked;
    qint64 total = 0;
    for (const QString& path : paths) {
        const WorkSession* owner = nullptr;
        for (const WorkSession& session : *sessions)
            for (const QString& folder : session.folders)
                // The parent is resolved: a link inside the folder must not lead outside.
                if (QDir::cleanPath(path) == path && (path == folder || (path.startsWith(folder + u'/') && isInside(QFileInfo(QFileInfo(path).path()).canonicalFilePath(), QFileInfo(folder).canonicalFilePath()))))
                    owner = &session;
        if (!owner)
            return fail(ErrorCode::InvalidArgument, QStringLiteral("This is not a working folder"), path, QStringLiteral("Analyze again, the files may have been deleted already."));
        bool inUse = owner->inUse;
        if (!inUse && !checked.contains(owner)) {
            checked.insert(owner);
            for (const QString& folder : owner->folders)
                inUse |= measure(folder, task).newestFile > recent;
        }
        if (inUse)
            return fail(ErrorCode::PermissionDenied, QStringLiteral("These files are in use"), path, QStringLiteral("Close the session or the program that uses them, then analyze again."));
        total += measure(path, task).files;
        if (task.isCancelled())
            return cancelled();
    }

    RemovalReport report;
    QSet<quint64> seen;
    const auto failure = [&](const FTSENT& entry, int code) {
        // The parents of a remaining file fail too: only the cause is useful.
        if (code != ENOTEMPTY && code != EEXIST)
            report.failures << QFile::decodeName(entry.fts_path) + ": " + QString::fromLocal8Bit(std::strerror(code));
    };
    const dev_t device = [&] { struct stat info {}; return ::lstat(QFile::encodeName(root()).constData(), &info) == 0 ? info.st_dev : dev_t{}; }();
    for (const QString& path : paths) {
        task.report(path);
        walk(path, [&](FTS* tree, const FTSENT& entry) {
            if (task.isCancelled())
                return false;
            switch (entry.fts_info) {
            case FTS_D:
                if (entry.fts_statp->st_dev != device) {
                    failure(entry, EXDEV);
                    fts_set(tree, const_cast<FTSENT*>(&entry), FTS_SKIP);
                } else if ((entry.fts_statp->st_mode & S_IRWXU) != S_IRWXU) {
                    // Package caches are often read-only.
                    (void)::chmod(entry.fts_accpath, (entry.fts_statp->st_mode & 07777) | S_IRWXU);
                }
                return true;
            case FTS_DP:
                if (entry.fts_statp->st_dev != device)
                    return true;
                if (::rmdir(entry.fts_accpath) != 0)
                    failure(entry, errno);
                else
                    report.bytes += occupied(*entry.fts_statp, seen);
                return true;
            case FTS_DNR:
            case FTS_ERR:
            case FTS_NS:
                failure(entry, entry.fts_errno);
                return true;
            default:
                if (::unlink(entry.fts_accpath) != 0) {
                    failure(entry, errno);
                } else {
                    report.bytes += occupied(*entry.fts_statp, seen);
                    if (++report.files % 200 == 0 && total > 0)
                        task.advance(static_cast<int>(report.files * 100 / total), 100);
                }
                return true;
            }
        });
        if (task.isCancelled())
            return cancelled();
    }
    return report;
}

} // namespace aam
