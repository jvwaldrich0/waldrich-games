// SPDX-License-Identifier: GPL-3.0-or-later
#include "spotter.h"
#include "files.h"
#include "library.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <algorithm>
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace
{
qint64 ticks()
{
    static const QElapsedTimer timer = [] { QElapsedTimer t; t.start(); return t; }();
    return timer.elapsed();
}

QByteArray of(const QString &proc, int pid, const char *what, qint64 most = 1 << 18)
{
    const int fd = open(QFile::encodeName(proc + u'/' + QString::number(pid) + u'/' + QLatin1StringView(what)).constData(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0)
        return {};
    QByteArray out;
    char part[1 << 14];
    for (ssize_t got; out.size() < most && (got = read(fd, part, sizeof part)) > 0;)
        out.append(part, got);
    close(fd);
    return out;
}

// "123:4567": the number and when it began, which tells it from a later process with the same number
QString markOf(const QString &proc, int pid)
{
    const QByteArray stat = of(proc, pid, "stat", 4096);
    const QList<QByteArray> rest = stat.sliced(qMax<qsizetype>(0, stat.lastIndexOf(')') + 1)).simplified().split(' ');
    return rest.size() < 20 || rest[0] == "Z" ? QString() : QString::number(pid) + u':' + QString::fromLatin1(rest[19]);
}

// What an app group is called: "app-org.kde.kpat@HASH.service", "app-flatpak-org.x.Y-123.scope", "app-gnome-x-123.scope"
QString appOf(const QString &group)
{
    QString name = group;
    if (!name.startsWith(u"app-"_s))
        return {};
    if (name.endsWith(u".service"_s)) {
        name = name.sliced(4).chopped(8);
        if (const qsizetype at = name.lastIndexOf(u'@'); at > 0)
            name.truncate(at);
    } else if (name.endsWith(u".scope"_s)) {
        name = name.sliced(4).chopped(6);
        const qsizetype dash = name.lastIndexOf(u'-');
        if (dash < 1)
            return {};
        name.truncate(dash);
    } else {
        return {};
    }
    for (const QString &launcher : {u"flatpak-"_s, u"gnome-"_s, u"kde-"_s})
        if (name.startsWith(launcher))
            name = name.sliced(launcher.size());
    QByteArray out; // "\x2d" is a "-"
    const QByteArray raw = name.toUtf8();
    for (qsizetype i = 0; i < raw.size(); ++i) {
        bool good = false;
        const int code = raw[i] == '\\' && raw.mid(i + 1, 1) == "x" && raw.size() >= i + 4 ? raw.sliced(i + 2, 2).toInt(&good, 16) : 0;
        out += good ? char(code) : raw[i];
        i += good ? 3 : 0;
    }
    return QString::fromUtf8(out);
}
}

Spotter::Run::~Run()
{
    notifier.reset();
    if (fd >= 0)
        close(fd);
}

Spotter::Places Spotter::usual()
{
    Places out;
    const uint uid = getuid();
    out.groups = u"/sys/fs/cgroup/user.slice/user-%1.slice/user@%1.service/app.slice"_s.arg(uid);
    for (const Library::Launcher &one : Library::steam())
        out.reapers << one.home + u"/ubuntu12_32/reaper"_s;
    const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation), home = QDir::homePath();
    out.wrappers << u"/usr/share/lutris/bin/lutris-wrapper"_s << u"/usr/local/share/lutris/bin/lutris-wrapper"_s << u"/var/lib/flatpak/app/net.lutris.Lutris/current/active/files/share/lutris/bin/lutris-wrapper"_s
                 << data + u"/flatpak/app/net.lutris.Lutris/current/active/files/share/lutris/bin/lutris-wrapper"_s;
    out.logs << QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + u"/Heroic/logs/heroic.log"_s << home + u"/.var/app/com.heroicgameslauncher.hgl/.local/state/Heroic/logs/heroic.log"_s;
    return out;
}

