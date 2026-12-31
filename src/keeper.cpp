// SPDX-License-Identifier: GPL-3.0-or-later
#include "keeper.h"
#include "entry.h"
#include "start.h"

#include <QDBusConnection>
#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStandardPaths>
#include <algorithm>
#include <malloc.h>

using namespace Qt::StringLiterals;

static qint64 wall() { return QDateTime::currentSecsSinceEpoch(); }

Keeper::Keeper(const Spotter::Places &places, QObject *parent)
    : QObject(parent)
    , m_spotter(places)
{
    m_beat.setInterval(5 * 60'000);
    m_beat.setTimerType(Qt::VeryCoarseTimer);
    m_close.setSingleShot(true);
    m_close.setTimerType(Qt::PreciseTimer); // a coarse one can come a little too early, and then it is two rounds
    m_started.setSingleShot(true);
    connect(&m_beat, &QTimer::timeout, this, &Keeper::write);
    connect(&m_close, &QTimer::timeout, this, &Keeper::close);
    connect(&m_started, &QTimer::timeout, this, [this] {
        m_starting.clear();
        Q_EMIT Changed();
    });
    connect(&m_hush, &Hush::changed, this, &Keeper::Changed);
    connect(&m_spotter, &Spotter::began, this, &Keeper::began);
    connect(&m_spotter, &Spotter::ended, this, [this](const QString &, const QString &mark) { ended(mark); });
}

bool Keeper::claim()
{
    auto bus = QDBusConnection::sessionBus();
    return bus.registerObject(u"/Games"_s, this, QDBusConnection::ExportScriptableContents) && bus.registerService(QStringLiteral(APP_ID));
}

void Keeper::start()
{
    m_times = Times::read();
    if (m_times.broken) { // it is put aside, not written over
        QFile::rename(Times::path(), Times::path() + u".broken-"_s + QString::number(wall()));
        m_times = {};
    }
    const QList<Times::Session> before = std::exchange(m_times.now, {});
    const bool same = m_times.boot == Times::thisBoot();
    m_times.boot = Times::thisBoot();
    refresh();
    m_spotter.start(); // began() for all that runs
    for (const Times::Session &old : before) {
        const auto now = m_playing.find(old.key);
        // the same process as before this service ended: its time goes on
        if (same && now != m_playing.end() && std::ranges::any_of(old.marks, [&](const QString &mark) { return now->pids.contains(mark); })) {
            now->session.from = qMin(old.from, now->session.from);
            now->session.since = qMin(old.since, now->session.since);
        } else {
            m_times.end(old, old.beat, old.seen);
        }
    }
    settle();
}

void Keeper::refresh()
{
    m_games.clear();
    const Shelf shelf = Shelf::read();
    const auto found = Library::read(shelf);
    for (const Game &game : found.games)
        m_games.insert(game.key, {game.name, game.last, shelf.marks.value(game.key).hidden});
    malloc_trim(0); // it is a lot for a moment, and then nothing for hours
}

QString Keeper::keyOf(const QString &what)
{
    const auto find = [&]() -> QString {
        if (what.startsWith(u"app="_s)) {
            const QString id = what.sliced(4);
            if (m_games.contains(u"desktop:"_s + id))
                return u"desktop:"_s + id;
            return {};
        }
        if (what.startsWith(u"lutris="_s)) { // it only says the name; when two have the same one, the one started last
            QString best;
            for (auto it = m_games.cbegin(); it != m_games.cend(); ++it)
                if (it.key().startsWith(u"lutris:"_s) && it->name == what.sliced(7) && (best.isEmpty() || m_starting.value(it.key()) > m_starting.value(best) || (m_starting.value(it.key()) == m_starting.value(best) && it->last > m_games[best].last)))
                    best = it.key();
            return best;
        }
        return m_games.contains(what) ? what : QString();
    };
    if (const QString key = find(); !key.isEmpty())
        return key;
    if (what.startsWith(u"app="_s)) { // each program of the desktop comes by here, so the whole library isn't read for it
        const QString id = what.sliced(4);
        bool game = false;
        for (const QString &folder : id.contains(u'/') ? QStringList() : Library::menus())
            if (const QString file = folder + u'/' + id + u".desktop"_s; QFile::exists(file)) {
                game = Entry::read(file, id, QLocale()).categories.contains(u"Game"_s);
                break;
            }
        if (!game)
            return {};
    }
    refresh(); // installed a moment ago
    return find();
}

void Keeper::began(const QString &what, const QString &mark, qint64 pid)
{
    const QString key = keyOf(what);
    if (key.isEmpty()) {
        m_spotter.forget(mark);
        return;
    }
    m_starting.remove(key);
    Playing &game = m_playing[key];
    if (game.session.key.isEmpty())
        game.session = {key, m_games[key].name, {}, Times::clock(), 0, wall(), 0};
    game.pids[mark] = pid;
    game.ended = 0;
    if (m_times.boost)
        m_hush.boost(pid, true);
    settle();
}

void Keeper::ended(const QString &mark)
{
    for (Playing &game : m_playing) {
        if (!game.pids.contains(mark))
            continue;
        m_hush.boost(game.pids.take(mark), false);
        if (game.pids.isEmpty()) {
            game.ended = Times::clock();
            game.wall = wall();
            m_close.start(grace); // an installer of the launcher may come before the game itself
        }
    }
}

void Keeper::close()
{
    const qint64 now = Times::clock();
    bool more = false;
    for (auto it = m_playing.begin(); it != m_playing.end();) {
        if (!it->ended) {
            ++it;
        } else if (now - it->ended < grace - 50) {
            more = true;
            ++it;
        } else {
            m_times.end(it->session, it->ended, it->wall);
            it = m_playing.erase(it);
        }
    }
    if (more)
        m_close.start(grace);
    refresh(); // the launcher has counted too
    settle();
}

void Keeper::settle()
{
    const bool any = !m_playing.isEmpty();
    if (any && !m_beat.isActive())
        m_beat.start();
    else if (!any)
        m_beat.stop();
    // no name in it: Plasma shows the reason to who opens its list
    m_hush.notices(any && m_times.hold, tr("A game is running"));
    m_hush.screen(any && m_times.awake, tr("A game is running"));
    write();
    Q_EMIT Changed();
}

void Keeper::write()
{
    m_times.now.clear();
    for (Playing &game : m_playing) {
        game.session.beat = game.ended ? game.ended : Times::clock();
        game.session.seen = game.ended ? game.wall : wall();
        game.session.marks = game.pids.keys();
        m_times.now << game.session;
    }
    if (!m_times.write())
        qWarning("The times can't be written to %s", qPrintable(Times::path()));
}

QList<Keeper::Played> Keeper::games() const
{
    const auto marks = Shelf::read().marks; // hidden a moment ago, it isn't told any more
    QList<Played> out;
    for (auto it = m_games.cbegin(); it != m_games.cend(); ++it)
        if (!marks.value(it.key()).hidden)
            out << Played{it.key(), it->name, qMax(it->last, m_times.totals.value(it.key()).last)};
    std::ranges::sort(out, [](const Played &a, const Played &b) { return std::tie(b.last, a.name, a.key) < std::tie(a.last, b.name, b.key); });
    return out;
}

QString Keeper::State()
{
    const auto shown = [&](const QString &key) { return m_games.value(key).hidden ? QString() : m_games.value(key).name; };
    QJsonArray running, starting, recent;
    for (const Playing &game : std::as_const(m_playing))
        if (!game.ended)
            running << QJsonObject{{u"key"_s, game.session.key}, {u"name"_s, shown(game.session.key)}, {u"from"_s, game.session.from}, {u"since"_s, game.session.since}, {u"seconds"_s, (Times::clock() - game.session.from) / 1000}};
    for (auto it = m_starting.cbegin(); it != m_starting.cend(); ++it)
        starting << QJsonObject{{u"key"_s, it.key()}, {u"name"_s, shown(it.key())}};
    for (const Played &game : games())
        if (game.last && !m_playing.contains(game.key) && recent.size() < 5)
            recent << QJsonObject{{u"key"_s, game.key}, {u"name"_s, game.name}, {u"last"_s, game.last}};
    return QString::fromUtf8(QJsonDocument(QJsonObject{
        {u"running"_s, running}, {u"starting"_s, starting}, {u"recent"_s, recent},
        {u"hold"_s, m_times.hold}, {u"holding"_s, m_hush.holding()}, {u"revoked"_s, m_hush.revoked()},
        {u"awake"_s, m_times.awake}, {u"boost"_s, m_times.boost}, {u"overlay"_s, m_times.overlay},
        {u"gamemode"_s, Start::has(u"gamemoded"_s)}, {u"mangohud"_s, Start::has(u"mangohud"_s)}}).toJson(QJsonDocument::Compact));
}

QString Keeper::ask(const QString &key, const QString &what, const QString &token)
{
    // What is started is read again from where it is installed: the one who asks only gives its key.
    const auto found = Library::read(Shelf::read(), Library::remembered());
    const auto game = std::ranges::find(found.games, key, &Game::key);
    if (game == found.games.end())
        return u"unknown"_s;
    if (what == u"start" && !game->there)
        return u"away"_s;
    if (Start::words(*game, what, m_times.overlay).isEmpty())
        return u"launcher"_s;
    return Start::run(*game, what, m_times.overlay, token) ? QString() : u"failed"_s;
}

QString Keeper::Start(const QString &key, const QString &token)
{
    if (m_playing.contains(key))
        return u"running"_s;
    if (m_starting.contains(key)) // a second click
        return {};
    m_starting[key] = Times::clock();
    const QString wrong = ask(key, u"start"_s, token);
    if (!wrong.isEmpty()) {
        m_starting.remove(key);
        return wrong;
    }
    if (!m_games.contains(key))
        refresh();
    m_started.start(60'000);
    m_spotter.expect();
    Q_EMIT Changed();
    return {};
}

QString Keeper::Ask(const QString &key, const QString &what, const QString &token)
{
    return QStringList{u"uninstall"_s, u"properties"_s, u"launcher"_s}.contains(what) ? ask(key, what, token) : u"unknown"_s;
}

bool Keeper::Choose(const QString &name, bool on)
{
    bool *const choice = name == u"hold" ? &m_times.hold : name == u"awake" ? &m_times.awake : name == u"boost" ? &m_times.boost : name == u"overlay" ? &m_times.overlay : nullptr;
    if (!choice)
        return false;
    *choice = on;
    if (name == u"boost")
        for (const Playing &game : std::as_const(m_playing))
            for (const qint64 pid : game.pids)
                m_hush.boost(pid, on);
    settle();
    return true;
}