Spotter::Spotter(const Places &places, QObject *parent)
    : QObject(parent)
    , m_places(places)
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &Spotter::look);
    m_rearm.setSingleShot(true);
    m_rearm.setInterval(m_places.after.last());
    connect(&m_rearm, &QTimer::timeout, this, &Spotter::arm);
}

Spotter::~Spotter()
{
    m_notifier.reset();
    if (m_fd >= 0)
        close(m_fd);
}

bool Spotter::watch(const QString &path, uint mask)
{
    if (m_watched.contains(path))
        return true;
    const int number = inotify_add_watch(m_fd, QFile::encodeName(path).constData(), mask);
    if (number < 0)
        return false;
    m_watched[path] = number;
    m_paths[number] = path;
    return true;
}

void Spotter::arm()
{
    for (const QString &file : m_places.reapers + m_places.wrappers)
        watch(file, IN_OPEN | IN_DELETE_SELF | IN_MOVE_SELF | IN_ATTRIB); // an update puts another one in its place
    for (const QString &file : m_places.logs)
        watch(file, IN_MODIFY | IN_DELETE_SELF | IN_MOVE_SELF);
    if (watch(m_places.groups, IN_CREATE | IN_DELETE | IN_ONLYDIR))
        groups();
}

void Spotter::start()
{
    m_fd = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
    if (m_fd >= 0) {
        m_notifier = std::make_unique<QSocketNotifier>(m_fd, QSocketNotifier::Read);
        connect(m_notifier.get(), &QSocketNotifier::activated, this, &Spotter::hear);
        arm();
    } else {
        qWarning("The kernel gives no inotify: games are only seen when they are started from here");
    }
    m_family = true; // one may be running already
    look();
    Q_EMIT looked();
}

void Spotter::expect()
{
    m_family = true;
    later(m_places.later);
}

void Spotter::later(const QList<int> &delays)
{
    const qint64 now = ticks();
    for (const int delay : delays)
        m_due << now + delay;
    std::ranges::sort(m_due);
    // what lies close together is one look
    QList<qint64> kept;
    for (const qint64 due : std::as_const(m_due))
        if (kept.isEmpty() || due - kept.last() >= 100)
            kept << due;
    m_due = kept.last(qMin<qsizetype>(kept.size(), 12));
    m_timer.start(int(qMax(0LL, m_due.first() - now)));
}

void Spotter::hear()
{
    alignas(inotify_event) char buffer[1 << 16];
    bool run = false, log = false, again = false;
    for (ssize_t got; (got = read(m_fd, buffer, sizeof buffer)) > 0;)
        for (ssize_t at = 0; at < got;) {
            const auto *event = reinterpret_cast<const inotify_event *>(buffer + at);
            at += ssize_t(sizeof(inotify_event)) + event->len;
            if (event->mask & IN_Q_OVERFLOW) { // something was missed: look at everything
                run = again = true;
                groups();
                continue;
            }
            const QString path = m_paths.value(event->wd);
            if (event->mask & IN_IGNORED) {
                if (path.isEmpty())
                    continue;
                m_paths.remove(event->wd);
                m_watched.remove(path);
                again = true;
                continue;
            }
            if (path == m_places.groups) {
                const QString name = QString::fromUtf8(event->len ? event->name : "");
                if (event->mask & IN_CREATE)
                    group(name);
                else if (event->mask & IN_DELETE && m_groups.contains(name))
                    leave(name);
                // a launcher that has just come may have brought its files
                if (event->mask & IN_CREATE && m_watched.size() < 1 + m_places.reapers.size() + m_places.wrappers.size() + m_places.logs.size() && !m_rearm.isActive())
                    again = appOf(name).contains(u"steam"_s, Qt::CaseInsensitive) || appOf(name).contains(u"heroic"_s, Qt::CaseInsensitive) || appOf(name).contains(u"lutris"_s, Qt::CaseInsensitive) || again;
            } else if (path.endsWith(u"/cgroup.events"_s)) {
                const QString name = path.section(u'/', -2, -2);
                if (!Files::read(path, 4096).contains("populated 1"))
                    leave(name);
            } else if (m_places.logs.contains(path)) {
                log = log || event->mask & IN_MODIFY;
            } else if (event->mask & IN_OPEN) {
                run = true;
            }
            if (event->mask & (IN_DELETE_SELF | IN_MOVE_SELF) && !path.endsWith(u"/cgroup.events"_s)) {
                inotify_rm_watch(m_fd, event->wd); // it goes on for the old file, wherever that is
                m_paths.remove(event->wd);
                m_watched.remove(path);
                again = true;
            }
        }
    if (again)
        m_rearm.start();
    if (run)
        later(m_places.after);
    if (log && m_due.isEmpty()) { // it writes much, and one look answers all of it
        m_family = true;
        later(m_places.later.first(qMin<qsizetype>(4, m_places.later.size())));
    }
}

void Spotter::groups()
{
    QSet<QString> there;
    if (DIR *folder = opendir(QFile::encodeName(m_places.groups).constData())) {
        while (const dirent *one = readdir(folder))
            if (one->d_type == DT_DIR && !strncmp(one->d_name, "app-", 4)) {
                there << QString::fromUtf8(one->d_name);
                group(QString::fromUtf8(one->d_name));
            }
        closedir(folder);
    }
    for (const QString &name : m_groups.keys())
        if (!there.contains(name))
            leave(name);
}

void Spotter::group(const QString &name)
{
    const QString app = appOf(name);
    if (app.isEmpty() || m_groups.contains(name))
        return;
    const QString events = m_places.groups + u'/' + name + u"/cgroup.events"_s;
    static const QString own = QStringLiteral(APP_ID) + u".own."_s;
    const QString what = app.startsWith(own) ? u"own:"_s + app.sliced(own.size()) : u"app="_s + app;
    m_groups[name] = what;
    const int pid = Files::read(m_places.groups + u'/' + name + u"/cgroup.procs"_s, 1 << 16).split('\n').value(0).toInt();
    Q_EMIT began(what, name, pid);
    // The one who hears it says with forget() that this isn't a game; else its end is waited for
    if (!m_groups.contains(name))
        return;
    watch(events, IN_MODIFY);
    if (const QByteArray now = Files::read(events, 4096); now.contains("populated 0") && pid) // over already
        leave(name);
}

void Spotter::forget(const QString &mark)
{
    m_groups.remove(mark);
}

void Spotter::leave(const QString &mark)
{
    const QString events = m_places.groups + u'/' + mark + u"/cgroup.events"_s;
    if (const auto it = m_watched.constFind(events); it != m_watched.cend()) {
        inotify_rm_watch(m_fd, *it);
        m_paths.remove(*it);
        m_watched.erase(it);
    }
    if (const QString what = m_groups.take(mark); !what.isEmpty())
        Q_EMIT ended(what, mark);
}

void Spotter::take(const QString &what, const QString &mark, int pid, const QString &family)
{
    const QString key = family.isEmpty() ? mark : family;
    if (mark.isEmpty() || m_runs.contains(key))
        return;
    auto run = std::make_shared<Run>();
    run->what = what;
    run->family = family;
    run->fd = int(syscall(SYS_pidfd_open, pid, 0));
    if (run->fd < 0)
        return; // it has ended
    if (markOf(m_places.proc, pid) != mark)
        return; // another one has its number
    run->notifier = std::make_unique<QSocketNotifier>(run->fd, QSocketNotifier::Read);
    connect(run->notifier.get(), &QSocketNotifier::activated, this, [this, key, what] {
        // it is on the stack: it goes away later
        const auto run = m_runs.take(key);
        if (!run)
            return;
        run->notifier->setEnabled(false);
        QTimer::singleShot(0, this, [run] {});
        if (run->family.isEmpty()) {
            Q_EMIT ended(what, key);
            return;
        }
        m_family = true; // is there another one of the family?
        look();
        if (!m_runs.contains(key))
            Q_EMIT ended(what, key);
    });
    const bool again = !family.isEmpty() && m_known.contains(key);
    m_runs[key] = run;
    if (!again) {
        if (!family.isEmpty())
            m_known << key;
        Q_EMIT began(what, key, pid);
    }
}

void Spotter::look()
{
    const qint64 now = ticks();
    m_due.removeIf([&](qint64 due) { return due <= now + 50; });
    const bool family = m_family;
    if (m_due.isEmpty())
        m_family = false;
    else
        m_timer.start(int(m_due.first() - now));

    const uint uid = getuid();
    DIR *all = opendir(QFile::encodeName(m_places.proc).constData());
    if (!all)
        return;
    QList<int> pids;
    while (const dirent *one = readdir(all)) {
        const int pid = atoi(one->d_name);
        struct stat about;
        if (pid > 1 && !fstatat(dirfd(all), one->d_name, &about, 0) && about.st_uid == uid)
            pids << pid;
    }
    closedir(all);
    std::ranges::sort(pids);
    QSet<QString> met;
    for (const int pid : std::as_const(pids)) {
        if (!m_places.only.isEmpty() && !of(m_places.proc, pid, "environ", 1 << 20).split('\0').contains(m_places.only))
            continue;
        const QList<QByteArray> words = of(m_places.proc, pid, "cmdline").split('\0');
        if (words[0].endsWith("/reaper") && words.value(1) == "SteamLaunch") {
            for (qsizetype i = 2; i < qMin<qsizetype>(words.size(), 6); ++i)
                if (words[i].startsWith("AppId=") && words[i] != "AppId=0") {
                    const QString id = QString::fromLatin1(words[i].sliced(6));
                    const bool script = std::ranges::any_of(words, [](const QByteArray &word) { return word.contains("iscriptevaluator"); });
                    if (Library::isNumber(id) && !script) // what is installed before the first start isn't the game
                        take(u"steam:"_s + id, markOf(m_places.proc, pid), pid);
                    break;
                }
        } else if (words[0].startsWith("lutris-wrapper: ")) {
            take(u"lutris="_s + QString::fromUtf8(words[0].sliced(16)).trimmed(), markOf(m_places.proc, pid), pid);
        } else if (words.size() > 3 && words[1].endsWith("/lutris-wrapper")) {
            take(u"lutris="_s + QString::fromUtf8(words[2]), markOf(m_places.proc, pid), pid);
        }
        if (!family)
            continue;
        // Only these names are looked for; nothing else of it is kept.
        const QByteArray around = '\0' + of(m_places.proc, pid, "environ", 1 << 20);
        const auto value = [&](const char *name) {
            const QByteArray wanted = QByteArray(1, '\0') + name + '=';
            const qsizetype at = around.indexOf(wanted);
            return at < 0 ? QString() : QString::fromUtf8(around.sliced(at + wanted.size(), qMin<qsizetype>(300, qMax(at + wanted.size(), around.indexOf('\0', at + 1)) - at - wanted.size())));
        };
        QString what = value("WALDRICH_GAMES_KEY");
        if (what.isEmpty())
            if (const QString app = value("HEROIC_APP_NAME"), runner = value("HEROIC_APP_RUNNER"); !app.isEmpty() && !runner.isEmpty())
                what = u"heroic:"_s + runner + u':' + app;
        if (!what.isEmpty()) {
            met << what;
            take(what, markOf(m_places.proc, pid), pid, what);
        }
    }
    if (family)
        for (auto it = m_known.begin(); it != m_known.end();)
            it = met.contains(*it) || m_runs.contains(*it) ? std::next(it) : m_known.erase(it);
}
